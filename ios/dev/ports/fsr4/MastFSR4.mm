// SPDX-License-Identifier: GPL-3.0-or-later
// Contains code from WinMac by sahib453 and the WinMac contributors
// https://github.com/sahib453/WinMac
// Ported from sahib453/WinMac, commit 1cff14ca14533bc285e911e0a8a3c1ee39a682ee,
// tools/macos/fsr4: native iOS integration and a private-texture GPU diagnostic.
#import "winmac_fsr4.h"
#include <atomic>
#include <vector>
#include <cmath>
#import <objc/runtime.h>

@interface MastFSR4Output : NSObject
@property(strong) id<MTLTexture> texture;
@property(strong) id<MTLComputePipelineState> pipeline, pipeline4;
@property(strong) id<MTL4Compiler> compiler;
@property(strong) NSMutableDictionary *tables;
@property(strong) id<MTLResidencySet> resident;
@property(strong) id<MTLCommandQueue> queue;
@end
@implementation MastFSR4Output
- (void)dealloc { if (_resident && _queue) [_queue removeResidencySet:_resident]; }
@end

static char output_key, exposure_key;
static MastFSR4Output *output_for(id object, const void *association, id<MTLDevice> device, id queue, id<MTLTexture> destination, bool metal4, bool inbound = false) {
    MastFSR4Output *state = objc_getAssociatedObject(object, association);
    if (!state || state.texture.width != destination.width || state.texture.height != destination.height) {
        state = [MastFSR4Output new]; state.tables = [NSMutableDictionary dictionary];
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:inbound ? MTLPixelFormatR32Float : MTLPixelFormatRGBA16Float width:destination.width height:destination.height mipmapped:NO];
        desc.storageMode = MTLStorageModePrivate; desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        state.texture = [device newTextureWithDescriptor:desc];
        if (!state.texture) return nil;
        objc_setAssociatedObject(object, association, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!(metal4 ? state.pipeline4 : state.pipeline)) {
        NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\nkernel void mast_fsr_output(texture2d<float, access::read> src [[texture(0)]], texture2d<float, access::write> dst [[texture(1)]], uint2 p [[thread_position_in_grid]]) { if (p.x < dst.get_width() && p.y < dst.get_height()) dst.write(src.read(p), p); }";
        NSError *error = nil;
        MTLCompileOptions *options = [MTLCompileOptions new]; options.languageVersion = MTLLanguageVersion3_2;
        id<MTLLibrary> library = [device newLibraryWithSource:source options:options error:&error];
        if (!library) { NSLog(@"Mast FSR4 output shader: %@", error); return nil; }
        if (metal4) {
            state.compiler = [device newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&error];
            MTL4LibraryFunctionDescriptor *function = [MTL4LibraryFunctionDescriptor new]; function.library = library; function.name = @"mast_fsr_output";
            MTL4ComputePipelineDescriptor *desc = [MTL4ComputePipelineDescriptor new]; desc.computeFunctionDescriptor = function;
            state.pipeline4 = [state.compiler newComputePipelineStateWithDescriptor:desc compilerTaskOptions:nil error:&error];
        } else state.pipeline = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"mast_fsr_output"] error:&error];
        if (!(metal4 ? state.pipeline4 : state.pipeline)) { NSLog(@"Mast FSR4 output pipeline: %@", error); return nil; }
    }
    if (metal4) {
        NSNumber *key = @(destination.gpuResourceID._impl);
        if (!state.tables[key]) {
            // Bindings are immutable after first use; never rewrite a table the GPU may still read.
            if (state.tables.count >= 128) return nil;
            MTL4ArgumentTableDescriptor *desc = [MTL4ArgumentTableDescriptor new]; desc.maxTextureBindCount = 2; desc.initializeBindings = YES;
            id<MTL4ArgumentTable> table = [device newArgumentTableWithDescriptor:desc error:nil];
            if (!table) return nil;
            [table setTexture:(inbound ? destination : state.texture).gpuResourceID atIndex:0]; [table setTexture:(inbound ? state.texture : destination).gpuResourceID atIndex:1];
            state.tables[key] = table;
        }
        if (!state.resident) {
            state.queue = queue;
            state.resident = [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:nil];
            if (!state.resident) return nil;
            [state.resident addAllocation:state.texture]; [state.resident commit]; [queue addResidencySet:state.resident];
        }
    }
    return state;
}

