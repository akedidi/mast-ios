// SPDX-License-Identifier: AGPL-3.0-only
#import "../../app/Graphics.h"

NSDictionary *MastGraphicsPolicyChecks(void) {
    NSDictionary *caps = @{@"spatial": @YES, @"hdr": @YES, @"maximumRefreshRate": @120};
    NSDictionary *unsupported = @{@"spatial": @NO, @"hdr": @NO, @"maximumRefreshRate": @60};
    NSMutableArray *failures = [NSMutableArray array];
    void (^require)(BOOL, NSString *) = ^(BOOL ok, NSString *message) { if (!ok) [failures addObject:message]; };
    NSDictionary *settings = @{@"upscaler": @"metalfx-spatial", @"hdr": @YES, @"fpsLimit": @40,
        @"upscaleFactor": @1.5, @"textureLodBias": @-0.25};
    NSString *enabled = mast_graphics_config(settings, caps);
    require([enabled containsString:@"d3d12.metalSpatialUpscale = True"], @"Spatial must reach Direct3D 12");
    require([enabled containsString:@"d3d11.metalSpatialUpscale = True"], @"Spatial must reach Direct3D 11");
    require([enabled containsString:@"Factor = 1.5000"], @"Factors must use a decimal dot");
    require([enabled containsString:@"Rate = 40"], @"40 FPS must reach the frame pacer");
    require([enabled containsString:@"Bias = -0.2500"], @"Texture bias must be preserved");
    require([enabled containsString:@"dxgi.forceSDR = False"], @"Supported HDR must be exposed");
    NSString *fallback = mast_graphics_config(settings, unsupported);
    require(![fallback containsString:@"Upscale = True"], @"Unsupported spatial must fall back");
    require([fallback containsString:@"forceSDR = True"], @"Unsupported HDR must stay SDR");
    NSString *invalid = mast_graphics_config(@{@"upscaler": @"metalfx-spatial; dxgi.forceSDR = False", @"fpsLimit": @35,
        @"upscaleFactor": @100, @"textureLodBias": @(-INFINITY)}, caps);
    require(![invalid containsString:@"Upscale = True"], @"Unknown upscalers must not inject bridge options");
    require([invalid containsString:@"Factor = 2.0000"], @"Factors must be bounded");
    require([invalid containsString:@"Rate = 0"], @"Unknown FPS settings must not reach the pacer");
    require([invalid containsString:@"Bias = 0.0000"], @"Non-finite biases must use the default");
    NSString *capped = mast_graphics_config(@{@"fpsLimit": @120}, unsupported);
    require([capped containsString:@"Rate = 60"], @"Frame cap must respect the display");
    NSDictionary *fg120 = @{@"maximumRefreshRate": @120, @"frameGenerationIntegrated": @YES};
    NSDictionary *fg60 = @{@"maximumRefreshRate": @60, @"frameGenerationIntegrated": @YES};
    require([mast_graphics_config(@{@"frameGeneration": @YES, @"fpsLimit": @120}, fg120) containsString:@"Rate = 60"], @"Interpolation must reserve display time on a 120 Hz screen");
    require([mast_graphics_config(@{@"frameGeneration": @YES, @"fpsLimit": @0}, fg60) containsString:@"Rate = 30"], @"Unlimited interpolation must fit a 60 Hz screen");
    require([mast_graphics_config(@{@"frameGeneration": @YES, @"fpsLimit": @40}, fg120) containsString:@"Rate = 40"], @"40 rendered FPS must remain selectable with interpolation");
    require([mast_graphics_config(@{@"frameGeneration": @YES, @"fpsLimit": @120}, unsupported) containsString:@"Rate = 60"], @"Unavailable interpolation must retain the ordinary cap");
    CAFrameRateRange adaptive = mast_graphics_refresh_policy(@{@"adaptiveRefresh": @YES, @"fpsLimit": @0}, caps);
    require(adaptive.minimum == 30 && adaptive.maximum == 120 && adaptive.preferred == 120, @"Adaptive mode must request a range, not a fixed 120 Hz rate");
    CAFrameRateRange fixed = mast_graphics_refresh_policy(@{@"adaptiveRefresh": @NO, @"fpsLimit": @0}, caps);
    require(fixed.minimum == 60 && fixed.maximum == 60, @"Disabled adaptive mode must retain the ordinary cadence");
    CAFrameRateRange low = mast_graphics_refresh_policy(@{@"adaptiveRefresh": @YES}, unsupported);
    require(low.minimum == 60 && low.maximum == 60, @"A 60 Hz screen must not advertise an adaptive range");
    CAFrameRateRange forty = mast_graphics_refresh_policy(@{@"adaptiveRefresh": @NO, @"fpsLimit": @40}, caps);
    require(forty.minimum == 120 && forty.maximum == 120, @"Fixed 40 FPS must keep a divisible 120 Hz cadence");
    CAFrameRateRange generated = mast_graphics_refresh_policy(@{@"adaptiveRefresh": @YES, @"frameGeneration": @YES}, fg120);
    require(generated.minimum == 60 && generated.maximum == 120, @"Interpolation's adaptive range must reserve presentation slots");
    require([mast_graphics_config(@{@"fpsLimit": @0}, caps) containsString:@"Rate = 0"], @"Unlimited must remain unlimited without interpolation");
    require(mast_graphics_link_rate(10, 10 + 1.0 / 80, 120, 120) == 80, @"The guest refresh must follow the observed display-link interval");
    require(mast_graphics_link_rate(10, 10, 120, 120) == 120, @"An empty first interval must use the requested fallback");
    require(mast_graphics_link_rate(NAN, 20, 120, 60) == 60, @"Non-finite intervals must not reach the guest clock");
    require(mast_graphics_link_rate(10, 10.000001, 120, 60) == 60, @"Impossible display intervals must be bounded");
    return @{@"passed": @(failures.count == 0), @"failures": failures, @"checks": @27,
        @"scope": @"Native graphics policy: D3D11/12 options, hardware fallback, HDR opt-in, 40 FPS, refresh cap, numeric bounds and config injection rejection. No game or GPU performance claim."};
}
