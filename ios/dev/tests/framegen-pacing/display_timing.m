// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#include <stdatomic.h>
#include <assert.h>
#include <dlfcn.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "display-rate.inc"
#include "screen-timing.inc"
int main(void) { @autoreleasepool {
    setenv("MAST_IOS_FRAMEGEN", "1", 1);
    for (int rate = 24; rate <= 240; rate++) {
        mast_graphics_note_display_rate(rate);
        assert(mast_graphics_display_rate() == rate);
        struct WMTScreenTiming timing = {.display_id = 7};
        screen_timing(&timing);
        assert(timing.display_id == 7);
        assert(timing.mode_refresh_rate == rate);
        assert(fabs(timing.minimum_refresh_interval - 1. / rate) < 1e-12);
        assert(timing.minimum_refresh_interval == timing.maximum_refresh_interval);
        assert(timing.now > 0);
    }
    for (int rate = -1000; rate <= 1000; rate++) {
        if (rate >= 24 && rate <= 240) continue;
        mast_graphics_note_display_rate(rate);
        assert(mast_graphics_display_rate() == 0);
        struct WMTScreenTiming timing = {0}; screen_timing(&timing);
        assert(timing.mode_refresh_rate == 0);
    }
    mast_graphics_note_display_rate(120);
    setenv("MAST_IOS_FRAMEGEN", "0", 1);
    struct WMTScreenTiming disabled = {0}; screen_timing(&disabled);
    assert(disabled.mode_refresh_rate == 0);
    puts("PASS: live host-to-bridge cadence symbol, 24–240 Hz changes, invalid/unknown rates");
} }
