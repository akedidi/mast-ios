// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>

// Same private host protocol as host/changes.c. See runtime/src/changes.rt.
uint64_t mast_changes(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f);
// Called only after all of this runtime slot's guest threads have stopped.
void mast_ios_forget_changes(void);
