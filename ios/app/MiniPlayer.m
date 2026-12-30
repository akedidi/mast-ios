// SPDX-License-Identifier: AGPL-3.0-only
#import "MiniPlayer.h"

@implementation MastMiniPlayerHost {
    UIView *_content;
    __weak UIView *_parent;
    BOOL _interaction;
    UIViewAutoresizing _autoresizing;
}
- (instancetype)initWithContent:(UIView *)content parent:(UIView *)parent {
    if ((self = [super init])) { _content = content; _parent = parent; }
    return self;
}
- (void)restoreParent {
    UIView *parent = _parent;
    if (parent && _content.superview != parent) {
        // The shell is the last child. Keep the full-size desktop below it.
        [parent insertSubview:_content atIndex:0];
    }
    [_parent setNeedsLayout];
}
- (void)setActive:(BOOL)active {
    NSAssert(NSThread.isMainThread, @"Mini player is main-thread UI");
    if (_active == active) return;
    if (active) {
        _interaction = _content.userInteractionEnabled;
        _autoresizing = _content.autoresizingMask;
        [_content endEditing:YES];
        _content.userInteractionEnabled = NO;
    } else {
        [self restoreParent];
        _content.userInteractionEnabled = _interaction;
        _content.autoresizingMask = _autoresizing;
    }
    _active = active;
}
- (void)attachToView:(UIView *)view {
    NSAssert(NSThread.isMainThread, @"Mini player is main-thread UI");
    if (!_active || view == _content || [view isDescendantOfView:_content]) return;
    if (_content.superview != view) [view addSubview:_content];
    _content.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _content.frame = view.bounds;
}
- (void)detachFromView:(UIView *)view {
    NSAssert(NSThread.isMainThread, @"Mini player is main-thread UI");
    // An old SwiftUI representable can disappear after its replacement mounted.
    if (_content.superview == view) [self restoreParent];
}
- (NSDictionary *)snapshot {
    return @{@"active": @(_active), @"attached": @(_active && _content.superview != nil && _content.superview != _parent),
             @"width": @(_content.bounds.size.width), @"height": @(_content.bounds.size.height)};
}
@end
