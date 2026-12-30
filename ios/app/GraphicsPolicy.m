// SPDX-License-Identifier: AGPL-3.0-only
#import "Graphics.h"
#include <math.h>
#include <stdatomic.h>

static _Atomic int display_link_rate;
void mast_graphics_note_display_rate(int rate) {
    atomic_store_explicit(&display_link_rate, rate >= 24 && rate <= 240 ? rate : 0, memory_order_relaxed);
}
int mast_graphics_display_rate(void) {
    return atomic_load_explicit(&display_link_rate, memory_order_relaxed);
}

static double bounded(id value, double fallback, double low, double high) {
    if (![value respondsToSelector:@selector(doubleValue)]) return fallback;
    double number = [value doubleValue];
    return isfinite(number) ? fmax(low, fmin(high, number)) : fallback;
}
NSDictionary *mast_graphics_settings(NSDictionary *settings) {
    if ([settings[@"kind"] isEqual:@"game"]) return settings;
    NSMutableDictionary *effective = [settings mutableCopy];
    [effective addEntriesFromDictionary:@{@"upscaler": @"game", @"upscaleQuality": @"game",
        @"frameGeneration": @NO, @"textureLodBias": @0, @"drawableCount": @0,
        @"rayTracing": @NO, @"reduceMotionEffects": @NO}];
    return effective;
}
CAFrameRateRange mast_graphics_refresh_policy(NSDictionary *settings, NSDictionary *caps) {
    settings = mast_graphics_settings(settings);
    int maximum = (int)bounded(caps[@"maximumRefreshRate"], 60, 30, 240);
    BOOL adaptive = [(settings[@"adaptiveRefresh"] ?: @YES) boolValue] && maximum > 60;
    if (adaptive) {
        BOOL interpolation = [settings[@"frameGeneration"] boolValue] && [caps[@"frameGenerationIntegrated"] boolValue];
        return CAFrameRateRangeMake(interpolation ? 60 : 30, maximum, maximum);
    }
    int cap = (int)bounded(settings[@"fpsLimit"], 0, 0, 120);
    BOOL interpolation = [settings[@"frameGeneration"] boolValue] && [caps[@"frameGenerationIntegrated"] boolValue];
    int target = (cap == 40 || cap == 120 || interpolation) && maximum >= 120 ? 120 : MIN(60, maximum);
    return CAFrameRateRangeMake(target, target, target);
}
int mast_graphics_link_rate(double timestamp, double targetTimestamp, int maximum, int fallback) {
    maximum = MAX(30, MIN(240, maximum));
    double interval = targetTimestamp - timestamp;
    if (!isfinite(interval) || interval <= 0) return MAX(1, MIN(maximum, fallback));
    double hz = 1 / interval;
    if (hz < 10 || hz > maximum + 1) return MAX(1, MIN(maximum, fallback));
    return MAX(1, MIN(maximum, (int)lrint(hz)));
}
NSString *mast_graphics_config(NSDictionary *settings, NSDictionary *caps) {
    settings = mast_graphics_settings(settings);
    BOOL spatial = [settings[@"upscaler"] isEqual:@"metalfx-spatial"] && [caps[@"spatial"] boolValue];
    BOOL hdr = [settings[@"hdr"] boolValue] && [caps[@"hdr"] boolValue];
    int cap = (int)bounded(settings[@"fpsLimit"], 0, 0, 120);
    if (cap != 0 && cap != 30 && cap != 40 && cap != 60 && cap != 120) cap = 0;
    cap = MIN(cap, [caps[@"maximumRefreshRate"] intValue] ?: 60);
    if ([settings[@"frameGeneration"] boolValue] && [caps[@"frameGenerationIntegrated"] boolValue]) {
        // fpsLimit is rendered FPS. Leave an equally sized presentation slot for interpolation.
        int renderedMaximum = MAX(1, ([caps[@"maximumRefreshRate"] intValue] ?: 60) / 2);
        cap = cap ? MIN(cap, renderedMaximum) : renderedMaximum;
    }
    double factor = bounded(settings[@"upscaleFactor"], 1.5, 1, 2);
    double lod = bounded(settings[@"textureLodBias"], 0, -1, 1);
    // Only typed, bounded values enter the bridge's configuration language.
    // Format explicitly with a POSIX locale so French decimals remain valid.
    return [[NSString alloc] initWithFormat:@"d3d11.metalSpatialUpscale = %@; d3d12.metalSpatialUpscale = %@; d3d11.metalSpatialUpscaleFactor = %.4f; d3d12.metalSpatialUpscaleFactor = %.4f; d3d11.preferredMaxFrameRate = %d; d3d12.preferredMaxFrameRate = %d; d3d11.samplerLodBias = %.4f; d3d12.samplerLodBias = %.4f; dxgi.forceSDR = %@"
        locale:[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"], spatial ? @"True" : @"False", spatial ? @"True" : @"False",
        factor, factor, cap, cap, lod, lod, hdr ? @"False" : @"True"];
}
