// SPDX-License-Identifier: AGPL-3.0-only
#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN
// Reparents the existing desktop, including its Metal layers. No image copy,
// extra drawable, guest resize or background execution is introduced.
@interface MastMiniPlayerHost : NSObject
@property(nonatomic, readonly) BOOL active;
- (instancetype)initWithContent:(UIView *)content parent:(UIView *)parent;
- (void)setActive:(BOOL)active;
- (void)attachToView:(UIView *)view;
- (void)detachFromView:(UIView *)view;
- (NSDictionary *)snapshot;
@end
NS_ASSUME_NONNULL_END
