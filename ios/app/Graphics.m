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
static BOOL fsr4_packaged(void) {
    static BOOL present;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSFileManager *files = NSFileManager.defaultManager;
        NSString *root = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"MastFSR4/build"];
        present = [files fileExistsAtPath:[NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"libmast-fsr4.dylib"]];
        for (NSString *file in @[@"fsr412_native_1080/fsr411_native_params.bin", @"fsr412_native_1080/fsr411_native_manifest.json",
            @"fsr412_1080_di1_lm1_jm0_cs0_ae0_o1_up0_pc1_v5/pre.metallib", @"fsr412_1080_di1_lm1_jm0_cs0_ae1_o1_up0_pc1_v5/pre.metallib"])
            present = present && [files fileExistsAtPath:[root stringByAppendingPathComponent:file]];
    });
    return present;
}
static BOOL load_fsr4_module(void) {
    if (@available(iOS 26.0, *)) {
        if (fsr4_module) return YES;
        if (!fsr4_packaged()) return NO;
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
static uint64_t temporal_session, temporal_counts[12];
static BOOL framegen_requested;
static int framegen_input_source;
static BOOL external_framegen;
static BOOL temporal_requested;
static uint64_t upscale_calls[4], upscale_failures;
static int upscale_source, upscale_feature;
static unsigned upscale_width, upscale_height, upscale_out_width, upscale_out_height;
static struct { double time; int kind; } temporal_samples[512];
static unsigned temporal_next, temporal_used;
uint64_t mast_graphics_session_id(void) {
    pthread_mutex_lock(&graphics_lock); uint64_t value = temporal_session; pthread_mutex_unlock(&graphics_lock); return value;
}
void mast_graphics_frame_input_source(uint64_t session, int source) {
    if (source != 1 && source != 3) return;
    pthread_mutex_lock(&graphics_lock);
    if (session == temporal_session) framegen_input_source = source;
    pthread_mutex_unlock(&graphics_lock);
}
void mast_graphics_external_frame_generation(uint64_t session, int active) {
    pthread_mutex_lock(&graphics_lock);
    if (session == temporal_session) external_framegen = active != 0;
    pthread_mutex_unlock(&graphics_lock);
}
void mast_graphics_temporal_dispatch(uint64_t session, int source, int feature, int accepted,
                                    unsigned width, unsigned height, unsigned outWidth, unsigned outHeight) {
    if (source < 1 || source > 3) return;
    pthread_mutex_lock(&graphics_lock);
    if (session == temporal_session) {
        if (accepted) {
            upscale_calls[source]++; upscale_source = source; upscale_feature = feature;
            upscale_width = width; upscale_height = height; upscale_out_width = outWidth; upscale_out_height = outHeight;
        } else upscale_failures++;
    }
    pthread_mutex_unlock(&graphics_lock);
}
void mast_graphics_end(void) {
    if (fsr4_module) {
        void (*release)(void) = dlsym(fsr4_module, "mast_fsr4_release_runtime");
        if (release) release();
    }
}
void mast_graphics_frame_event(int kind, uint64_t session, double time) {
    if (kind < 1 || kind > 11) return;
    pthread_mutex_lock(&graphics_lock);
    if (session == temporal_session) {
        temporal_counts[kind]++;
        if ((kind == 3 || kind == 4) && time > 0) {
            temporal_samples[temporal_next].time = time; temporal_samples[temporal_next].kind = kind;
            temporal_next = (temporal_next + 1) % 512; temporal_used = MIN(512, temporal_used + 1);
        }
    }
    pthread_mutex_unlock(&graphics_lock);
}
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
    BOOL temporal = NO, interpolation = NO, denoised = NO, fsr4 = NO, framegen = NO;
    if (@available(iOS 17.0, *)) temporal = device && [MTLFXTemporalScalerDescriptor supportsDevice:device];
    if (@available(iOS 26.0, *)) {
        interpolation = device && [MTLFXFrameInterpolatorDescriptor supportsDevice:device];
        denoised = device && [MTLFXTemporalDenoisedScalerDescriptor supportsDevice:device];
        fsr4 = temporal && [device supportsFamily:MTLGPUFamilyApple9] && fsr4_packaged();
    }
    // This bridge uses the iOS 27 interpolation path (content region and camera properties).
    if (@available(iOS 27.0, *)) framegen = interpolation;
    BOOL background_gpu = NO;
    if (@available(iOS 26.0, *)) background_gpu = (BGTaskScheduler.supportedResources & BGContinuedProcessingTaskRequestResourcesGPU) != 0;
    NSString *legacy = [NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"libdxvk.dylib"];
    BOOL legacyDirect3D = legacy && [NSFileManager.defaultManager fileExistsAtPath:legacy];
    pthread_mutex_lock(&graphics_lock);
    NSDictionary *caps = @{@"gpu": device.name ?: @"", @"spatial": @(spatial), @"temporal": @(temporal),
        @"frameInterpolationHardware": @(interpolation), @"denoised": @(denoised),
        @"dlssCompatibility": @(temporal), @"nvidiaDLSSNative": @NO,
        @"rayTracing": @(device.supportsRaytracing), @"hdr": @(potential_headroom > 1),
        @"currentHeadroom": @(current_headroom), @"potentialHeadroom": @(potential_headroom),
        @"maximumRefreshRate": @(maximum_refresh), @"fsr4Integrated": @(fsr4),
        @"adaptiveRefresh": @(maximum_refresh > 60),
        @"legacyDirect3D": @(legacyDirect3D),
        @"frameGenerationIntegrated": @(framegen), @"systemPiPSupported": @([AVPictureInPictureController isPictureInPictureSupported]),
        @"backgroundGPUSupported": @(background_gpu)};
    pthread_mutex_unlock(&graphics_lock);
    return caps;
}
void mast_graphics_begin(NSDictionary *settings) {
    settings = mast_graphics_settings(settings);
    NSDictionary *caps = mast_graphics_capabilities();
    NSString *quality = settings[@"upscaleQuality"];
    if (![@[@"performance", @"balanced", @"quality"] containsObject:quality ?: @""]) quality = @"game";
    setenv("MAST_IOS_UPSCALE_QUALITY", quality.UTF8String, 1);
    BOOL fsr4 = [settings[@"upscaler"] isEqual:@"fsr4-lite"] && [caps[@"fsr4Integrated"] boolValue] && load_fsr4_module();
    setenv("MAST_IOS_FSR4", fsr4 ? "1" : "0", 1);
    if (fsr4_module) {
        void (*reset)(void) = dlsym(fsr4_module, "mast_fsr4_reset_status");
        if (reset) reset();
    }
    BOOL framegen = [settings[@"frameGeneration"] boolValue] && [caps[@"frameGenerationIntegrated"] boolValue];
    BOOL temporal = [settings[@"upscaler"] isEqual:@"metalfx-temporal"] && [caps[@"temporal"] boolValue];
    setenv("MAST_IOS_FRAMEGEN", framegen ? "1" : "0", 1);
    setenv("MAST_IOS_FFX", fsr4 || framegen || temporal ? "1" : "0", 1);
    // This is the existing public NGX compatibility bridge, backed by MetalFX on Apple GPUs.
    // Restore its normal policy when the per-game override is no longer selected.
    static BOOL forced_nvext;
    static NSString *saved_nvext;
    BOOL ngx_compatibility = fsr4 || temporal;
    if (ngx_compatibility && !forced_nvext) { const char *old = getenv("MULLION_ENABLE_NVEXT"); saved_nvext = old ? [NSString stringWithUTF8String:old] : nil; forced_nvext = YES; }
    if (ngx_compatibility) setenv("MULLION_ENABLE_NVEXT", "1", 1);
    else if (forced_nvext) { if (saved_nvext) setenv("MULLION_ENABLE_NVEXT", saved_nvext.UTF8String, 1); else unsetenv("MULLION_ENABLE_NVEXT"); forced_nvext = NO; saved_nvext = nil; }
    setenv("WINMAC_FSR4", fsr4 ? "1" : "0", 1);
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
    ++temporal_session; memset(temporal_counts, 0, sizeof temporal_counts); temporal_next = temporal_used = 0;
    framegen_requested = framegen;
    framegen_input_source = 0; external_framegen = NO;
    temporal_requested = temporal;
    memset(upscale_calls, 0, sizeof upscale_calls); upscale_failures = 0; upscale_source = upscale_feature = 0;
    upscale_width = upscale_height = upscale_out_width = upscale_out_height = 0;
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
    double now = CACurrentMediaTime(); unsigned real = 0, generated = 0;
    for (unsigned i = 0; i < temporal_used; ++i) if (temporal_samples[i].time >= now - 1 && temporal_samples[i].time <= now) {
        if (temporal_samples[i].kind == 3) ++real; else ++generated;
    }
    state[@"frameGeneration"] = @{@"requested": @(framegen_requested), @"inputSource": @(framegen_input_source),
        @"externalGenerationActive": @(external_framegen), @"realQueuedFrames": @(temporal_counts[1]),
        @"generatedQueuedFrames": @(temporal_counts[2]), @"realPresentedFrames": @(temporal_counts[3]),
        @"generatedPresentedFrames": @(temporal_counts[4]), @"skippedFrames": @(temporal_counts[5]), @"failedFrames": @(temporal_counts[6]),
        @"busySlotSkips": @(temporal_counts[7]), @"missingMetadataSkips": @(temporal_counts[8]), @"historyResets": @(temporal_counts[9]),
        @"heldQueueSkips": @(temporal_counts[10]), @"deferredQueueAttempts": @(temporal_counts[11]),
        @"renderFPS": @(real), @"generatedFPS": @(generated), @"displayFPS": @(real + generated)};
    state[@"temporal"] = @{@"requested": @(temporal_requested), @"amdDispatches": @(upscale_calls[1]),
        @"ngxD3D11Dispatches": @(upscale_calls[2]), @"ngxD3D12Dispatches": @(upscale_calls[3]), @"failedDispatches": @(upscale_failures),
        @"lastSource": @(upscale_source), @"lastFeature": @(upscale_feature), @"inputWidth": @(upscale_width), @"inputHeight": @(upscale_height),
        @"outputWidth": @(upscale_out_width), @"outputHeight": @(upscale_out_height), @"nvidiaModelExecuted": @NO};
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
