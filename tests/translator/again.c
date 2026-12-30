// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Loads and frees one DLL 40 times.
#include <windows.h>
#include <stdio.h>

int main(void) {
    for (int i = 0; i < 40; i++) {
        HMODULE m = LoadLibraryA("again.dll");
        if (!m || !FreeLibrary(m)) { printf("time %d: error %lu\n", i, GetLastError()); return 1; }
    }
    return 0;
}
