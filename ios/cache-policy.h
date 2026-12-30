// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stddef.h>
// Experimental opt-in. Failure always means no persistent translations.
int mast_ios_translation_path(char *to, size_t room, unsigned address_bits);
