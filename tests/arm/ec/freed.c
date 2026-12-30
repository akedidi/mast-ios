// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// An x86-64 program that has long allocated and freed memory loads an ARM64EC DLL (-DDLL). Until then only a table keeps the program from
// memory that isn't its own, and from then on the Mac has to: the DLL's code, which nothing translates, must fault as well at what was
// freed, decommitted or only reserved before, also while other threads go on with all that.
#include <windows.h>
#include <stdio.h>
#ifdef DLL
__attribute__((noinline)) static INT_PTR load(volatile BYTE *p) { return *p; }
static INT_PTR (*volatile loads)(volatile BYTE *) = load;
static LONG CALLBACK fault(EXCEPTION_POINTERS *e) {
    ARM64EC_NT_CONTEXT *c = (void *)e->ContextRecord;
    if (e->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION || c->Pc < (ULONG_PTR)load || c->Pc > (ULONG_PTR)load + 16) return EXCEPTION_CONTINUE_SEARCH;
    c->Pc = c->Lr; c->X0 = -1;
    return EXCEPTION_CONTINUE_EXECUTION;
}
__declspec(dllexport) INT_PTR reads(BYTE *p) { return loads(p); }
BOOL WINAPI DllMain(HINSTANCE dll, DWORD why, void *more) { (void)dll; (void)more; if (why == DLL_PROCESS_ATTACH) AddVectoredExceptionHandler(1, fault); return TRUE; }
#else
static volatile LONG stop, wrong;
static DWORD WINAPI work(void *p) {
    for (int i = 0; !stop; i++) {
        SIZE_T size = 0x10000 * (1 + i % 3);
        BYTE *m = VirtualAlloc(0, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE), *r = VirtualAlloc(0, size, MEM_RESERVE, PAGE_READWRITE);
        if (!m || m[0] || m[size - 1] || !r || !VirtualAlloc(r + 0x4000, 0x4000, MEM_COMMIT, PAGE_READWRITE) || r[0x4000]) { InterlockedIncrement(&wrong); break; }
        m[0] = m[size - 1] = r[0x4000] = 1;
        if (!VirtualFree(r + 0x4000, 0x4000, MEM_DECOMMIT) || !VirtualFree(r, 0, MEM_RELEASE) || !VirtualFree(m, 0, MEM_RELEASE)) InterlockedIncrement(&wrong);
    }
    (void)p; return 0;
}
int main(void) {
    enum { MANY = 12 };
    BYTE *freed[MANY], *early[MANY];
    HANDLE t[4];
    int bad = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 0; i < 4; i++) t[i] = CreateThread(0, 0, work, 0, 0, 0);
    Sleep(100);
    BYTE *part = VirtualAlloc(0, 0x100000, MEM_RESERVE, PAGE_READWRITE);
    VirtualAlloc(part + 0x10000, 0x20000, MEM_COMMIT, PAGE_READWRITE);
    part[0x10000] = 7; part[0x20000] = 8;
    VirtualFree(part + 0x20000, 0x10000, MEM_DECOMMIT);
    for (int i = 0; i < MANY; i++) { early[i] = VirtualAlloc(0, 0x10000, MEM_COMMIT, PAGE_READWRITE); early[i][9] = 9; }
    for (int i = 0; i < MANY; i++) VirtualFree(early[i], 0, MEM_RELEASE);
    HMODULE dll = LoadLibraryA("freed.dll");
    INT_PTR (*reads)(BYTE *) = dll ? (void *)GetProcAddress(dll, "reads") : 0;
    if (!reads) { printf("no DLL, %lu\n", GetLastError()); return 1; }
    Sleep(100);
    stop = 1; WaitForMultipleObjects(4, t, TRUE, INFINITE);
    if (reads(part + 0x10000) != 7) { printf("what was committed isn't there\n"); bad++; }
    if (reads(part) != -1 || reads(part + 0x20000) != -1 || reads(part + 0x30000) != -1 || reads(part + 0xFF000) != -1) { printf("what isn't committed can be read\n"); bad++; }
    // The DLL itself may have come to one of these places.
    for (int i = 0; i < MANY; i++) {
        MEMORY_BASIC_INFORMATION m;
        if (VirtualQuery(early[i], &m, sizeof m) && m.State == MEM_FREE && reads(early[i] + 9) != -1) { printf("memory %d freed before can be read\n", i); bad++; }
    }
    for (int i = 0; i < MANY; i++) { freed[i] = VirtualAlloc(0, 0x10000, MEM_COMMIT, PAGE_READWRITE); freed[i][9] = 9; }
    for (int i = 0; i < MANY; i++) VirtualFree(freed[i], 0, MEM_RELEASE);
    for (int i = 0; i < MANY; i++) if (reads(freed[i] + 9) != -1) { printf("freed memory %d can be read\n", i); bad++; }
    if (!VirtualAlloc(part + 0x20000, 0x10000, MEM_COMMIT, PAGE_READWRITE) || reads(part + 0x20000) != 0) { printf("memory that comes back isn't zero\n"); bad++; }
    if (wrong) { printf("a thread's memory was wrong\n"); bad++; }
    printf("freed memory and ARM64EC code: %s\n", bad ? "WRONG" : "ok");
    return bad;
}
#endif
