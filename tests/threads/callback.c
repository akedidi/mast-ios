// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// An instrumentation callback that keeps where it came from in the TEB, by gs, as those of games' protections do: the place at 2D8h and the
// stack pointer at 2E0h. It reads them by the TEB's address, puts them into a CONTEXT and goes on by that. Other threads are in the middle
// of their calls as the callback is set.
#include <windows.h>
#include <intrin.h>
#include <stdio.h>

static volatile LONG seen, wrong, stop, ready;
__attribute__((used)) static void (*capture)(CONTEXT *);
static void (*back)(CONTEXT *, void *);
static LONG (NTAPI *yield)(void);
static __thread volatile LONG inside;
extern char on_service[];
__asm__(".text\non_service:\n mov %rsp, %gs:0x2E0\n mov %r10, %gs:0x2D8\n mov %r10, %rcx\n mov %rsp, %r9\n sub $0x540, %rsp\n and $-16, %rsp\n lea 0x20(%rsp), %rcx\n"
        " mov %rax, 0x518(%rsp)\n mov capture(%rip), %rdx\n call *%rdx\n lea 0x20(%rsp), %rcx\n mov 0x518(%rsp), %rdx\n call go_back\n int3\n");
__attribute__((used)) static void go_back(CONTEXT *c, DWORD64 result) {
    char *teb = (char *)__readgsqword(0x30);
    DWORD64 pc = *(DWORD64 *)(teb + 0x2D8), sp = *(DWORD64 *)(teb + 0x2E0);
    if (pc != __readgsqword(0x2D8) || sp != __readgsqword(0x2E0) || !pc || sp < (DWORD64)c) { InterlockedIncrement(&wrong); printf("  wrong: %llx %llx by the address, %llx %llx by gs\n", pc, sp, __readgsqword(0x2D8), __readgsqword(0x2E0)); fflush(stdout); TerminateProcess(GetCurrentProcess(), 1); }
    InterlockedIncrement(&seen);
    c->Rip = pc; c->Rsp = sp; c->Rax = result;
    back(c, 0);
}
static DWORD WINAPI busy(void *p) {
    DWORD at = TlsAlloc(), id = GetCurrentThreadId();
    InterlockedIncrement(&ready);
    for (DWORD64 n = 1; !stop; n++) {
        TlsSetValue(at, (void *)n);
        SetLastError((DWORD)n);
        HANDLE e = CreateEventA(0, 0, 1, 0);
        if (!e || WaitForSingleObject(e, 1000) || !CloseHandle(e)) InterlockedIncrement(&wrong);
        if (yield() < 0 || TlsGetValue(at) != (void *)n || GetCurrentThreadId() != id) InterlockedIncrement(&wrong);
        // A library that comes and goes changes each thread's array of blocks.
        if (p && !(n & 15)) { HMODULE m = LoadLibraryA("version.dll"); if (!m || !FreeLibrary(m)) InterlockedIncrement(&wrong); }
        inside = (LONG)n;
        if (inside != (LONG)n) InterlockedIncrement(&wrong);
    }
    return 0;
}
int main(void) {
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    capture = (void *)GetProcAddress(nt, "RtlCaptureContext"); back = (void *)GetProcAddress(nt, "RtlRestoreContext"); yield = (void *)GetProcAddress(nt, "NtYieldExecution");
    LONG (NTAPI *set)(HANDLE, int, void *, ULONG) = (void *)GetProcAddress(nt, "NtSetInformationProcess");
    HANDLE t[4];
    for (int i = 0; i < 4; i++) t[i] = CreateThread(0, 0, busy, i ? 0 : (void *)1, 0, 0);
    while (ready < 4) Sleep(1);
    Sleep(50);
    struct { ULONG version, reserved; void *callback; } on = {0, 0, on_service}, off = {0, 0, 0};
    if (set(GetCurrentProcess(), 40, &on, sizeof on)) wrong++;
    for (int i = 0; i < 100; i++) yield();
    Sleep(300);
    HANDLE late = CreateThread(0, 0, busy, 0, 0, 0);
    Sleep(100);
    if (set(GetCurrentProcess(), 40, &off, sizeof off)) wrong++;
    LONG had = seen;
    if (had < 100) { wrong++; printf("  wrong: %ld services\n", (long)had); }
    Sleep(50);
    stop = 1;
    if (WaitForMultipleObjects(4, t, TRUE, 20000) || WaitForSingleObject(late, 20000)) { wrong++; printf("  wrong: a thread hangs\n"); }
    printf("callback: %ld services, %ld wrong\n", (long)had, (long)wrong);
    return wrong != 0;
}
