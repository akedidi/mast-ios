// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Threads that are suspended while Mast sees to a fault of theirs: each goes on as it was, and a fault stays the program's own.
#include <windows.h>
#include <stdio.h>

// A program that draws has a bridge, whose handler sees the faults first, see `start` in host/bridge.c.
HRESULT WINAPI D3D12CreateDevice(void *, int, const void *, void **);
void *volatile a_bridge = (void *)D3D12CreateDevice;
enum { THREADS = 4 };
static volatile LONG stop, ready;
static volatile LONG64 faults[THREADS];

static LONG CALLBACK handle(EXCEPTION_POINTERS *e) {
    return e->ExceptionRecord->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
static DWORD WINAPI touch(void *which) {
    volatile char *page = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD old;
    InterlockedIncrement(&ready);
    while (!stop) {
        VirtualProtect((void *)page, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
        page[5] = 1;
        faults[(INT_PTR)which]++;
    }
    return 0;
}
int main(void) {
    HANDLE threads[THREADS];
    long stops = 0;
    AddVectoredExceptionHandler(1, handle);
    for (INT_PTR i = 0; i < THREADS; i++) threads[i] = CreateThread(NULL, 0, touch, (void *)i, 0, NULL);
    while (ready < THREADS) Sleep(1);
    for (ULONGLONG until = GetTickCount64() + 5000; GetTickCount64() < until;)
        for (int i = 0; i < THREADS; i++, stops++) {
            CONTEXT c = { .ContextFlags = CONTEXT_FULL };
            SuspendThread(threads[i]);
            GetThreadContext(threads[i], &c);
            ResumeThread(threads[i]);
        }
    stop = 1;
    int hang = WaitForMultipleObjects(THREADS, threads, TRUE, 10000) == WAIT_TIMEOUT, none = 0;
    for (int i = 0; i < THREADS; i++) none += !faults[i];
    printf("%ld times a thread was stopped%s%s\n", stops, hang ? ", and one doesn't end" : "", none ? ", and one had no fault" : "");
    return hang || none;
}
