// SPDX-License-Identifier: AGPL-3.0-only
#import "Graphics.h"
#include <math.h>

static double bounded(id value, double fallback, double low, double high) {
    if (![value respondsToSelector:@selector(doubleValue)]) return fallback;
    double number = [value doubleValue];
    return isfinite(number) ? fmax(low, fmin(high, number)) : fallback;
}
NSString *mast_graphics_config(NSDictionary *settings, NSDictionary *caps) {
    BOOL spatial = [settings[@"upscaler"] isEqual:@"metalfx-spatial"] && [caps[@"spatial"] boolValue];
    BOOL hdr = [settings[@"hdr"] boolValue] && [caps[@"hdr"] boolValue];
    int cap = (int)bounded(settings[@"fpsLimit"], 0, 0, 120);
    if (cap != 0 && cap != 30 && cap != 40 && cap != 60 && cap != 120) cap = 0;
    cap = MIN(cap, [caps[@"maximumRefreshRate"] intValue] ?: 60);
    double factor = bounded(settings[@"upscaleFactor"], 1.5, 1, 2);
    double lod = bounded(settings[@"textureLodBias"], 0, -1, 1);
    // Only typed, bounded values enter the bridge's configuration language.
    // Format explicitly with a POSIX locale so French decimals remain valid.
    return [[NSString alloc] initWithFormat:@"d3d11.metalSpatialUpscale = %@; d3d12.metalSpatialUpscale = %@; d3d11.metalSpatialUpscaleFactor = %.4f; d3d12.metalSpatialUpscaleFactor = %.4f; d3d11.preferredMaxFrameRate = %d; d3d12.preferredMaxFrameRate = %d; d3d11.samplerLodBias = %.4f; d3d12.samplerLodBias = %.4f; dxgi.forceSDR = %@"
        locale:[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"], spatial ? @"True" : @"False", spatial ? @"True" : @"False",
        factor, factor, cap, cap, lod, lod, hdr ? @"False" : @"True"];
}
