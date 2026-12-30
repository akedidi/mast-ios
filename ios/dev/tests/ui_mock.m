// SPDX-License-Identifier: AGPL-3.0-only
// UI-only simulator backend: no Windows runtime or measured game performance.
#import "ui_mock.h"
#import "../../app/MiniPlayer.h"
static BOOL session;
static MastMiniPlayerHost *miniHost;
static UIView *miniParent;
static BOOL gameSession, controller;
static int releases;
static BOOL interfaceHidden;
static void input_event(NSDictionary *event) {
    if (!getenv("MAST_UI_INTERACTIVE")) return;
    NSString *path = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents/touch-delivery.jsonl"];
    NSMutableData *data = [[NSJSONSerialization dataWithJSONObject:event options:0 error:nil] mutableCopy];
    [data appendBytes:"\n" length:1];
    FILE *file = fopen(path.fileSystemRepresentation, "ab");
    if (file) { fwrite(data.bytes, 1, data.length, file); fclose(file); }
}
void MastMockSession(BOOL value) { [miniHost setActive:NO]; session = value; gameSession = NO; }
void MastMockGameSession(BOOL value) { [miniHost setActive:NO]; session = value; gameSession = value; }
void MastMockControllers(BOOL value) { controller = value; }
int MastMockReleaseCount(void) { return releases; }
@implementation MastFrontend
+ (NSDictionary *)graphicsCapabilities { return @{@"spatial": @YES, @"temporal": @YES, @"adaptiveRefresh": @YES, @"dlssCompatibility": @YES, @"nvidiaDLSSNative": @NO, @"frameInterpolationHardware": @YES, @"frameGenerationIntegrated": @YES, @"fsr4Integrated": @YES, @"hdr": @YES, @"rayTracing": @YES, @"maximumRefreshRate": @120}; }
+ (NSArray *)games {
    const char *fixture = getenv("MAST_UI_LAUNCHER_FIXTURE");
    if (fixture) {
        NSDictionary *steam = @{@"id": @"steam/steam.exe", @"name": @"Steam installer", @"kind": @"installer", @"hidden": @NO, @"test": @NO, @"lastPlayed": @1, @"profile": @NO};
        NSDictionary *gog = @{@"id": @"@windows/Program Files (x86)/GOG Galaxy/GalaxyClient.exe", @"name": @"GOG Galaxy", @"kind": @"application", @"hidden": @NO, @"test": @NO, @"lastPlayed": @1, @"profile": @NO};
        NSDictionary *game = @{@"id": @"CONTROLResonant/CONTROLResonant.exe", @"name": @"CONTROL Resonant", @"kind": @"game", @"hidden": @NO, @"test": @NO, @"lastPlayed": @2, @"profile": @YES};
        return strcmp(fixture, "steam") == 0 ? @[steam, game] : strcmp(fixture, "gog") == 0 ? @[gog, game] : @[steam, gog, game];
    }
    return @[@{@"id": @"Notes/Notes.exe", @"name": @"Notes et documents", @"kind": @"application", @"hidden": @NO, @"test": @NO, @"lastPlayed": @3, @"profile": @NO},
             @{@"id": @"CONTROLResonant/CONTROLResonant.exe", @"name": @"CONTROL Resonant", @"kind": @"game", @"hidden": @NO, @"test": @NO, @"lastPlayed": @2, @"profile": @YES},
             @{@"id": @"Setup/setup.exe", @"name": @"Installateur d’une application Windows", @"kind": @"installer", @"hidden": @NO, @"test": @NO, @"lastPlayed": @1, @"profile": @NO}];
}
+ (NSDictionary *)settingsForGame:(NSString *)program {
    BOOL game = [program containsString:@"CONTROL"];
    NSMutableDictionary *values = [@{@"executionMode": @1, @"width": game ? @960 : @1024, @"height": game ? @540 : @768, @"renderScale": @(2.0/3),
      @"graphicsPreset": @"Handheld", @"fpsLimit": @0, @"vsync": @NO, @"hdr": @NO, @"rayTracing": @NO, @"reduceMotionEffects": @NO, @"automaticProfile": @YES,
      @"upscaler": @"game", @"upscaleQuality": @"game", @"adaptiveRefresh": @YES, @"frameGeneration": @NO, @"upscaleFactor": @1.5, @"textureLodBias": @0, @"drawableCount": @0,
      @"touchControls": @(game), @"hideTouchWithController": @YES, @"touchOpacity": @0.5, @"touchScale": @1.0,
      @"controllerDeadzone": @0.12, @"controllerSensitivity": @1, @"hapticsEnabled": @YES, @"hapticsIntensity": @0.7, @"invertY": @NO, @"swapSticks": @NO, @"swapTriggers": @NO,
      @"showFPS": @YES, @"showStatistics": @NO, @"showRAM": @YES, @"showGPU": @YES, @"favorite": @NO, @"mappings": @{},
      @"kind": game ? @"game" : @"application", @"displayName": @"", @"hidden": @NO, @"inputMode": game ? @"relative" : @"trackpad",
      @"pointerSensitivity": @1, @"launchArguments": @""} mutableCopy];
    NSDictionary *saved = [[NSUserDefaults standardUserDefaults] dictionaryForKey:program];
    if (saved) [values addEntriesFromDictionary:saved];
    return values;
}
+ (void)saveSettings:(NSDictionary *)settings forGame:(NSString *)program { [NSUserDefaults.standardUserDefaults setObject:settings forKey:program]; }
+ (NSDictionary *)state { return @{@"running": @(session), @"program": session ? (gameSession ? @"CONTROLResonant/CONTROLResonant.exe" : @"Notes/Notes.exe") : @"", @"jitReady": @NO,
    @"consoleMode": @NO, @"hasWindow": @(session), @"miniPlayerActive": @(miniHost.active), @"controllers": controller ? @[@"Manette de test simulée"] : @[], @"width": @1024, @"height": @768, @"gpuName": @"Validation interface uniquement"}; }
