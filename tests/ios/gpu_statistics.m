// SPDX-License-Identifier: AGPL-3.0-only
// Host-only regression tests: no iPhone, simulator, or running application access.
#import <QuartzCore/QuartzCore.h>
#import <os/proc.h>
#include <assert.h>
static double test_now = 1000;
static double test_clock(void) { return test_now; }
#define CACurrentMediaTime test_clock
#define os_proc_available_memory() ((size_t)0)
#import "../../ios/app/Statistics.m"

@interface Feedback : NSObject
@property double GPUStartTime, GPUEndTime;
@property NSError *error;
@end
@implementation Feedback
@end
@interface Options : MTL4CommitOptions
@property NSMutableArray *handlers;
@end
@implementation Options
- (instancetype)init { if ((self = [super init])) _handlers = [NSMutableArray new]; return self; }
- (void)addFeedbackHandler:(MTL4CommitFeedbackHandler)handler { [self.handlers addObject:[handler copy]]; }
@end
@interface Buffer : NSObject
@property (copy) void (^completion)(id);
@end
@implementation Buffer
- (void)addCompletedHandler:(void (^)(id))handler { self.completion = handler; }
@end
static void feedback(Options *options, double from, double to) {
    Feedback *f = [Feedback new]; f.GPUStartTime = from; f.GPUEndTime = to;
    for (MTL4CommitFeedbackHandler handler in options.handlers) handler((id)f);
}
static void expect(double percent) {
    id value = mast_statistics_snapshot()[@"gpuBusyPercent"];
    assert([value isKindOfClass:NSNumber.class]);
    assert(fabs([value doubleValue] - percent) < 0.001);
}
static void unavailable(void) { assert(mast_statistics_snapshot()[@"gpuBusyPercent"] == NSNull.null); }

static int front_balance, plain_commits, option_commits;
static BOOL delegate_to_plain;
static id received_options;
static void front_begin(BOOL background) { (void)background; front_balance++; }
static void front_end(void) { front_balance--; }
#define MAST_APPLE_SDK 1
#include "commit-hooks.inc"
static void original_plain(id queue, SEL selector, const id __unsafe_unretained *all, NSUInteger n) {
    (void)queue; (void)selector; (void)all; (void)n; plain_commits++;
}
static void original_options(id queue, SEL selector, const id __unsafe_unretained *all, NSUInteger n, id options) {
    (void)selector; option_commits++; received_options = options;
    if (delegate_to_plain) some_committed(queue, @selector(commit:count:), all, n);
}
int main(void) { @autoreleasepool {
    mast_statistics_enable(YES);
    Options *options = [Options new];
    __block int engine_calls = 0;
    [options addFeedbackHandler:^(id<MTL4CommitFeedback> f) { (void)f; engine_calls++; }];
    assert(mast_statistics_metal4_options(options) == options);
    mast_statistics_metal4_options(options);
    assert(options.handlers.count == 2); // engine callback preserved, no accumulating observers
    test_now = 1001;
    feedback(options, 1000.1, 1000.4);
    feedback(options, 1000.3, 1000.6);
    feedback(options, 1000.1, 1000.4); // overlapping and duplicate callbacks never double-count
    expect(50);
    assert(engine_calls == 3);
    feedback(options, NAN, 1001); feedback(options, 1001, INFINITY);
    feedback(options, 1000.8, 1000.7); expect(50);
    Buffer *buffer = [Buffer new]; mast_statistics_record((id)buffer);
    Feedback *legacy = [Feedback new]; legacy.GPUStartTime = 1000.5; legacy.GPUEndTime = 1000.8;
    buffer.completion(legacy); expect(70); // mixed legacy and Metal 4 share one union
    mast_statistics_new_session();
    feedback(options, 1000.1, 1000.9); buffer.completion(legacy); unavailable();
    test_now = 1002; feedback(options, 1001.1, 1001.3); expect(20); // reused options survive session reset
    mast_statistics_enable(NO); feedback(options, 1001.5, 1001.9); unavailable();
    mast_statistics_enable(YES); buffer.completion(legacy); unavailable();
    test_now = 1003; feedback(options, 1002.1, 1002.2); expect(10);
    test_now = 1005; unavailable(); // stale samples are not reported as idle GPU
    for (int i = 0; i <= GPU_INTERVAL_CAPACITY; i++) feedback(options, 1004.1, 1004.2);
    unavailable(); assert([mast_statistics_snapshot()[@"gpuObservationSaturated"] boolValue]);
    test_now = 1006; feedback(options, 1005.1, 1005.2); expect(10);
    assert(![mast_statistics_snapshot()[@"gpuObservationSaturated"] boolValue]);
    mast_statistics_metal4_submission(); unavailable();
    mast_statistics_new_session();
    // Exercise the actual app commit wrappers, including nested entry-point delegation.
    commit_some = original_plain; commit_with = original_options;
    delegate_to_plain = YES;
    some_committed(nil, @selector(commit:count:), NULL, 1);
    assert(option_commits == 1 && plain_commits == 1 && received_options != nil);
    assert(front_balance == 0 && metal4_commit_depth == 0);
    with_committed(nil, @selector(commit:count:options:), NULL, 1, options);
    assert(received_options == options && options.handlers.count == 2);
    assert(option_commits == 2 && plain_commits == 2 && front_balance == 0);
    mast_statistics_enable(NO);
    some_committed(nil, @selector(commit:count:), NULL, 1);
    assert(option_commits == 2 && plain_commits == 3 && front_balance == 0);
    puts("PASS: GPU interval union, Metal 4 callbacks, options reuse, sessions, saturation, commit delegation");
} }
