// SPDX-License-Identifier: AGPL-3.0-only
// UIKit host operations used by the SwiftUI shell. Included after the host's
// private view and launch functions; all public methods run on the main thread.
static NSString *frontend_localized(NSString *key) {
    NSString *saved = [NSUserDefaults.standardUserDefaults stringForKey:@"mast.language"] ?: @"system";
    NSArray *supported = @[@"fr", @"es", @"en"];
    NSMutableArray *choices = [NSMutableArray arrayWithObject:saved];
    [choices addObjectsFromArray:NSLocale.preferredLanguages];
    NSString *language = @"en";
    for (NSString *choice in choices) {
        NSString *base = [[choice.lowercaseString stringByReplacingOccurrencesOfString:@"_" withString:@"-"] componentsSeparatedByString:@"-"].firstObject;
        if ([base isEqualToString:@"eng"]) base = @"en";
        if ([supported containsObject:base]) { language = base; break; }
    }
    NSString *path = [NSBundle.mainBundle pathForResource:language ofType:@"lproj"];
    NSBundle *bundle = path ? [NSBundle bundleWithPath:path] : nil;
    return bundle ? [bundle localizedStringForKey:key value:key table:@"Localizable"] : key;
}
static void frontend_routes(NSDictionary *settings) {
    mast_haptics_configure(settings);
    uint16_t map[16];
    NSDictionary *destinations = settings[@"mappings"];
    for (int i = 0; i < 16; i++) {
        NSNumber *to = destinations[[NSString stringWithFormat:@"%d", i]];
        map[i] = to ? to.unsignedShortValue : (uint16_t)(1u << i);
    }
    mast_frontend_pad_configure(map, [settings[@"controllerDeadzone"] floatValue], [settings[@"controllerSensitivity"] floatValue],
                               [settings[@"invertY"] boolValue], [settings[@"swapSticks"] boolValue], [settings[@"swapTriggers"] boolValue]);
    BOOL physical = GCController.controllers.count > 0;
    mast_frontend_pad_enable(running && [settings[@"kind"] isEqualToString:@"game"] && [settings[@"touchControls"] boolValue] && !physical);
    shell_show_fps = [settings[@"showFPS"] boolValue];
    mast_statistics_enable(running && [settings[@"showStatistics"] boolValue]);
}
static void frontend_refresh_policy(void) {
    if (!graphics_display_link) return;
    CAFrameRateRange next = running && active_settings ? mast_graphics_refresh_policy(active_settings, mast_graphics_capabilities()) : CAFrameRateRangeMake(60, 60, 60);
    CAFrameRateRange old = graphics_display_link.preferredFrameRateRange;
    if (next.minimum != old.minimum || next.maximum != old.maximum || next.preferred != old.preferred)
        graphics_display_link.preferredFrameRateRange = next;
}
static void frontend_renderer(NSString *program, NSDictionary *settings) {
    if (![settings[@"kind"] isEqual:@"game"] || ![program.lastPathComponent.lowercaseString isEqualToString:@"controlresonant.exe"] || ![settings[@"automaticProfile"] boolValue]) {
        profile_note = @"Affichage et commandes appliqués. Les réglages propres au programme restent dans ses préférences Windows.";
        return;
    }
    NSString *path = [(launch_container_root ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Documents/Windows"]) stringByAppendingPathComponent:@"Users/User/AppData/Local/Remedy/CONTROLResonant/renderer.ini"];
    NSData *old = [NSData dataWithContentsOfFile:path];
    id parsed = old ? [NSJSONSerialization JSONObjectWithData:old options:NSJSONReadingMutableContainers error:nil] : nil;
    if (![parsed isKindOfClass:NSMutableDictionary.class]) {
        profile_note = @"Profil portable prêt ; terminez d’abord la configuration du jeu.";
        return;
    }
    NSString *backup = [path stringByAppendingString:@".before-mast-profile"];
    if (![NSFileManager.defaultManager fileExistsAtPath:backup]) [old writeToFile:backup atomically:YES];
    NSMutableDictionary *renderer = parsed;
    int width = [settings[@"width"] intValue], height = [settings[@"height"] intValue];
    double scale = fmax(0.5, fmin(1, [settings[@"renderScale"] doubleValue]));
    renderer[@"m_iOutputResolutionX"] = @(width); renderer[@"m_iOutputResolutionY"] = @(height);
    renderer[@"m_iRenderResolutionX"] = @(((int)lrint(width * scale)) & ~1);
    renderer[@"m_iRenderResolutionY"] = @(((int)lrint(height * scale)) & ~1);
    int cap = [settings[@"fpsLimit"] intValue]; renderer[@"m_maxFrameRate"] = @(cap > 0 ? cap : -1);
    renderer[@"m_eVSync"] = @([settings[@"vsync"] boolValue] ? 1 : 0);
    renderer[@"m_eHdrQuality"] = @([settings[@"hdr"] boolValue] ? 1 : 0);
    NSString *motionBackup = [path stringByAppendingString:@".before-mast-motion-effects"];
    NSArray *motionKeys = @[@"m_eMotionBlur", @"m_bDepthOfField", @"m_bFilmGrain", @"m_bLensDistortion"];
    BOOL restoreMotion = NO;
    if ([settings[@"reduceMotionEffects"] boolValue]) {
        if (![NSFileManager.defaultManager fileExistsAtPath:motionBackup]) {
            NSMutableDictionary *original = [NSMutableDictionary dictionary];
            for (NSString *key in motionKeys) if (renderer[key]) original[key] = renderer[key];
            NSData *data = [NSJSONSerialization dataWithJSONObject:original options:0 error:nil];
            if (![data writeToFile:motionBackup atomically:YES]) {
                profile_note = @"Impossible d’enregistrer les réglages graphiques du jeu.";
                return;
            }
        }
        renderer[@"m_eMotionBlur"] = @0;
        for (NSString *key in @[@"m_bDepthOfField", @"m_bFilmGrain", @"m_bLensDistortion"]) renderer[key] = @NO;
    } else {
        NSData *data = [NSData dataWithContentsOfFile:motionBackup];
        id original = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if ([original isKindOfClass:NSDictionary.class]) {
            for (NSString *key in motionKeys) if (original[key]) renderer[key] = original[key];
            restoreMotion = YES;
        }
    }
    if ([settings[@"upscaler"] isEqual:@"fsr4-lite"] || [settings[@"upscaler"] isEqual:@"metalfx-temporal"] || [settings[@"frameGeneration"] boolValue]) {
        // Control's observed FSR API path supplies the temporal inputs. Mast owns interpolation here,
        // so the game's separate generation modes remain off to avoid double generation.
        renderer[@"m_eSSAAMethod"] = @3; renderer[@"m_eFSRFGMode"] = @0; renderer[@"m_eDLSSFGMode"] = @0;
    }
    int quality = [settings[@"graphicsPreset"] isEqualToString:@"High"] ? 2 : [settings[@"graphicsPreset"] isEqualToString:@"Medium"] ? 1 : 0;
    NSArray *keys = @[@"m_eVolumeLightQuality", @"m_eVolumetricSpotLightQuality", @"m_eShadowResolutionQuality", @"m_eShadowFilteringQuality", @"m_eShadowDetailQuality", @"m_eTextureResolution", @"m_eTextureFilteringQuality", @"m_eSSRQuality", @"m_eEffectQuality", @"m_eScatteredEntityQuantity", @"m_eHeightfieldQuality", @"m_eGIQuality", @"m_eSDFQuality", @"m_eLODDetail", @"m_eFogQuality"];
    for (NSString *key in keys) renderer[key] = @(quality);
    BOOL rays = [settings[@"rayTracing"] boolValue];
    for (NSString *key in @[@"m_eRTReflectionQuality", @"m_eRTTransparentQuality", @"m_eRTIndirectDiffuseQuality", @"m_eRTReSTIRQuality", @"m_eRTDirectLightDenoisingQuality", @"m_eRTDebrisQuality", @"m_ePTQuality", @"m_ePTDenoisingQuality"]) renderer[key] = @(rays ? 1 : 0);
    NSData *encoded = [NSJSONSerialization dataWithJSONObject:renderer options:NSJSONWritingPrettyPrinted error:nil];
    BOOL saved = [encoded writeToFile:path atomically:YES];
    if (saved && restoreMotion) [NSFileManager.defaultManager removeItemAtPath:motionBackup error:nil];
    profile_note = saved ? @"Profil Control v1 · mémoire iOS corrigée · réglages portables appliqués" : @"Impossible d’enregistrer les réglages graphiques du jeu.";
}
static void frontend_apply(NSString *program) {
    last_session_message = nil;
    mast_statistics_new_session();
    active_settings = [MastFrontend settingsForGame:program];
    // Explicit benchmark override, never written to the user's saved profiles.
    const char *testProfile = getenv("MAST_IOS_TEST_PROFILE_JSON");
    if (getenv("MAST_IOS_TEST_TOKEN") && testProfile) {
        NSData *data = [[NSString stringWithUTF8String:testProfile] dataUsingEncoding:NSUTF8StringEncoding];
        id values = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if ([values isKindOfClass:NSDictionary.class]) {
            NSMutableDictionary *test = [active_settings mutableCopy];
            [test addEntriesFromDictionary:values]; active_settings = test;
        }
    }
    if (getenv("MAST_IOS_TEST_TOKEN") && (getenv("MAST_IOS_TEST_FSR4") || getenv("MAST_IOS_TEST_FRAMEGEN") || getenv("MAST_IOS_TEST_UPSCALE_QUALITY"))) {
        NSMutableDictionary *test = [active_settings mutableCopy];
        if (getenv("MAST_IOS_TEST_FSR4")) test[@"upscaler"] = @"fsr4-lite";
        if (getenv("MAST_IOS_TEST_FRAMEGEN")) test[@"frameGeneration"] = @YES;
        if (getenv("MAST_IOS_TEST_UPSCALE_QUALITY")) test[@"upscaleQuality"] = [NSString stringWithUTF8String:getenv("MAST_IOS_TEST_UPSCALE_QUALITY")];
        active_settings = test;
    }
    NSString *environment = launch_request[@"environment"] ?: active_settings[@"windowsEnvironment"] ?: @"legacy";
    prefer_legacy_direct3d = [launch_request[@"preferLegacyDirect3D"] boolValue];
    microphone_session = [active_settings[@"microphone"] boolValue] &&
                         AVAudioApplication.sharedInstance.recordPermission == AVAudioApplicationRecordPermissionGranted;
    mast_ios_microphone(microphone_session);
    launch_container_root = frontend_container_root(environment);
    mast_graphics_update_screen(controller.view.window.screen);
    mast_graphics_begin(active_settings);
    frontend_refresh_policy();
    id arguments = launch_request[@"arguments"] ?: active_settings[@"arguments"];
    NSMutableArray *validated = [NSMutableArray array];
    NSUInteger bytes = 0;
    if ([arguments isKindOfClass:NSArray.class] && [arguments count] <= 57) {
        for (id argument in arguments) {
            if (![argument isKindOfClass:NSString.class] || [argument rangeOfString:[NSString stringWithFormat:@"%C", (unichar)0]].location != NSNotFound) { [validated removeAllObjects]; break; }
            bytes += [argument lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
            if (bytes > 8192) { [validated removeAllObjects]; break; }
            [validated addObject:argument];
        }
    }
    launch_arguments = validated;
    // The core propagates this path to children and applies per-game arguments
    // when a launcher starts them. Other sessions use the normal default file.
    frontend_apply_choices(launch_request[@"choices"]);
    [controller.view setNeedsLayout];
    frontend_routes(active_settings);
    if (!getenv("MAST_IOS_TEST_PROGRAM") || shell_profile_launch || (getenv("MAST_IOS_TEST_TOKEN") && getenv("MAST_IOS_TEST_APPLY_PROFILE"))) {
        giver = [active_settings[@"executionMode"] intValue];
        across = [active_settings[@"width"] intValue]; down = [active_settings[@"height"] intValue];
        mast_ios_screen(across, down);
        frontend_renderer(program, active_settings);
    }
    shell_fps = 0;
    mast_launch_begin(program, giver, mast_ios_jit_ready());
}
static void frontend_control_event(NSString *action) {
    dispatch_async(dispatch_get_main_queue(), ^{
        [NSNotificationCenter.defaultCenter postNotificationName:@"MastControllerNavigation" object:nil userInfo:@{@"action": action}];
    });
}
static void frontend_watch_controller(GCController *device) {
    GCExtendedGamepad *g = device.extendedGamepad;
    if (!g) return;
    g.buttonA.pressedChangedHandler = ^(GCControllerButtonInput *b, float v, BOOL held) { if (held && !running) frontend_control_event(@"activate"); };
    g.dpad.up.pressedChangedHandler = ^(GCControllerButtonInput *b, float v, BOOL held) { if (held && !running) frontend_control_event(@"previous"); };
    g.dpad.left.pressedChangedHandler = g.dpad.up.pressedChangedHandler;
    g.dpad.down.pressedChangedHandler = ^(GCControllerButtonInput *b, float v, BOOL held) { if (held && !running) frontend_control_event(@"next"); };
    g.dpad.right.pressedChangedHandler = g.dpad.down.pressedChangedHandler;
    g.buttonMenu.pressedChangedHandler = ^(GCControllerButtonInput *b, float v, BOOL held) {
        if (!held || !running) return;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 650 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (b.pressed && running) frontend_control_event(@"menu"); });
    };
}
static void frontend_watch_controllers(void) {
    for (GCController *device in GCController.controllers) frontend_watch_controller(device);
    [NSNotificationCenter.defaultCenter addObserverForName:GCControllerDidConnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
        frontend_watch_controller(note.object);
        if (running && active_settings) frontend_routes(active_settings);
    }];
    [NSNotificationCenter.defaultCenter addObserverForName:GCControllerDidDisconnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
        if (running && active_settings) frontend_routes(active_settings);
    }];
}

