// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The DLLs that are only inside inside.exe: inner.dll, and SECOND, which it needs. It has a variable of each thread, addresses that move
// with it. FREE makes free.dll, which imports FreeLibrary of kernel32.
#include <windows.h>
#ifdef SECOND
static int up;
__declspec(dllexport) int second_f(void) { return up; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) { if (reason == DLL_PROCESS_ATTACH) up = 500; return TRUE; }
#elif defined FREE
__declspec(dllexport) void *free_f(void) { return (void *)FreeLibrary; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) { return TRUE; }
#else
#include "tls.h"
__declspec(dllimport) int second_f(void);
__declspec(dllimport) int far_f(void);
static int up, seen;
static volatile int *seen_by = &seen;
static int one(void) { return 1; }
static int two(void) { return 2; }
static int (*volatile const all[])(void) = { one, two, second_f, far_f };
__declspec(dllexport) int inner_f(void) { return up * 10000 + all[0]() + all[1]() + all[2]() + all[3](); }
__declspec(dllexport) int inner_mine(void) { return *mine(); }
__declspec(dllexport) void inner_tells(int *place) { seen_by = place; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID p) {
    if (reason == DLL_PROCESS_ATTACH) { up = seen_by == &seen && second_f() == 500; DisableThreadLibraryCalls(h); }
    if (reason == DLL_PROCESS_DETACH && !p) *seen_by = 1;
    return TRUE;
}
#endif
