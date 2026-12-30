// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What Mullion uses of Core Graphics, declared after Apple's documentation. The displays are the Mac's: here there are
// none, as Mast's host says what the screen is (Mullion's src/mast/mast_view.m).

#include <CoreFoundation/CoreFoundation.h>

typedef double CGFloat;
typedef struct { CGFloat x, y; } CGPoint;
typedef struct { CGFloat width, height; } CGSize;
typedef struct { CGPoint origin; CGSize size; } CGRect;
typedef struct CGColorSpace *CGColorSpaceRef;
static inline CGSize CGSizeMake(CGFloat width, CGFloat height) { return (CGSize){ width, height }; }
static inline CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat width, CGFloat height) { return (CGRect){ { x, y }, { width, height } }; }
static inline bool CGSizeEqualToSize(CGSize a, CGSize b) { return a.width == b.width && a.height == b.height; }

__BEGIN_DECLS
extern const CFStringRef kCGColorSpaceSRGB, kCGColorSpaceExtendedLinearSRGB, kCGColorSpaceITUR_2020_sRGBGamma, kCGColorSpaceITUR_2100_PQ;
CGColorSpaceRef CGColorSpaceCreateWithName(CFStringRef);
CFStringRef CGColorSpaceGetName(CGColorSpaceRef);
void CGColorSpaceRelease(CGColorSpaceRef);
__END_DECLS

typedef uint32_t CGDirectDisplayID, CGDisplayChangeSummaryFlags;
typedef int32_t CGError;
typedef struct CGDisplayMode *CGDisplayModeRef;
enum { kCGErrorSuccess = 0, kCGNullDirectDisplay = 0, kCGDisplayBeginConfigurationFlag = 1 };
static inline CGDirectDisplayID CGMainDisplayID(void) { return 1; }
static inline bool CGDisplayIsMain(CGDirectDisplayID display) { return display == 1; }
static inline CGError CGGetOnlineDisplayList(uint32_t most, CGDirectDisplayID *displays, uint32_t *count) {
    if (most && displays) *displays = 1;
    *count = 1;
    return kCGErrorSuccess;
}
static inline CGDirectDisplayID CGDisplayMirrorsDisplay(CGDirectDisplayID display) { (void)display; return kCGNullDirectDisplay; }
static inline CGDisplayModeRef CGDisplayCopyDisplayMode(CGDirectDisplayID display) { (void)display; return 0; }
static inline double CGDisplayModeGetRefreshRate(CGDisplayModeRef mode) { (void)mode; return 0; }
static inline void CGDisplayModeRelease(CGDisplayModeRef mode) { (void)mode; }
static inline CGError CGDisplayRegisterReconfigurationCallback(void (*callback)(CGDirectDisplayID, CGDisplayChangeSummaryFlags, void *), void *info) {
    (void)callback; (void)info;
    return kCGErrorSuccess;
}

static inline uint32_t CGDisplayIsMain(CGDirectDisplayID display) { return display == CGMainDisplayID(); }
