// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>

// Internal groundwork for x86-32. No caller may run a Windows program using
// this reservation until both the runtime and interpreter relocate accesses.
// Reserves 4 GiB above 4 GiB, aligned to 4 GiB, without committing its pages.
// Returns its base, or zero on failure; repeated calls return the same base.
// Called by the serialized host preparation path, before guest threads exist.
uint64_t mast_ios_reserve_low(void);
extern uint64_t mast_ios_low;

// A narrow bridge has replaced these guest pages with aliases of native data.
// Track that ownership so partial resets replace the alias rather than write
// zeros into the bridge's original memory. Called after a successful remap.
void mast_ios_shown(uint64_t at, uint64_t size);
