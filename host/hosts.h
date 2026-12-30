// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The apps of mast-host in a framework's Helpers, or in the copy of them that host/home.c makes. runtime/src/launch.rt says which one a
// program gets. The build for Rosetta 2 has none for ARM64 programs.

#pragma once

static const char *const mast_hosts[] = {"mast-host.app", "mast-host-game.app", "mast-host-arm.app", "mast-host-arm-game.app",
    "mast-host-own.app", "mast-host-own-game.app"};
enum { MAST_HOSTS = sizeof mast_hosts / sizeof *mast_hosts };
