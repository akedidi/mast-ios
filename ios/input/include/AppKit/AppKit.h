// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What bridges/input/pads.mm asks of AppKit, which iOS doesn't have: whether the app is in front. Only
// bridges/input/sdl.cpp wants to know that, and ios/input has another one.
#pragma once

static constexpr struct MastApp {
    bool active = true;
    explicit constexpr operator bool() const { return true; }
} NSApp;
