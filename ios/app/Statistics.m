// SPDX-License-Identifier: AGPL-3.0-only
#import "Statistics.h"
#import <QuartzCore/QuartzCore.h>
#include <mach/mach.h>
#include <os/proc.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/resource.h>
#import <objc/runtime.h>

typedef struct { double from, to; } GPUInterval;
enum { GPU_INTERVAL_CAPACITY = 4096 };
static GPUInterval intervals[GPU_INTERVAL_CAPACITY];
static unsigned interval_count, next_interval;
static pthread_mutex_t interval_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic BOOL enabled;
static BOOL unobserved_metal4;
static double session_begin, overwritten_until;

// Discard intervals whose GPU execution began before the current observation period.
void mast_statistics_metal4_submission(void) {
    pthread_mutex_lock(&interval_lock);
    unobserved_metal4 = YES;
    pthread_mutex_unlock(&interval_lock);
}
void mast_statistics_new_session(void) {
    pthread_mutex_lock(&interval_lock);
    interval_count = next_interval = 0;
    overwritten_until = 0;
    session_begin = CACurrentMediaTime();
    unobserved_metal4 = NO;
    pthread_mutex_unlock(&interval_lock);
}
void mast_statistics_enable(BOOL yes) {
    if (atomic_exchange(&enabled, yes) != yes) mast_statistics_new_session();
}
static void record_interval(double from, double to) {
    if (!isfinite(from) || !isfinite(to) || from <= 0 || to <= from) return;
    pthread_mutex_lock(&interval_lock);
    if (atomic_load(&enabled) && from >= session_begin) {
        if (interval_count == GPU_INTERVAL_CAPACITY)
            overwritten_until = fmax(overwritten_until, intervals[next_interval].to);
        intervals[next_interval] = (GPUInterval){from, to};
        next_interval = (next_interval + 1) % GPU_INTERVAL_CAPACITY;
        if (interval_count < GPU_INTERVAL_CAPACITY) interval_count++;
    }
    pthread_mutex_unlock(&interval_lock);
}
void mast_statistics_record(id<MTLCommandBuffer> buffer) {
    if (!atomic_load(&enabled)) return;
    [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        if (!completed.error) record_interval(completed.GPUStartTime, completed.GPUEndTime);
    }];
}

id mast_statistics_metal4_options(id options) {
    if (!atomic_load(&enabled)) return options;
    if (@available(iOS 26.0, macOS 26.0, *)) {
        MTL4CommitOptions *observed = options ?: [MTL4CommitOptions new];
        // Options may be reused by the engine. Append once, keeping its handlers intact.
        // No copy API is available; Metal requires callers to synchronize mutations too.
        static char observer_key;
        @synchronized (observed) {
            if (!objc_getAssociatedObject(observed, &observer_key)) {
                [observed addFeedbackHandler:^(id<MTL4CommitFeedback> feedback) {
                    if (!feedback.error) record_interval(feedback.GPUStartTime, feedback.GPUEndTime);
                }];
                objc_setAssociatedObject(observed, &observer_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            }
        }
        return observed;
    }
    mast_statistics_metal4_submission();
    return options;
}
static int interval_order(const void *a, const void *b) {
    double x = ((const GPUInterval *)a)->from, y = ((const GPUInterval *)b)->from;
    return x < y ? -1 : x > y;
}
NSDictionary *mast_statistics_snapshot(void) {
    struct rusage cpu = {0};
    BOOL hasCPU = getrusage(RUSAGE_SELF, &cpu) == 0;
    task_vm_info_data_t info = {0};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    BOOL memory = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS;
    static id<MTLDevice> device;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ device = MTLCreateSystemDefaultDevice(); });
    GPUInterval sample[GPU_INTERVAL_CAPACITY];
    pthread_mutex_lock(&interval_lock);
    unsigned n = interval_count;
    memcpy(sample, intervals, n * sizeof *sample);
    double lost_until = overwritten_until;
    BOOL unavailable = unobserved_metal4 || !atomic_load(&enabled);
    pthread_mutex_unlock(&interval_lock);
    qsort(sample, n, sizeof *sample, interval_order);
    double now = CACurrentMediaTime(), begin = now - 1, end = begin, busy = 0;
    unsigned recent = 0;
    for (unsigned i = 0; i < n; i++) {
        double low = fmax(begin, sample[i].from), high = fmin(now, sample[i].to);
        if (high <= low) continue;
        recent++;
        low = fmax(low, end);
        if (high > low) busy += high - low;
        if (high > end) end = high;
    }
    NSString *thermal = @[@"Normal", @"Tiède", @"Chaud", @"Limitation thermique"][(NSUInteger)NSProcessInfo.processInfo.thermalState];
    return @{@"memoryFootprintBytes": memory ? @(info.phys_footprint) : NSNull.null,
             @"processCPUSeconds": hasCPU ? @(cpu.ru_utime.tv_sec + cpu.ru_utime.tv_usec / 1e6 + cpu.ru_stime.tv_sec + cpu.ru_stime.tv_usec / 1e6) : NSNull.null,
             @"thermalLevel": @(NSProcessInfo.processInfo.thermalState), @"lowPowerMode": @(NSProcessInfo.processInfo.lowPowerModeEnabled),
             @"gpuObservedIntervals": @(recent), @"gpuObservationSaturated": @(lost_until > begin),
             @"memoryAvailableBytes": @(os_proc_available_memory()), @"metalAllocatedBytes": @(device.currentAllocatedSize),
             @"gpuName": device.name ?: @"GPU Apple", @"thermalState": thermal,
             @"gpuBusyPercent": recent && !unavailable && lost_until <= begin ? @(fmin(100, busy * 100)) : NSNull.null,
             @"gpuMetric": @"Union of completed Metal / Metal 4 workload GPU intervals over one second; observed execution span, not shader utilization"};
}
