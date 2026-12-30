// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>

#include "include/mbi.h"

// The layers that bridges draw 3D in, and the display, for the app: see ios/layers.c.

// How the app makes a layer and works with one, on any thread. Without these a window has no layer.
typedef struct MastLayerKind {
    void *(*make)(int width, int height);           // a CAMetalLayer, retained
    void (*configure)(void *layer, const mbi_layer_config *config);
    void (*keep)(void *layer);
    void (*let_go)(void *layer);
    uint64_t (*gpu)(void);                          // Metal's number for the GPU
    void (*display)(mbi_display *display);           // optional native HDR characteristics; thread safe
} MastLayerKind;
void mast_ios_layer_kind(const MastLayerKind *kind);

// Where a layer is on the screen of mast_ios_frame's picture.
typedef struct MastLayerPlace { double x, y, width, height; int visible, gone; } MastLayerPlace;
// Calls `each` for every layer, on the app's main thread. One that is gone is told of once, and let go after that.
void mast_ios_layers(void (*each)(void *layer, const MastLayerPlace *place));

// The display refreshed: when the next picture will show, in mach_absolute_time's units, and how often it does a second.
void mast_ios_refreshed(uint64_t time, int rate);

// For ios/desktop.c. Its lock is held inside of this file's.
int mast_ios_place(uint64_t slot, const int64_t *box, MastLayerPlace *out);
void mast_ios_screen_size(int *width, int *height, int *next_width, int *next_height);
uint64_t mast_bridge_mode(uint64_t which, uint64_t *out, uint64_t number);
// What the keyboard and the pointer do, for the bridges of all programs that asked; and whether one keeps these devices from its
// windows: 1 the mouse, 2 the keyboard.
void mast_ios_hear(mbi_input_kind kind, uint32_t code, uint32_t down, int32_t x, int32_t y);
int mast_ios_kept(uint32_t devices);

// The same and the two above for the program of one copy of Mast, which ios/broker.c calls in each.
void mast_ios_own_layers(void (*each)(void *layer, const MastLayerPlace *place));
void mast_ios_own_refreshed(uint64_t time, int rate);
void mast_ios_own_hear(mbi_input_kind kind, uint32_t code, uint32_t down, int32_t x, int32_t y);
int mast_ios_own_kept(uint32_t devices);
int mast_ios_clear_layers(void); // see there
