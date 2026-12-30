// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "include/mast-types.h"

mast_status mast_ios_host_begin(void);
void mast_ios_host_end(void);
int mast_ios_host_active(void);
const char *mast_ios_default_resources(void);