@implementation MastFrontend
+ (NSDictionary *)graphicsCapabilities { return mast_graphics_capabilities(); }
+ (NSArray<NSDictionary *> *)games {
    if (!running) look();
    NSMutableArray *items = [NSMutableArray array];
    NSDictionary *recent = [NSUserDefaults.standardUserDefaults dictionaryForKey:@"mast.lastPlayed"] ?: @{};
    for (NSString *program in programs) {
        if ([program hasPrefix:@"@system/"]) continue;
        NSString *name = program.lastPathComponent.stringByDeletingPathExtension;
        if ([name.lowercaseString isEqualToString:@"controlresonant"]) name = @"CONTROL Resonant";
        NSDictionary *settings = [self settingsForGame:program];
        NSString *customName = settings[@"displayName"];
        if ([customName isKindOfClass:NSString.class] && customName.length) name = customName;
        [items addObject:@{@"id": program, @"name": name, @"test": @([program hasPrefix:@"Mast-validation/"]),
                           @"kind": settings[@"kind"], @"hidden": settings[@"hidden"],
                           @"lastPlayed": recent[program] ?: @0, @"profile": @([program.lastPathComponent.lowercaseString isEqualToString:@"controlresonant.exe"])}];
    }
    return items;
}
+ (NSDictionary *)settingsForGame:(NSString *)program {
    BOOL game = [program.lastPathComponent.lowercaseString isEqualToString:@"controlresonant.exe"];
    NSString *name = program.lastPathComponent.lowercaseString;
    BOOL installer = [name hasPrefix:@"setup"] || [name hasPrefix:@"install"] || [name hasSuffix:@".msi"];
    NSMutableDictionary *settings = [@{@"executionMode": @1, @"width": @960, @"height": @540, @"renderScale": @(2.0/3.0),
        @"graphicsPreset": @"Handheld", @"fpsLimit": @0, @"vsync": @NO, @"hdr": @NO, @"rayTracing": @NO, @"reduceMotionEffects": @NO,
        @"upscaler": @"game", @"upscaleQuality": @"game", @"adaptiveRefresh": @YES, @"frameGeneration": @NO, @"upscaleFactor": @1.5, @"textureLodBias": @0.0, @"drawableCount": @0,
        @"automaticProfile": @YES, @"touchControls": @YES, @"hideTouchWithController": @YES, @"touchOpacity": @0.5, @"touchScale": @1.0,
        @"controllerDeadzone": @0.12, @"controllerSensitivity": @1.0, @"hapticsEnabled": @YES, @"hapticsIntensity": @0.7, @"invertY": @NO, @"swapSticks": @NO, @"swapTriggers": @NO,
        @"showFPS": @YES, @"showStatistics": @YES, @"showRAM": @YES, @"showGPU": @YES, @"favorite": @NO, @"mappings": @{}} mutableCopy];
    [settings addEntriesFromDictionary:@{@"kind": game ? @"game" : installer ? @"installer" : @"application", @"displayName": @"", @"hidden": @NO,
        @"inputMode": game ? @"relative" : @"trackpad", @"pointerSensitivity": @1.0, @"launchArguments": @"", @"arguments": @[]}];
    if (!game) {
        CGFloat points = controller.view.bounds.size.width ?: UIScreen.mainScreen.bounds.size.width;
        [settings addEntriesFromDictionary:@{@"width": points < 600 ? @640 : @1024, @"height": points < 600 ? @480 : @768, @"touchControls": @NO, @"showStatistics": @NO}];
    }
    NSDictionary *all = [NSUserDefaults.standardUserDefaults dictionaryForKey:@"mast.gameProfiles"];
    if ([all[program] isKindOfClass:NSDictionary.class]) [settings addEntriesFromDictionary:all[program]];
    return settings;
}
+ (void)saveSettings:(NSDictionary *)settings forGame:(NSString *)program {
    NSMutableDictionary *all = [[NSUserDefaults.standardUserDefaults dictionaryForKey:@"mast.gameProfiles"] mutableCopy] ?: [NSMutableDictionary dictionary];
    all[program] = settings;
    [NSUserDefaults.standardUserDefaults setObject:all forKey:@"mast.gameProfiles"];
    if (running && [active_program isEqualToString:program]) { active_settings = [self settingsForGame:program]; frontend_routes(active_settings); }
    [controller setNeedsUpdateOfSupportedInterfaceOrientations];
    [controller.view setNeedsLayout];
}
+ (NSDictionary *)state {
    NSMutableArray *names = [NSMutableArray array];
    for (GCController *device in GCController.controllers) [names addObject:device.vendorName ?: @"Manette"];
    if (running && active_settings) frontend_routes(active_settings);
    MastFrontendPadState pad_state = {0};
    int virtual_pad = mast_frontend_pad_read(&pad_state);
    NSMutableDictionary *status = [@{@"running": @(running), @"program": active_program ?: @"", @"fps": @(shell_fps), @"controllers": names,
             @"pid": @(getpid()), @"statisticsVisible": @([active_settings[@"showStatistics"] boolValue]),
             @"lastSessionMessage": last_session_message ?: @"",
             @"libraryLanguage": [NSUserDefaults.standardUserDefaults stringForKey:@"mast.language"] ?: @"system",
             @"touchControlsEnabled": @([active_settings[@"touchControls"] boolValue]),
             @"jitReady": @(mast_ios_jit_ready()), @"consoleMode": @(shell_console_mode), @"interfaceHidden": @(shell_chrome_hidden), @"profileNote": profile_note ?: @"",
             @"hasWindow": @(mast_ios_windows() > 0), @"virtualController": @(virtual_pad),
             @"miniPlayerActive": @(mini_player_host.active),
             @"desktopFirstResponder": @(desktop.isFirstResponder),
             @"virtualAxes": @[@(pad_state.lx), @(pad_state.ly), @(pad_state.rx), @(pad_state.ry)],
             @"width": @(across), @"height": @(down)} mutableCopy];
    [status addEntriesFromDictionary:mast_statistics_snapshot()];
    status[@"haptics"] = mast_haptics_snapshot();
    status[@"graphics"] = mast_graphics_snapshot();
    status[@"graphicsCapabilities"] = mast_graphics_capabilities();
    status[@"launch"] = mast_launch_snapshot();
    status[@"hostRefreshTarget"] = @(graphics_display_link.preferredFrameRateRange.preferred ?: 60);
    CAFrameRateRange range = graphics_display_link.preferredFrameRateRange;
    status[@"hostRefreshRange"] = @{@"minimum": @(range.minimum), @"maximum": @(range.maximum), @"preferred": @(range.preferred)};
    status[@"hostLinkObservedHz"] = @(host_link_observed_hz);
    status[@"adaptiveRefreshRequested"] = @(range.minimum < range.maximum);
    status[@"miniPlayer"] = [mini_player_host snapshot] ?: @{};
    return status;
}
+ (void)startGame:(NSString *)program {
    if (running) return;
    look();
    NSUInteger index = [programs indexOfObject:program];
    if (index == NSNotFound) return;
    NSMutableDictionary *recent = [[NSUserDefaults.standardUserDefaults dictionaryForKey:@"mast.lastPlayed"] mutableCopy] ?: [NSMutableDictionary dictionary];
    recent[program] = @([NSDate.date timeIntervalSince1970]);
    [NSUserDefaults.standardUserDefaults setObject:recent forKey:@"mast.lastPlayed"];
    UIButton *choice = [UIButton buttonWithType:0]; choice.tag = FIRST + (NSInteger)index;
    shell_profile_launch = YES;
    [[[Menu alloc] init] chosen:choice];
    shell_profile_launch = NO;
}
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments {
    return [self startProgram:executable profile:profile environment:environment arguments:arguments choices:nil];
}
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(NSString *)choices {
    return [self startProgram:executable profile:profile environment:environment arguments:arguments choices:choices preferLegacyDirect3D:NO];
}
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(NSString *)choices preferLegacyDirect3D:(BOOL)preferLegacyDirect3D {
    if (running || ![profile isKindOfClass:NSString.class] || !profile.length || profile.length > 2048 || !frontend_container_root(environment)) return NO;
    NSString *path = frontend_program_path(executable);
    if (!path || !is_program(path.fileSystemRepresentation) || ![arguments isKindOfClass:NSArray.class] || arguments.count > 57) return NO;
    NSUInteger bytes = 0;
    for (id value in arguments) {
        if (![value isKindOfClass:NSString.class] || [value rangeOfString:[NSString stringWithFormat:@"%C",(unichar)0]].location != NSNotFound) return NO;
        bytes += [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]; if (bytes > 8192) return NO;
    }
    if (choices && !frontend_choices_file(choices)) return NO;
    launch_request = @{@"profile": profile, @"environment": environment, @"arguments": [arguments copy],
                       @"choices": choices ?: @"", @"preferLegacyDirect3D": @(preferLegacyDirect3D)};
    [self startGame:executable];
    launch_request = nil;
    if (running) {
        NSMutableDictionary *recent = [[NSUserDefaults.standardUserDefaults dictionaryForKey:@"mast.lastPlayed"] mutableCopy] ?: [NSMutableDictionary dictionary];
        recent[profile] = @([NSDate.date timeIntervalSince1970]);
        [NSUserDefaults.standardUserDefaults setObject:recent forKey:@"mast.lastPlayed"];
    }
    return running;
}
+ (BOOL)setMiniPlayer:(BOOL)enabled {
    if (enabled && (!running || mast_ios_windows() == 0)) return NO;
    [self releaseControls];
    [mini_player_host setActive:enabled];
    [controller setNeedsUpdateOfPrefersPointerLocked];
    [controller setNeedsStatusBarAppearanceUpdate];
    [controller setNeedsUpdateOfHomeIndicatorAutoHidden];
    [controller setNeedsUpdateOfSupportedInterfaceOrientations];
    [controller setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
    [controller.view setNeedsLayout];
    [controller.view layoutIfNeeded];
    if (!enabled && running && mast_ios_windows() > 0) [desktop becomeFirstResponder];
    return mini_player_host.active;
}
+ (void)attachMiniPlayerToView:(UIView *)view { [mini_player_host attachToView:view]; }
+ (void)detachMiniPlayerFromView:(UIView *)view { [mini_player_host detachFromView:view]; }
+ (void)stopGame {
    launch_cancelled = YES;
    mast_frontend_pad_reset(); mast_frontend_pad_enable(0);
    if (running) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ mast_ios_stop_all(); });
}
+ (void)releaseControls { mast_frontend_pad_reset(); for (int button = 1; button <= 3; button++) mast_ios_mouse_button(button, 0); }
+ (void)touchHaptic { mast_haptics_touch(); }
+ (void)testHaptics { mast_haptics_test(); }
+ (void)interfaceHidden:(BOOL)hidden { shell_chrome_hidden = hidden; }
+ (void)key:(int)usage down:(BOOL)held { mast_ios_key(usage, held, 0, 0, 0); }
+ (void)mouseX:(int)x y:(int)y { mast_ios_mouse(x, y); }
+ (void)pointerX:(double)x y:(double)y phase:(int)phase { mast_ios_pointer(phase, 1, x, y); }
+ (void)pointerViewX:(double)x y:(double)y button:(int)button phase:(int)phase {
    if (!running || across <= 0 || down <= 0) return;
    CGPoint point = [desktop convertPoint:CGPointMake(x, y) fromView:controller.view];
    double left, top, scale = scale_of(&left, &top);
    if (scale <= 0) return;
    double px = (point.x - left) / scale, py = (point.y - top) / scale;
    if (phase == 1 && (px < 0 || py < 0 || px >= across || py >= down)) return;
    mast_ios_pointer(phase, button, fmax(0, fmin(across - 1, px)), fmax(0, fmin(down - 1, py)));
}
+ (void)mouseButton:(int)button down:(BOOL)held { if (button >= 1 && button <= 3) mast_ios_mouse_button(button, held); }
+ (void)scrollX:(int)x y:(int)y { mast_ios_mouse_wheel(x, y); }
+ (void)shortcut:(int)usage modifiers:(int)modifiers {
    if (!running || usage < 4 || usage > 115) return;
    if (modifiers & 1) mast_ios_key(0xe1, 1, 0, 0, modifiers);
    if (modifiers & 2) mast_ios_key(0xe0, 1, 0, 0, modifiers);
    if (modifiers & 4) mast_ios_key(0xe2, 1, 0, 0, modifiers);
    mast_ios_key(usage, 1, 0, 0, modifiers);
    mast_ios_key(usage, 0, 0, 0, modifiers);
    if (modifiers & 4) mast_ios_key(0xe2, 0, 0, 0, 0);
    if (modifiers & 2) mast_ios_key(0xe0, 0, 0, 0, 0);
    if (modifiers & 1) mast_ios_key(0xe1, 0, 0, 0, 0);
}
+ (void)typeText:(NSString *)value {
    if (!running || !value.length || value.length > 8192) return;
    // Use the existing host clipboard (UI_CLIP_SET = 15), then Ctrl+V.
    // Bulk key events share per-VK character state in TranslateMessage; a later
    // character can otherwise replace an earlier one before it is consumed.
    // This does not read or replace the iOS system pasteboard.
    NSData *wide = [value dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
    if (wide && mast_ios_ui(0, 15, (uint64_t)wide.bytes, wide.length / 2, 0, 0)) [self shortcut:25 modifiers:2];
}
+ (void)button:(int)mask down:(BOOL)held { mast_frontend_pad_button((uint16_t)mask, held); }
+ (void)axis:(int)axis value:(float)value { mast_frontend_pad_axis(axis, value); }
+ (void)keyboard { [(Desktop *)desktop toggle]; }
+ (void)consoleMode:(BOOL)enabled {
    shell_console_mode = enabled;
    [NSUserDefaults.standardUserDefaults setBool:enabled forKey:@"mast.consoleMode"];
    [controller setNeedsUpdateOfSupportedInterfaceOrientations];
}
+ (void)discoverControllers { [GCController startWirelessControllerDiscoveryWithCompletionHandler:^{}]; }
+ (NSString *)consoleText {
    char bytes[12001]; struct stat st;
    if (fstat(1, &st)) return @"";
    ssize_t n = pread(1, bytes, 12000, st.st_size > 12000 ? st.st_size - 12000 : 0);
    if (n <= 0) return @"";
    NSData *data = [NSData dataWithBytes:bytes length:(NSUInteger)n];
    NSString *log = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    return log ?: @"Le journal contient des données binaires.";
}
@end
