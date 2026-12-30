// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#ifdef __OBJC__
#import <UIKit/UIKit.h>
// Install once on the main thread. Coordinates are those of the Windows
// desktop after its aspect-fit transform, relative to `content`.
void mast_native_services_install(UIViewController *presenter, UIView *content);
void mast_native_services_layout(double left, double top, double scale);
#endif
