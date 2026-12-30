// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include "controller-state.h"
NS_ASSUME_NONNULL_BEGIN
@interface MastFrontend : NSObject
+ (NSArray<NSDictionary *> *)games;
+ (NSDictionary *)state;
+ (NSDictionary *)graphicsCapabilities;
+ (NSDictionary *)settingsForGame:(NSString *)program;
+ (void)saveSettings:(NSDictionary *)settings forGame:(NSString *)program;
+ (void)startGame:(NSString *)program;
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments;
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(nullable NSString *)choices;
+ (BOOL)startProgram:(NSString *)executable profile:(NSString *)profile environment:(NSString *)environment arguments:(NSArray<NSString *> *)arguments choices:(nullable NSString *)choices preferLegacyDirect3D:(BOOL)preferLegacyDirect3D;
+ (void)stopGame;
+ (void)releaseControls;
+ (void)key:(int)usage down:(BOOL)down;
+ (void)mouseX:(int)x y:(int)y;
+ (void)pointerX:(double)x y:(double)y phase:(int)phase;
+ (void)pointerViewX:(double)x y:(double)y button:(int)button phase:(int)phase;
+ (void)mouseButton:(int)button down:(BOOL)held;
+ (void)scrollX:(int)x y:(int)y;
+ (void)shortcut:(int)usage modifiers:(int)modifiers;
+ (void)typeText:(NSString *)text;
+ (void)button:(int)mask down:(BOOL)down;
+ (void)axis:(int)axis value:(float)value;
+ (void)keyboard;
+ (void)consoleMode:(BOOL)enabled;
+ (void)discoverControllers;
+ (void)touchHaptic;
+ (void)testHaptics;
+ (void)interfaceHidden:(BOOL)hidden;
+ (BOOL)setMiniPlayer:(BOOL)enabled;
+ (void)attachMiniPlayerToView:(UIView *)view NS_SWIFT_NAME(attachMiniPlayer(to:));
+ (void)detachMiniPlayerFromView:(UIView *)view NS_SWIFT_NAME(detachMiniPlayer(from:));
+ (NSString *)consoleText;
@end
// UIWindow forwards completed/cancelled touches even if a system recognizer
// consumed their view callbacks. The Swift surface releases only their owner.
void MastObserveTouchEvent(void *event);
NS_ASSUME_NONNULL_END
