// SPDX-License-Identifier: AGPL-3.0-only
// Sources: Apple's public MetalFX, UIScreen, CAMetalLayer and CAEDRMetadata APIs.
#import "Graphics.h"
#import <MetalFX/MetalFX.h>
#import <BackgroundTasks/BackgroundTasks.h>
#import <AVKit/AVPictureInPictureController.h>
#include <pthread.h>
#include <math.h>
#include <dlfcn.h>

static void *fsr4_module;
static BOOL load_fsr4_module(void) {
    if (@available(iOS 26.0, *)) {
        if (fsr4_module) return YES;
        NSString *library = [NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"libmast-fsr4.dylib"];
        NSString *resources = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"MastFSR4"];
        if (![NSFileManager.defaultManager fileExistsAtPath:[resources stringByAppendingPathComponent:@"build/fsr412_native_1080/fsr411_native_params.bin"]]) return NO;
        fsr4_module = dlopen(library.fileSystemRepresentation, RTLD_NOW | RTLD_GLOBAL);
        if (!fsr4_module) { fprintf(stderr, "Mast FSR4 module: %s\n", dlerror()); return NO; }
        setenv("WINMAC_FSR4_ROOT", resources.fileSystemRepresentation, 1);
        setenv("WINMAC_FSR4_MODE", "lite", 1);
        return YES;
    }
    return NO;
}

static pthread_mutex_t graphics_lock = PTHREAD_MUTEX_INITIALIZER;
static float current_headroom = 1, potential_headroom = 1;
static BOOL hdr_requested, spatial_requested;
static int drawable_count, maximum_refresh = 60;
static uint64_t configured_layers;
static CGSize last_size;
static BOOL last_hdr;
static id<MTLDevice> graphics_device(void) {
    static id<MTLDevice> device;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ device = MTLCreateSystemDefaultDevice(); });
    return device;
}
void mast_graphics_update_screen(UIScreen *screen) {
    NSCAssert(NSThread.isMainThread, @"Read UIKit display state on its main thread");
    float potential = screen ? (float)screen.potentialEDRHeadroom : 1;
    float current = screen ? (float)screen.currentEDRHeadroom : 1;
    pthread_mutex_lock(&graphics_lock);
    potential_headroom = isfinite(potential) ? fmaxf(1, potential) : 1;
    current_headroom = isfinite(current) ? fminf(potential_headroom, fmaxf(1, current)) : 1;
    maximum_refresh = screen ? (int)screen.maximumFramesPerSecond : 60;
    pthread_mutex_unlock(&graphics_lock);
}
void mast_graphics_display(mbi_display *display) {
    pthread_mutex_lock(&graphics_lock);
    BOOL hdr = hdr_requested && potential_headroom > 1;
    // UIScreen exposes relative headroom, not calibrated panel luminance.
    // Use a documented 100-nit reference; never claim measured physical nits.
    display->hdr = hdr;
    display->sdr_nits = 100;
    display->max_nits = display->max_full_nits = hdr ? 100 * potential_headroom : 100;
    display->headroom = hdr ? current_headroom : 1;
    pthread_mutex_unlock(&graphics_lock);
}
NSDictionary *mast_graphics_capabilities(void) {
    id<MTLDevice> device = graphics_device();
    BOOL spatial = device && [MTLFXSpatialScalerDescriptor supportsDevice:device];
    BOOL temporal = NO, interpolation = NO, denoised = NO;
    if (@available(iOS 17.0, *)) temporal = device && [MTLFXTemporalScalerDescriptor supportsDevice:device];
    if (@available(iOS 26.0, *)) {
        interpolation = device && [MTLFXFrameInterpolatorDescriptor supportsDevice:device];
        denoised = device && [MTLFXTemporalDenoisedScalerDescriptor supportsDevice:device];
    }
    BOOL background_gpu = NO;
    if (@available(iOS 26.0, *)) background_gpu = (BGTaskScheduler.supportedResources & BGContinuedProcessingTaskRequestResourcesGPU) != 0;
    pthread_mutex_lock(&graphics_lock);
    NSDictionary *caps = @{@"gpu": device.name ?: @"", @"spatial": @(spatial), @"temporal": @(temporal),
        @"frameInterpolationHardware": @(interpolation), @"denoised": @(denoised),
        @"rayTracing": @(device.supportsRaytracing), @"hdr": @(potential_headroom > 1),
        @"currentHeadroom": @(current_headroom), @"potentialHeadroom": @(potential_headroom),
        @"maximumRefreshRate": @(maximum_refresh), @"fsr4Integrated": @NO,
        @"frameGenerationIntegrated": @NO, @"systemPiPSupported": @([AVPictureInPictureController isPictureInPictureSupported]),
        @"backgroundGPUSupported": @(background_gpu)};
    pthread_mutex_unlock(&graphics_lock);
    return caps;
}
void mast_graphics_begin(NSDictionary *settings) {
    BOOL fsr4 = [settings[@"upscaler"] isEqual:@"fsr4-lite"] && load_fsr4_module();
    setenv("MAST_IOS_FSR4", fsr4 ? "1" : "0", 1);
    setenv("WINMAC_FSR4", fsr4 ? "1" : "0", 1);
    NSDictionary *caps = mast_graphics_capabilities();
    NSString *config = mast_graphics_config(settings, caps);
    setenv("MULLION_CONFIG", config.UTF8String, 1);
    // An inherited developer switch must not silently override this program's choice.
    setenv("MULLION_METALFX_SPATIAL_SWAPCHAIN", "0", 1);
    pthread_mutex_lock(&graphics_lock);
    hdr_requested = [settings[@"hdr"] boolValue] && [caps[@"hdr"] boolValue];
    spatial_requested = [settings[@"upscaler"] isEqual:@"metalfx-spatial"] && [caps[@"spatial"] boolValue];
    int buffers = [settings[@"drawableCount"] intValue];
    drawable_count = buffers == 2 || buffers == 3 ? buffers : 0;
    configured_layers = 0; last_size = CGSizeZero; last_hdr = NO;
    pthread_mutex_unlock(&graphics_lock);
    fprintf(stderr, "Mast iOS graphics: %s\n", config.UTF8String);
}
static void configure_output(CAMetalLayer *layer, const mbi_layer_config *config, BOOL hdr, int buffers) {
    if (buffers) layer.maximumDrawableCount = buffers;
    layer.wantsExtendedDynamicRangeContent = hdr;
    if (hdr) {
        BOOL pq = config->color_space == MBI_COLOR_HDR10_PQ;
        float peak = isfinite(config->max_nits) && config->max_nits > 0 ? config->max_nits : 1000;
        layer.EDRMetadata = [CAEDRMetadata HDR10MetadataWithMinLuminance:0 maxLuminance:peak opticalOutputScale:pq ? 10000 : 80];
    } else layer.EDRMetadata = nil;
}
void mast_graphics_configure(CAMetalLayer *layer, const mbi_layer_config *config) {
    pthread_mutex_lock(&graphics_lock);
    BOOL hdr = hdr_requested && potential_headroom > 1 &&
        (config->color_space == MBI_COLOR_SCRGB_LINEAR || config->color_space == MBI_COLOR_HDR10_PQ);
    int buffers = drawable_count;
    configured_layers++; last_size = layer.drawableSize; last_hdr = hdr;
    pthread_mutex_unlock(&graphics_lock);
    configure_output(layer, config, hdr, buffers);
}
NSDictionary *mast_graphics_snapshot(void) {
    pthread_mutex_lock(&graphics_lock);
    NSMutableDictionary *state = [@{@"spatialRequested": @(spatial_requested), @"hdrRequested": @(hdr_requested),
        @"lastLayerHDR": @(last_hdr), @"configuredLayers": @(configured_layers),
        @"drawableWidth": @(last_size.width), @"drawableHeight": @(last_size.height), @"drawableCountOverride": @(drawable_count)} mutableCopy];
    pthread_mutex_unlock(&graphics_lock);
    if (fsr4_module) {
        NSDictionary *(*status)(void) = dlsym(fsr4_module, "mast_fsr4_status");
        if (status) state[@"fsr4"] = status();
    }
    return state;
}

