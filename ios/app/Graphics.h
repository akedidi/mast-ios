// SPDX-License-Identifier: AGPL-3.0-only
#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include "../../include/mbi.h"

#ifdef __cplusplus
extern "C" {
#endif

// Native host policy. No Windows code or game executable is changed here.
void mast_graphics_update_screen(UIScreen *screen);
void mast_graphics_display(mbi_display *display);
NSDictionary *mast_graphics_capabilities(void);
NSString *mast_graphics_config(NSDictionary *settings, NSDictionary *capabilities);
void mast_graphics_begin(NSDictionary *settings);
void mast_graphics_configure(CAMetalLayer *layer, const mbi_layer_config *config);
NSDictionary *mast_graphics_snapshot(void);
// Explicit local diagnostic only: submits synthetic textures, never game frames.
NSDictionary *mast_graphics_probe(void);
#ifdef __cplusplus
}
#endif
