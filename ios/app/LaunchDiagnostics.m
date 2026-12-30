// SPDX-License-Identifier: AGPL-3.0-only
#import "LaunchDiagnostics.h"
#import <QuartzCore/QuartzCore.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>
#include <math.h>
#include <string.h>

static pthread_mutex_t launch_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint64_t generation;
static _Atomic BOOL awaiting_frame;
static NSMutableDictionary *record;
static NSString *record_path;
static double began, ended, engine, first_frame;

static NSDictionary *snapshot_locked(void) {
    if (!record) return @{};
    NSMutableDictionary *copy = [record mutableCopy];
    copy[@"elapsedSeconds"] = @(fmax(0, (ended ?: CACurrentMediaTime()) - began));
    if (engine) copy[@"engineStartedSeconds"] = @(engine - began);
    if (first_frame) copy[@"firstPresentedSeconds"] = @(first_frame - began);
    return copy;
}
static void persist_locked(void) {
    NSDictionary *copy = snapshot_locked();
    NSString *path = record_path;
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = dispatch_queue_create("mast.launch-diagnostics", DISPATCH_QUEUE_SERIAL); });
    dispatch_async(queue, ^{
        NSData *data = [NSJSONSerialization dataWithJSONObject:copy options:NSJSONWritingPrettyPrinted error:nil];
        [data writeToFile:path atomically:YES];
    });
}
void mast_launch_begin(NSString *program, int mode, BOOL jit_ready) {
    NSString *folder = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents/LaunchDiagnostics"];
    NSFileManager *fm = NSFileManager.defaultManager;
    [fm createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
    NSArray *files = [[fm contentsOfDirectoryAtPath:folder error:nil] sortedArrayUsingSelector:@selector(compare:)];
    NSMutableArray *ours = [NSMutableArray array];
    for (NSString *file in files) if ([file hasPrefix:@"launch-"] && [file hasSuffix:@".json"]) [ours addObject:file];
    while (ours.count >= 10) {
        [fm removeItemAtPath:[folder stringByAppendingPathComponent:ours.firstObject] error:nil];
        [ours removeObjectAtIndex:0];
    }
    pthread_mutex_lock(&launch_lock);
    began = CACurrentMediaTime(); ended = engine = first_frame = 0;
    uint64_t current = atomic_fetch_add(&generation, 1) + 1;
    NSTimeInterval wall = NSDate.date.timeIntervalSince1970;
    record_path = [folder stringByAppendingPathComponent:[NSString stringWithFormat:@"launch-%.3f-%@.json", wall, NSUUID.UUID.UUIDString]];
    record = [@{@"program": program, @"pid": @(getpid()), @"generation": @(current), @"startedAt": @(wall),
        @"executionMode": @(mode), @"jitAlreadyReady": @(jit_ready), @"phase": @"preparing", @"finished": @NO} mutableCopy];
    atomic_store(&awaiting_frame, YES);
    persist_locked();
    dprintf(1, "Mast launch: 0.000 s · preparing · %s · JIT ready=%d\n", program.UTF8String, jit_ready);
    pthread_mutex_unlock(&launch_lock);
}
void mast_launch_phase(const char *phase) {
    pthread_mutex_lock(&launch_lock);
    if (record) {
        record[@"phase"] = [NSString stringWithUTF8String:phase];
        double elapsed = CACurrentMediaTime() - began;
        if (!strcmp(phase, "engine")) { engine = CACurrentMediaTime(); record[@"jitPreparationSeconds"] = @(elapsed); }
        persist_locked();
        dprintf(1, "Mast launch: %.3f s · %s\n", elapsed, phase);
    }
    pthread_mutex_unlock(&launch_lock);
}
uint64_t mast_launch_generation(void) { return atomic_load(&generation); }
void mast_launch_presented(uint64_t current, double time) {
    if (!atomic_load(&awaiting_frame)) return;
    pthread_mutex_lock(&launch_lock);
    if (current == atomic_load(&generation) && !first_frame && !ended && record && time >= began) {
        first_frame = time;
        record[@"phase"] = @"first-frame";
        atomic_store(&awaiting_frame, NO);
        persist_locked();
        dprintf(1, "Mast launch: %.3f s · first-presented-image (not a playable-scene measurement)\n", time - began);
    }
    pthread_mutex_unlock(&launch_lock);
}
void mast_launch_end(const char *reason, int status, int error) {
    pthread_mutex_lock(&launch_lock);
    if (record) {
        ended = CACurrentMediaTime();
        record[@"phase"] = [NSString stringWithUTF8String:reason]; record[@"finished"] = @YES;
        record[@"exitStatus"] = @(status); record[@"runtimeError"] = @(error);
        atomic_store(&awaiting_frame, NO);
        persist_locked();
    }
    pthread_mutex_unlock(&launch_lock);
}
NSDictionary *mast_launch_snapshot(void) {
    pthread_mutex_lock(&launch_lock);
    NSDictionary *copy = snapshot_locked();
    pthread_mutex_unlock(&launch_lock);
    return copy;
}