static bool convert_output(MastFSR4Output *state, id buffer, id<MTLTexture> output, id<MTLFence> fence, bool metal4, bool inbound = false) {
    MTLSize grid = MTLSizeMake(output.width, output.height, 1), group = MTLSizeMake(8, 8, 1);
    if (metal4) {
        id<MTL4ComputeCommandEncoder> encoder = [(id<MTL4CommandBuffer>)buffer computeCommandEncoder];
        if (!encoder) return false;
        [encoder barrierAfterQueueStages:MTLStageAll beforeStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];
        [encoder setComputePipelineState:state.pipeline4]; [encoder setArgumentTable:state.tables[@(output.gpuResourceID._impl)]];
        [encoder dispatchThreads:grid threadsPerThreadgroup:group];
        [encoder barrierAfterStages:MTLStageDispatch beforeQueueStages:MTLStageAll visibilityOptions:MTL4VisibilityOptionDevice];
        [encoder endEncoding];
    } else {
        id<MTLComputeCommandEncoder> encoder = [(id<MTLCommandBuffer>)buffer computeCommandEncoder];
        if (!encoder) return false;
        if (fence) [encoder waitForFence:fence];
        [encoder setComputePipelineState:state.pipeline]; [encoder setTexture:inbound ? output : state.texture atIndex:0]; [encoder setTexture:inbound ? state.texture : output atIndex:1];
        [encoder dispatchThreads:grid threadsPerThreadgroup:group];
        if (fence) [encoder updateFence:fence];
        [encoder endEncoding];
    }
    return true;
}

static std::atomic<uint64_t> encoded, failed, optional_masks;
static std::atomic<bool> last_native;
#define API extern "C" __attribute__((visibility("default")))

API NSDictionary *mast_fsr4_status(void) {
    return @{@"encodedFrames": @(encoded.load()), @"fallbackFrames": @(failed.load()), @"optionalMasksNotConsumed": @(optional_masks.load()), @"nativeActive": @(last_native.load())};
}

API void mast_fsr4_reset_status(void) { encoded = 0; failed = 0; optional_masks = 0; last_native = false; winmac_fsr4_invalidate(); }

