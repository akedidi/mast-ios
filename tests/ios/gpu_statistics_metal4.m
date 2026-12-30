// SPDX-License-Identifier: AGPL-3.0-only
// Small real-GPU smoke test on this Mac only; never discovers or contacts iOS devices.
#import <os/proc.h>
#define os_proc_available_memory() ((size_t)0)
#import "../../ios/app/Statistics.m"
#include <assert.h>
int main(void) { @autoreleasepool {
    if (@available(macOS 26.0, *)) {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        id<MTL4CommandQueue> queue = [device newMTL4CommandQueue];
        if (!queue) { puts("SKIP: Metal 4 queue unavailable on this Mac"); return 77; }
        id<MTL4CommandAllocator> allocator = [device newCommandAllocator];
        id<MTL4CommandBuffer> buffer = [device newCommandBuffer];
        id<MTLBuffer> data = [device newBufferWithLength:1024 * 1024 options:MTLResourceStorageModeShared];
        NSError *error = nil;
        id<MTLResidencySet> residency = [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&error];
        assert(allocator && buffer && data && residency && !error);
        [residency addAllocation:data]; [residency commit]; [queue addResidencySet:residency];
        [buffer beginCommandBufferWithAllocator:allocator];
        id<MTL4ComputeCommandEncoder> encoder = [buffer computeCommandEncoder];
        [encoder fillBuffer:data range:NSMakeRange(0, data.length) value:0x5a];
        [encoder endEncoding]; [buffer endCommandBuffer];
        mast_statistics_enable(YES);
        MTL4CommitOptions *options = mast_statistics_metal4_options(nil);
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block double from, to; __block BOOL failed;
        [options addFeedbackHandler:^(id<MTL4CommitFeedback> feedback) {
            from = feedback.GPUStartTime; to = feedback.GPUEndTime; failed = feedback.error != nil;
            dispatch_semaphore_signal(done);
        }];
        [queue commit:&buffer count:1 options:options];
        assert(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
        // Feedback handlers need not run in registration order.
        NSDictionary *snapshot = nil;
        for (unsigned i = 0; i < 100; i++) {
            snapshot = mast_statistics_snapshot();
            if ([snapshot[@"gpuObservedIntervals"] unsignedIntValue]) break;
            [NSThread sleepForTimeInterval:0.001];
        }
        assert(!failed && from > 0 && to > from);
        assert(((uint8_t *)data.contents)[0] == 0x5a);
        assert([snapshot[@"gpuBusyPercent"] isKindOfClass:NSNumber.class]);
        assert([snapshot[@"gpuBusyPercent"] doubleValue] > 0);
        printf("PASS: real Mac Metal 4 feedback %.6f ms, gpuBusyPercent=%s\n", (to-from)*1000,
               [snapshot[@"gpuBusyPercent"] description].UTF8String);
        [queue removeResidencySet:residency];
        return 0;
    }
    puts("SKIP: requires macOS 26 or later"); return 77;
} }
