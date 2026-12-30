// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>

enum { MAST_FOLDER_ARGUMENTS = 64, MAST_FOLDER_SLOTS = MAST_FOLDER_ARGUMENTS + 3 };
// The result is the length of the folder prefix. Optional storage has the
// container ID, working directory and arguments as pointers into the same buffer.
uint64_t mast_folder_find(const char *program, uint64_t *to, uint64_t size);