// Called only at a real temporal resolve, with the game's explicit metadata.
// MetalFX spatial presentations never enter this function.
API int mast_fsr4_encode_scaler(id buffer, id queue, id<MTLDevice> device, id object, uint64_t flags, int metal4) {
    if (!getenv("MAST_IOS_FSR4") || strcmp(getenv("MAST_IOS_FSR4"), "1")) return 0;
    id<MTLFXTemporalScalerBase> scaler = object;
    // This FSR4 provider does not request FSR3's optional reactive-mask resource.
    // Its neural graph consumes color/depth/motion/exposure; extra resources do not select MetalFX.
    if (scaler.reactiveMaskTexture) ++optional_masks;
    WinMacFSR4Frame f = {};
    f.owner = (__bridge const void *)object;
    f.color = scaler.colorTexture; f.depth = scaler.depthTexture; f.motion = scaler.motionTexture;
    f.output = scaler.outputTexture; f.exposure = flags & 0x20 ? nil : scaler.exposureTexture;
    f.fence = metal4 ? nil : scaler.fence;
    f.inWidth = (uint32_t)scaler.inputContentWidth; f.inHeight = (uint32_t)scaler.inputContentHeight;
    f.outWidth = (uint32_t)scaler.outputWidth; f.outHeight = (uint32_t)scaler.outputHeight;
    f.jitterX = scaler.jitterOffsetX; f.jitterY = scaler.jitterOffsetY;
    f.mvScaleX = scaler.motionVectorScaleX; f.mvScaleY = scaler.motionVectorScaleY;
    f.preExposure = scaler.preExposure; f.reset = scaler.reset;
    f.depthReversed = !!(flags & 8); f.jitteredMV = !!(flags & 4); f.outputResMV = !!(flags & 2);
    f.autoExposure = !!(flags & 0x20);
    static std::atomic<bool> described;
    if (!described.exchange(true)) fprintf(stderr, "Mast FSR4 textures: color=%lu/%lu depth=%lu/%lu motion=%lu/%lu output=%lu/%lu exposure=%lu %lux%lu metal4=%d\n",
        (unsigned long)f.color.pixelFormat, (unsigned long)f.color.usage, (unsigned long)f.depth.pixelFormat, (unsigned long)f.depth.usage,
        (unsigned long)f.motion.pixelFormat, (unsigned long)f.motion.usage, (unsigned long)f.output.pixelFormat, (unsigned long)f.output.usage, (unsigned long)f.exposure.pixelFormat, (unsigned long)f.exposure.width, (unsigned long)f.exposure.height, metal4);
    id<MTLTexture> destination = f.output;
    MastFSR4Output *conversion = nil;
    if (f.output.pixelFormat != MTLPixelFormatRGBA16Float) {
        conversion = output_for(object, &output_key, device, queue, destination, metal4);
        if (!conversion) { ++failed; last_native = false; return 0; }
        f.output = conversion.texture;
    }
    if (f.exposure && f.exposure.width == 1 && f.exposure.height == 1 &&
        f.exposure.pixelFormat != MTLPixelFormatR16Float && f.exposure.pixelFormat != MTLPixelFormatR32Float) {
        MastFSR4Output *exposure = output_for(object, &exposure_key, device, queue, f.exposure, metal4, true);
        if (!exposure || !convert_output(exposure, buffer, f.exposure, f.fence, metal4, true)) { ++failed; last_native = false; return 0; }
        f.exposure = exposure.texture;
    }
    int ok = metal4 ? winmac_fsr4_encode_mtl4(buffer, queue, device, &f) : winmac_fsr4_encode_frame(buffer, &f);
    if (ok && conversion) ok = convert_output(conversion, buffer, destination, f.fence, metal4);
    last_native = !!ok;
    if (ok) ++encoded; else ++failed;
    return ok;
}

