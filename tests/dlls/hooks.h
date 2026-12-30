// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Puts functions of the program's before those of ntdll that Windows' loader finds and maps DLLs with, as programs do that have their DLLs
// inside themselves. Here all of them only count and pass on what they are asked, until inside.c takes some of them for itself.
#include <windows.h>
#include <string.h>
typedef LONG STATUS;
typedef struct { USHORT size, room; WCHAR *text; } NAME;
typedef struct { ULONG size; HANDLE root; NAME *name; ULONG flags; void *descriptor, *quality; } ATTRIBUTES;
enum { ASKS, OPENS, MAKES, MAPS, CLOSES, UNMAPS, HOOKS };
static const char *const hook_names[HOOKS] = { "NtQueryAttributesFile", "NtOpenFile", "NtCreateSection", "NtMapViewOfSection", "NtClose", "NtUnmapViewOfSection" };
static volatile LONG counts[HOOKS];
static void *own[HOOKS];
typedef STATUS (WINAPI *ASK)(ATTRIBUTES *, FILE_BASIC_INFO *);
typedef STATUS (WINAPI *OPEN)(HANDLE *, ACCESS_MASK, ATTRIBUTES *, void *, ULONG, ULONG);
typedef STATUS (WINAPI *MAKE)(HANDLE *, ACCESS_MASK, ATTRIBUTES *, LARGE_INTEGER *, ULONG, ULONG, HANDLE);
typedef STATUS (WINAPI *MAP)(HANDLE, HANDLE, void **, ULONG_PTR, SIZE_T, LARGE_INTEGER *, SIZE_T *, ULONG, ULONG, ULONG);
typedef STATUS (WINAPI *CLOSE)(HANDLE);
typedef STATUS (WINAPI *UNMAP)(HANDLE, void *);

static STATUS WINAPI pass_ask(ATTRIBUTES *a, FILE_BASIC_INFO *i) { InterlockedIncrement(&counts[ASKS]); return ((ASK)own[ASKS])(a, i); }
static STATUS WINAPI pass_open(HANDLE *h, ACCESS_MASK access, ATTRIBUTES *a, void *io, ULONG share, ULONG options) { InterlockedIncrement(&counts[OPENS]); return ((OPEN)own[OPENS])(h, access, a, io, share, options); }
static STATUS WINAPI pass_make(HANDLE *h, ACCESS_MASK access, ATTRIBUTES *a, LARGE_INTEGER *size, ULONG protect, ULONG kind, HANDLE file) { InterlockedIncrement(&counts[MAKES]); return ((MAKE)own[MAKES])(h, access, a, size, protect, kind, file); }
static STATUS WINAPI pass_map(HANDLE h, HANDLE process, void **base, ULONG_PTR zeros, SIZE_T commit, LARGE_INTEGER *offset, SIZE_T *size, ULONG share, ULONG kind, ULONG protect) { InterlockedIncrement(&counts[MAPS]); return ((MAP)own[MAPS])(h, process, base, zeros, commit, offset, size, share, kind, protect); }
static STATUS WINAPI pass_close(HANDLE h) { InterlockedIncrement(&counts[CLOSES]); return ((CLOSE)own[CLOSES])(h); }
static STATUS WINAPI pass_unmap(HANDLE process, void *at) { InterlockedIncrement(&counts[UNMAPS]); return ((UNMAP)own[UNMAPS])(process, at); }
static void *hooks[HOOKS] = { (void *)pass_ask, (void *)pass_open, (void *)pass_make, (void *)pass_map, (void *)pass_close, (void *)pass_unmap };

// A jump to an address, as code: its size.
static int jump(BYTE *to, const void *target) {
#ifdef _WIN64
    static const BYTE through[] = { 0xFF, 0x25, 0, 0, 0, 0 };   // jmp [rip]
    memcpy(to, through, 6); memcpy(to + 6, &target, 8);
    return 14;
#else
    to[0] = 0x68; memcpy(to + 1, &target, 4); to[5] = 0xC3;     // push, ret
    return 6;
#endif
}
#define STUB 32     // no function of these is longer, and nothing in them is relative to where they are
static void put_hooks(void) {
    BYTE *page = (BYTE *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    for (int i = 0; i < HOOKS; i++) {
        own[i] = page + STUB * i;
        memcpy(own[i], (void *)GetProcAddress(nt, hook_names[i]), STUB);
    }
    for (int i = 0; i < HOOKS; i++) {
        BYTE code[16], *at = (BYTE *)GetProcAddress(nt, hook_names[i]);
        DWORD old;
        int n = jump(code, hooks[i]);
        VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old);
        memcpy(at, code, n);
        VirtualProtect(at, n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, n);
    }
}
