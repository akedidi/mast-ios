// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>
#include "ios/desktop.h"
enum { MAST_NATIVE_UI = 1, MAST_NATIVE_PRINT, MAST_NATIVE_CANCEL, MAST_NATIVE_RESET, MAST_NATIVE_START };
enum { MAST_UI_NATIVE = 1004 };
typedef struct { uint64_t group, what, a, b, c, d, e, f; } MastNativeCall;
typedef uint64_t (*MastNativeHandler)(int owner, const MastNativeCall *call);
// Main app only; runtime copies route synchronously through shared->ui.
void mast_ios_set_native_handler(MastNativeHandler handler);
uint64_t mast_ios_native_dispatch(int owner, const MastNativeCall *call);
uint64_t mast_ios_native_call(uint64_t group, uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f);
void mast_ios_native_cancel(void);
void mast_ios_native_reset(void);
// Accepted only while the owner has an event channel. Caller owns payloads
// until accepted, and must free them if this returns zero.
int mast_ios_native_event(int owner, const MastEvent *event);
int mast_ios_take_native_event(const MastEvent *event);