API NSDictionary *mast_fsr4_probe(void) {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) return @{@"passed": @NO, @"error": @"No Metal device"};
        id<MTLCommandQueue> queue = [device newCommandQueue];
        const NSUInteger w = 1280, h = 720, ow = 1920, oh = 1080;
        auto texture = [&](MTLPixelFormat format, NSUInteger width, NSUInteger height) {
            MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
            desc.storageMode = MTLStorageModePrivate;
            desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsagePixelFormatView;
            return [device newTextureWithDescriptor:desc];
        };
        id<MTLTexture> color = texture(MTLPixelFormatRGBA16Float, w, h), depth = texture(MTLPixelFormatR32Float, w, h);
        id<MTLTexture> motion = texture(MTLPixelFormatRG16Float, w, h), output = texture(MTLPixelFormatRGBA16Float, ow, oh);
        id<MTLTexture> exposure = texture(MTLPixelFormatR16Float, 1, 1);
        if (!color || !depth || !motion || !output || !exposure) return @{@"passed": @NO, @"error": @"Texture allocation failed"};
        std::vector<uint16_t> pixels(w * h * 4, 0x3c00), zero(w * h * 2, 0);
        std::vector<float> depths(w * h, 0.5f);
        for (NSUInteger y = 0; y < h; ++y) for (NSUInteger x = 0; x < w / 2; ++x)
            for (NSUInteger c = 0; c < 3; ++c) pixels[(y * w + x) * 4 + c] = 0x3000;
        id<MTLCommandBuffer> upload = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [upload blitCommandEncoder];
        NSMutableArray *retained = [NSMutableArray array];
        auto load = [&](id<MTLTexture> target, const void *bytes, NSUInteger stride) {
            // Texture transfers need aligned row pitches, including the 1x1 exposure.
            NSUInteger row = (target.width * stride + 255) & ~NSUInteger(255);
            id<MTLBuffer> data = [device newBufferWithLength:row * target.height options:MTLResourceStorageModeShared];
            for (NSUInteger y = 0; y < target.height; ++y) memcpy((uint8_t *)data.contents + row * y, (const uint8_t *)bytes + target.width * stride * y, target.width * stride);
            [retained addObject:data];
            [blit copyFromBuffer:data sourceOffset:0 sourceBytesPerRow:row sourceBytesPerImage:row * target.height sourceSize:MTLSizeMake(target.width, target.height, 1) toTexture:target destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        };
        const uint16_t one = 0x3c00;
        load(color, pixels.data(), 8); load(depth, depths.data(), 4); load(motion, zero.data(), 4); load(exposure, &one, 2);
        [blit endEncoding]; [upload commit]; [upload waitUntilCompleted];
        if (upload.error) return @{@"passed": @NO, @"error": upload.error.localizedDescription};
        WinMacFSR4Frame f = {};
        f.owner = &f; f.color = color; f.depth = depth; f.motion = motion; f.output = output; f.exposure = exposure;
        f.inWidth = w; f.inHeight = h; f.outWidth = ow; f.outHeight = oh;
        f.preExposure = f.mvScaleX = f.mvScaleY = 1; f.depthReversed = 1;
        NSMutableArray *samples = [NSMutableArray array], *times = [NSMutableArray array];
        for (int n = 0; n < 3; ++n) {
            f.reset = n == 0; f.jitterX = n & 1 ? 0.25f : -0.25f; f.jitterY = -f.jitterX;
            id<MTLCommandBuffer> command = [queue commandBuffer];
            if (!winmac_fsr4_encode_frame(command, &f)) return @{@"passed": @NO, @"error": @"FSR4 did not encode; see runtime log", @"completedFrames": @(n)};
            id<MTLBuffer> data = [device newBufferWithLength:ow * oh * 8 options:MTLResourceStorageModeShared];
            id<MTLBlitCommandEncoder> read = [command blitCommandEncoder];
            [read copyFromTexture:output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(ow, oh, 1) toBuffer:data destinationOffset:0 destinationBytesPerRow:ow * 8 destinationBytesPerImage:ow * oh * 8];
            [read endEncoding]; [command commit]; [command waitUntilCompleted];
            if (command.error) { winmac_fsr4_note_cb_error(command.error); return @{@"passed": @NO, @"error": command.error.localizedDescription}; }
            const _Float16 *result = (const _Float16 *)data.contents;
            float dark = (float)result[(oh / 2 * ow + ow / 4) * 4], light = (float)result[(oh / 2 * ow + ow * 3 / 4) * 4];
            if (!std::isfinite(dark) || !std::isfinite(light) || dark <= 0 || light < dark * 2)
                return @{@"passed": @NO, @"error": @"Invalid neural output patches", @"dark": @(dark), @"light": @(light)};
            [samples addObject:@[@(dark), @(light)]];
            [times addObject:@(command.GPUEndTime - command.GPUStartTime)];
        }
        winmac_fsr4_invalidate();
        return @{@"passed": @YES, @"frames": @3, @"input": @[@1280, @720], @"output": @[@1920, @1080], @"samples": samples, @"gpuSeconds": times,
                 @"scope": @"FSR4 INT8 Lite: real iOS GPU encoding and readback, synthetic temporal stream; no game integration/performance claim"};
    }
}
