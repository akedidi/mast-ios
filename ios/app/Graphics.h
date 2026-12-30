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
// Latest valid CADisplayLink cadence, not a claim about panel scanout. Zero means unknown.
void mast_graphics_note_display_rate(int rate);
int mast_graphics_display_rate(void);
void mast_graphics_display(mbi_display *display);
NSDictionary *mast_graphics_capabilities(void);
// Runtime-only policy; saved game choices survive switching the program's type.
NSDictionary *mast_graphics_settings(NSDictionary *settings);
NSString *mast_graphics_config(NSDictionary *settings, NSDictionary *capabilities);
CAFrameRateRange mast_graphics_refresh_policy(NSDictionary *settings, NSDictionary *capabilities);
int mast_graphics_link_rate(double timestamp, double targetTimestamp, int maximum, int fallback);
void mast_graphics_begin(NSDictionary *settings);
void mast_graphics_end(void);
uint64_t mast_graphics_session_id(void);
void mast_graphics_frame_event(int kind, uint64_t session, double presentedTime);
void mast_graphics_frame_input_source(uint64_t session, int source);
void mast_graphics_external_frame_generation(uint64_t session, int active);
// source: AMD=1, NGX/D3D11=2, NGX/D3D12=3. Counts accepted encodes, never displayed FPS.
void mast_graphics_temporal_dispatch(uint64_t session, int source, int feature, int accepted,
                                    unsigned width, unsigned height, unsigned outWidth, unsigned outHeight);
void mast_graphics_configure(CAMetalLayer *layer, const mbi_layer_config *config);
NSDictionary *mast_graphics_snapshot(void);
// Explicit local diagnostic only: submits synthetic textures, never game frames.
NSDictionary *mast_graphics_probe(void);
#ifdef __cplusplus
}
#endif