NSDictionary *mast_graphics_probe(void) {
    @autoreleasepool {
        if (getenv("MAST_IOS_FSR4_PROBE")) {
            if (!load_fsr4_module()) return @{@"passed": @NO, @"reason": @"iOS FSR4 module or resources unavailable"};
            NSDictionary *(*probe)(void) = dlsym(fsr4_module, "mast_fsr4_probe");
            if (!probe) return @{@"passed": @NO, @"reason": @"FSR4 probe entry missing"};
            setenv("WINMAC_FSR4", "1", 1);
            NSDictionary *result = probe();
            setenv("WINMAC_FSR4", getenv("MAST_IOS_FSR4") ?: "0", 1);
            return result;
        }
        id<MTLDevice> device = graphics_device();
        NSDictionary *caps = mast_graphics_capabilities();
        if (![caps[@"spatial"] boolValue]) return @{@"passed": @NO, @"reason": @"MetalFX spatial unsupported", @"capabilities": caps};
        MTLFXSpatialScalerDescriptor *desc = [MTLFXSpatialScalerDescriptor new];
        desc.inputWidth = 64; desc.inputHeight = 64; desc.outputWidth = 128; desc.outputHeight = 128;
        desc.colorTextureFormat = desc.outputTextureFormat = MTLPixelFormatBGRA8Unorm;
        desc.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;
        id<MTLFXSpatialScaler> scaler = [desc newSpatialScalerWithDevice:device];
        if (!scaler) return @{@"passed": @NO, @"reason": @"Scaler creation failed", @"capabilities": caps};
        MTLTextureDescriptor *texture = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:desc.colorTextureFormat width:64 height:64 mipmapped:NO];
        texture.storageMode = MTLStorageModePrivate; texture.usage = scaler.colorTextureUsage;
        id<MTLTexture> input = [device newTextureWithDescriptor:texture];
        texture.width = texture.height = 128; texture.usage = scaler.outputTextureUsage;
        id<MTLTexture> output = [device newTextureWithDescriptor:texture];
        id<MTLCommandQueue> queue = [device newCommandQueue];
        if (!input || !output || !queue) return @{@"passed": @NO, @"reason": @"Texture/queue allocation failed"};
        // Four large color blocks exercise upscaling; inspect their interiors,
        // where sharpening at a block boundary cannot affect the expected colors.
        uint8_t pixels[64 * 64 * 4];
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
            unsigned i = (y * 64 + x) * 4;
            pixels[i] = 32; pixels[i+1] = y < 32 ? 64 : 192; pixels[i+2] = x < 32 ? 64 : 192; pixels[i+3] = 255;
        }
        id<MTLBuffer> upload = [device newBufferWithBytes:pixels length:sizeof(pixels) options:MTLResourceStorageModeShared];
        id<MTLBuffer> readback = [device newBufferWithLength:128 * 128 * 4 options:MTLResourceStorageModeShared];
        if (!upload || !readback) return @{@"passed": @NO, @"reason": @"Readback buffer allocation failed"};
        scaler.colorTexture = input; scaler.outputTexture = output;
        id<MTLCommandBuffer> command = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [command blitCommandEncoder];
        [blit copyFromBuffer:upload sourceOffset:0 sourceBytesPerRow:256 sourceBytesPerImage:sizeof(pixels)
            sourceSize:MTLSizeMake(64, 64, 1) toTexture:input destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
        [scaler encodeToCommandBuffer:command];
        blit = [command blitCommandEncoder];
        [blit copyFromTexture:output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(128, 128, 1)
            toBuffer:readback destinationOffset:0 destinationBytesPerRow:512 destinationBytesPerImage:128 * 512];
        [blit endEncoding];
        [command commit]; [command waitUntilCompleted];
        BOOL passed = command.status == MTLCommandBufferStatusCompleted;
        NSMutableArray *samples = [NSMutableArray array];
        for (int y = 32; y <= 96; y += 64) for (int x = 32; x <= 96; x += 64) {
            const uint8_t *sample = (const uint8_t *)readback.contents + (y * 128 + x) * 4;
            int green = y < 64 ? 64 : 192, red = x < 64 ? 64 : 192;
            passed &= abs(sample[0] - 32) <= 4 && abs(sample[1] - green) <= 4 && abs(sample[2] - red) <= 4;
            [samples addObject:@[@(sample[0]), @(sample[1]), @(sample[2]), @(sample[3])]];
        }
        CAMetalLayer *layer = [CAMetalLayer layer]; layer.device = device;
        mbi_layer_config hdr_config = {.size = sizeof(hdr_config), .color_space = MBI_COLOR_HDR10_PQ, .max_nits = 1000};
        layer.pixelFormat = MTLPixelFormatRGB10A2Unorm;
        configure_output(layer, &hdr_config, YES, 2);
        BOOL pq_configured = layer.wantsExtendedDynamicRangeContent && layer.EDRMetadata != nil && layer.maximumDrawableCount == 2;
        hdr_config.color_space = MBI_COLOR_SCRGB_LINEAR;
        layer.pixelFormat = MTLPixelFormatRGBA16Float;
        configure_output(layer, &hdr_config, YES, 3);
        BOOL scrgb_configured = layer.wantsExtendedDynamicRangeContent && layer.EDRMetadata != nil && layer.maximumDrawableCount == 3;
        hdr_config.color_space = MBI_COLOR_SRGB;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        configure_output(layer, &hdr_config, NO, 2);
        BOOL sdr_restored = !layer.wantsExtendedDynamicRangeContent && layer.EDRMetadata == nil;
        return @{@"passed": @(passed && pq_configured && scrgb_configured && sdr_restored), @"capabilities": caps, @"operation": @"MetalFX spatial 64x64 -> 128x128, GPU execution and 4 color readbacks; offscreen layer HDR/PQ/scRGB/SDR configuration (no luminance measurement)",
            @"pqConfigured": @(pq_configured), @"scRGBConfigured": @(scrgb_configured), @"sdrRestored": @(sdr_restored),
            @"samplesBGRA": samples, @"gpuError": command.error.localizedDescription ?: @"", @"gpuSeconds": @(fmax(0, command.GPUEndTime - command.GPUStartTime))};
    }
}