+ (void)startGame:(NSString *)program { session = YES; }
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments {
    (void)executable; (void)profile; (void)environment; (void)arguments; session = YES; return YES;
}
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(NSString *)choices {
    return [self startProgram:executable profile:profile environment:environment arguments:arguments];
}
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(NSString *)choices preferLegacyDirect3D:(BOOL)preferLegacyDirect3D {
    (void)preferLegacyDirect3D;
    return [self startProgram:executable profile:profile environment:environment arguments:arguments choices:choices];
}
+ (void)stopGame { session = NO; }
+ (BOOL)setMiniPlayer:(BOOL)enabled {
    if (enabled && !session) return NO;
    if (!miniHost) {
        miniParent = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 960, 540)];
        UIView *content = [[UIView alloc] initWithFrame:miniParent.bounds];
        content.backgroundColor = [UIColor colorWithRed:0.08 green:0.14 blue:0.2 alpha:1];
        UILabel *label = [[UILabel alloc] initWithFrame:content.bounds];
        label.text = @"Windows simulé\nValidation de l’interface"; label.numberOfLines = 2;
        label.textAlignment = NSTextAlignmentCenter; label.textColor = UIColor.whiteColor;
        label.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [content addSubview:label]; [miniParent addSubview:content];
        miniHost = [[MastMiniPlayerHost alloc] initWithContent:content parent:miniParent];
    }
    [self releaseControls]; [miniHost setActive:enabled]; return miniHost.active;
}
+ (void)attachMiniPlayerToView:(UIView *)view { [miniHost attachToView:view]; }
+ (void)detachMiniPlayerFromView:(UIView *)view { [miniHost detachFromView:view]; }
+ (void)releaseControls { releases++; }
+ (void)key:(int)usage down:(BOOL)down {}
+ (void)mouseX:(int)x y:(int)y {}
+ (void)pointerX:(double)x y:(double)y phase:(int)phase {}
+ (void)pointerViewX:(double)x y:(double)y button:(int)button phase:(int)phase {}
+ (void)mouseButton:(int)button down:(BOOL)held {}
+ (void)scrollX:(int)x y:(int)y {}
+ (void)shortcut:(int)usage modifiers:(int)modifiers { input_event(@{@"usage": @(usage), @"modifiers": @(modifiers)}); }
+ (void)typeText:(NSString *)text {}
+ (void)button:(int)mask down:(BOOL)held { input_event(@{@"mask": @(mask), @"down": @(held)}); }
+ (void)axis:(int)axis value:(float)value { input_event(@{@"axis": @(axis), @"value": @(value)}); }
+ (void)touchHaptic {}
+ (void)testHaptics {}
+ (void)interfaceHidden:(BOOL)hidden { interfaceHidden = hidden; }
+ (void)keyboard {}
+ (void)consoleMode:(BOOL)enabled {}
+ (void)discoverControllers {}
+ (NSString *)consoleText { return @"Validation de l’interface SwiftUI. Aucun moteur Windows dans ce simulateur."; }
@end
NSDictionary *MastMiniPlayerHostChecks(void) {
    UIView *parent = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 900, 600)];
    UIView *content = [[UIView alloc] initWithFrame:parent.bounds];
    [parent addSubview:content];
    CALayer *rendered = [CALayer layer]; [content.layer addSublayer:rendered];
    MastMiniPlayerHost *host = [[MastMiniPlayerHost alloc] initWithContent:content parent:parent];
    UIView *first = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 300, 170)];
    UIView *second = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 200, 120)];
    [host attachToView:first];
    BOOL gated = content.superview == parent;
    for (int i = 0; i < 8; i++) {
        [host setActive:YES]; [host attachToView:first];
        gated &= host.active && content.superview == first && !content.userInteractionEnabled;
        first.bounds = CGRectMake(0, 0, 310 + i, 180 + i);
        [host attachToView:first];
        gated &= CGRectEqualToRect(content.frame, first.bounds);
        [host attachToView:second]; [host detachFromView:first];
        gated &= content.superview == second && rendered.superlayer == content.layer;
        [host setActive:NO]; [host detachFromView:second];
        gated &= !host.active && content.superview == parent && content.userInteractionEnabled;
    }
    return @{@"passed": @(gated), @"scope": @"Real UIKit reparenting of the same desktop/layer, resize, 8 restore cycles, inactive guard and stale-host detach; no game or system PiP claim"};
}
extern void *MastCreateLayoutHarness(void);
@interface MastUIApp : UIResponder <UIApplicationDelegate>
@property(strong) UIWindow *window;
@end
@implementation MastUIApp
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    return YES;
}
@end
@interface MastUITouchWindow : UIWindow
@end
@implementation MastUITouchWindow
- (void)sendEvent:(UIEvent *)event { [super sendEvent:event]; MastObserveTouchEvent((__bridge void *)event); }
@end
@interface MastUIScene : UIResponder <UIWindowSceneDelegate>
@property(strong) UIWindow *window;
@end
@implementation MastUIScene
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    self.window = [[MastUITouchWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    self.window.rootViewController = CFBridgingRelease(MastCreateLayoutHarness());
    [self.window makeKeyAndVisible];
}
@end
int main(int argc, char **argv) { @autoreleasepool { return UIApplicationMain(argc, argv, nil, @"MastUIApp"); } }
