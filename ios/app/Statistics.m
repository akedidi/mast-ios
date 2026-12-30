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

typedef struct { double from, to; } GPUInterval;
static GPUInterval intervals[512];
static unsigned interval_count, next_interval;
static pthread_mutex_t interval_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic BOOL enabled;
static _Atomic BOOL metal4;
void mast_statistics_metal4_submission(void) { atomic_store(&metal4, YES); }
void mast_statistics_new_session(void) {
    pthread_mutex_lock(&interval_lock);
    interval_count = next_interval = 0;
    pthread_mutex_unlock(&interval_lock);
    atomic_store(&metal4, NO);
}
void mast_statistics_enable(BOOL yes) { atomic_store(&enabled, yes); }
void mast_statistics_record(id<MTLCommandBuffer> buffer) {
    if (!atomic_load(&enabled)) return;
    [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        double from = completed.GPUStartTime, to = completed.GPUEndTime;
        if (from <= 0 || to <= from) return;
        pthread_mutex_lock(&interval_lock);
        intervals[next_interval] = (GPUInterval){from, to};
        next_interval = (next_interval + 1) % 512;
        if (interval_count < 512) interval_count++;
        pthread_mutex_unlock(&interval_lock);
    }];
}
static int interval_order(const void *a, const void *b) {
    double x = ((const GPUInterval *)a)->from, y = ((const GPUInterval *)b)->from;
    return x < y ? -1 : x > y;
}
NSDictionary *mast_statistics_snapshot(void) {
    task_vm_info_data_t info = {0};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    BOOL memory = task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS;
    static id<MTLDevice> device;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ device = MTLCreateSystemDefaultDevice(); });
    GPUInterval sample[512];
    pthread_mutex_lock(&interval_lock);
    unsigned n = interval_count;
    memcpy(sample, intervals, n * sizeof *sample);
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
             @"memoryAvailableBytes": @(os_proc_available_memory()), @"metalAllocatedBytes": @(device.currentAllocatedSize),
             @"gpuName": device.name ?: @"GPU Apple", @"thermalState": thermal,
             @"gpuBusyPercent": recent && atomic_load(&enabled) && !atomic_load(&metal4) ? @(fmin(100, busy * 100)) : NSNull.null,
             @"gpuMetric": @"Union of observed Metal command-buffer GPU intervals over one second; unavailable for unobserved Metal 4 submissions"};
}
