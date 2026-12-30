// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

typedef enum mast_status {
    MAST_OK = 0,
    MAST_INVALID_ARGUMENT = 1,
    MAST_NOT_FOUND = 2,
    MAST_ACCESS_DENIED = 3,
    MAST_NOT_A_PROGRAM = 4,      /* not a Windows program, or damaged */
    MAST_IS_A_LIBRARY = 5,
    MAST_UNSUPPORTED = 6,        /* a Windows program of a kind that this version doesn't run */
    MAST_BROKEN_INSTALLATION = 7,
    MAST_CONTAINER_IN_USE = 8,
    MAST_SYSTEM_ERROR = 9,
} mast_status;

typedef struct mast_container mast_container;
