// SPDX-License-Identifier: AGPL-3.0-only
// Apple's public UIFeedbackGenerator, Core Haptics and GameController APIs.
#import "Haptics.h"
#import <UIKit/UIKit.h>
#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#include <stdatomic.h>
#include <math.h>

static _Atomic(float) strength;
static _Atomic(bool) active;
static _Atomic(uint64_t) touch_events, rumble_events;
static dispatch_queue_t line;
static CHHapticEngine *engine;
static id<CHHapticAdvancedPatternPlayer> player;
static UIImpactFeedbackGenerator *impact;

static void stop_phone(void) {
    @try { [player stopAtTime:0 error:nil]; } @catch (NSException *exception) { (void)exception; }
}
static void setup(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        line = dispatch_queue_create("mast.phone-haptics", DISPATCH_QUEUE_SERIAL);
        atomic_store(&active, UIApplication.sharedApplication.applicationState == UIApplicationStateActive);
        NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
        [center addObserverForName:UIApplicationWillResignActiveNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            (void)note; atomic_store(&active, false);
            dispatch_async(line, ^{ stop_phone(); });
        }];
        [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            (void)note; atomic_store(&active, true);
        }];
    });
}
float mast_frontend_haptics_gain(void) { return atomic_load(&active) ? atomic_load(&strength) : 0; }
void mast_haptics_configure(NSDictionary *settings) {
    NSCAssert(NSThread.isMainThread, @"Configure haptics on main thread");
    setup();
    float gain = [settings[@"hapticsIntensity"] floatValue];
    if (!settings[@"hapticsIntensity"]) gain = 0.7f;
    gain = isfinite(gain) ? fmaxf(0, fminf(1, gain)) : 0.7f;
    if (settings[@"hapticsEnabled"] && ![settings[@"hapticsEnabled"] boolValue]) gain = 0;
    float old = atomic_exchange(&strength, gain);
    if (old > 0 && gain == 0) dispatch_async(line, ^{ stop_phone(); });
}
void mast_haptics_touch(void) {
    NSCAssert(NSThread.isMainThread, @"Touch feedback on main thread");
    float gain = mast_frontend_haptics_gain();
    if (gain <= 0 || !CHHapticEngine.capabilitiesForHardware.supportsHaptics) return;
    if (!impact) impact = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    [impact impactOccurredWithIntensity:gain]; [impact prepare];
    atomic_fetch_add(&touch_events, 1);
}
void mast_frontend_rumble(uint16_t low, uint16_t high) {
    if (!line) return;
    float gain = mast_frontend_haptics_gain();
    float amount = fmaxf(low, high) / 65535.0f * gain;
    float sharpness = (float)high / fmaxf(1, (float)low + high);
    if (amount > 0) atomic_fetch_add(&rumble_events, 1);
    dispatch_async(line, ^{
        @try {
            // Recheck suspension after a queued request; no delayed vibration
            // may begin after the user has left the app.
            if (amount <= 0 || mast_frontend_haptics_gain() <= 0) { stop_phone(); return; }
            if (!CHHapticEngine.capabilitiesForHardware.supportsHaptics) return;
            if (!engine) {
                engine = [[CHHapticEngine alloc] initAndReturnError:nil];
                engine.playsHapticsOnly = YES;
                engine.resetHandler = ^{ dispatch_async(line, ^{ engine = nil; player = nil; }); };
                engine.stoppedHandler = ^(CHHapticEngineStoppedReason reason) { (void)reason; dispatch_async(line, ^{ player = nil; }); };
            }
            if (![engine startAndReturnError:nil]) return;
            if (!player) {
                CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:@[] relativeTime:0 duration:10];
                CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[event] parameters:@[] error:nil];
                player = [engine createAdvancedPlayerWithPattern:pattern error:nil]; player.loopEnabled = YES;
            }
            NSArray *parameters = @[
                [[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl value:amount relativeTime:0],
                [[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticSharpnessControl value:sharpness relativeTime:0]
            ];
            [player sendParameters:parameters atTime:0 error:nil]; [player startAtTime:0 error:nil];
        } @catch (NSException *exception) { (void)exception; engine = nil; player = nil; }
    });
}
void mast_haptics_test(void) {
    mast_haptics_touch(); mast_frontend_rumble(36000, 18000);
    float gain = mast_frontend_haptics_gain();
    NSMutableArray *engines = [NSMutableArray array];
    if (gain > 0) for (GCController *controller in GCController.controllers) {
        @try {
            CHHapticEngine *test = [controller.haptics createEngineWithLocality:GCHapticsLocalityDefault];
            if (!test) continue;
            test.playsHapticsOnly = YES;
            CHHapticEventParameter *intensity = [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:gain];
            CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:@[intensity] relativeTime:0 duration:0.18];
            CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[event] parameters:@[] error:nil];
            if ([test startAndReturnError:nil] && [[test createPlayerWithPattern:pattern error:nil] startAtTime:0 error:nil]) [engines addObject:test];
        } @catch (NSException *exception) { (void)exception; }
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 220 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        mast_frontend_rumble(0, 0);
        for (CHHapticEngine *test in engines) [test stopWithCompletionHandler:nil];
    });
}
NSDictionary *mast_haptics_snapshot(void) {
    NSMutableArray *controllers = [NSMutableArray array];
    for (GCController *controller in GCController.controllers)
        [controllers addObject:@{@"name": controller.vendorName ?: @"Controller", @"haptics": @(controller.haptics != nil)}];
    return @{@"phoneSupported": @(CHHapticEngine.capabilitiesForHardware.supportsHaptics), @"gain": @(mast_frontend_haptics_gain()),
             @"touchEvents": @(atomic_load(&touch_events)), @"rumbleEvents": @(atomic_load(&rumble_events)), @"controllers": controllers};
}
