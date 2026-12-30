// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// VirtualAlloc, VirtualFree, VirtualProtect and VirtualQuery from many threads at once: that no two threads get the same memory, that what is
// in it stays, that new memory is all zero, that memory that is free or may not be written faults, that what ran at an address before
// doesn't run there again, and that VirtualQuery tells of each region what its thread did to it. `memory.exe TURNS [times]`.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LONG checks, failures;
#define CHECK(c) do { InterlockedIncrement(&checks); if (!(c)) { InterlockedIncrement(&failures); printf("  failed: %s, line %d, error %lu\n", #c, __LINE__, GetLastError()); } } while (0)

enum { THREADS = 12, SLOTS = 24, PAGE = 4096 };
static int turns;
static unsigned next(unsigned *s) { *s = *s * 1664525 + 1013904223; return *s >> 8; }

// Reads or writes a byte, and gives -1 if that faults. They have nothing on the stack, so the handler can go back for them.
__attribute__((noinline)) static INT_PTR load(volatile BYTE *p) { return *p; }
__attribute__((noinline)) static INT_PTR store(volatile BYTE *p) { *p = 0x5A; return 0; }
// So that no compiler thinks it knows what they give.
static INT_PTR (*volatile loads)(volatile BYTE *) = load, (*volatile stores)(volatile BYTE *) = store;
static __thread BYTE *volatile probed;
static LONG CALLBACK fault(EXCEPTION_POINTERS *e) {
    CONTEXT *c = e->ContextRecord;
    if (e->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION || !probed || e->ExceptionRecord->ExceptionInformation[1] != (ULONG_PTR)probed) return EXCEPTION_CONTINUE_SEARCH;
#if defined __i386__
    c->Eip = *(DWORD *)c->Esp; c->Esp += 4; c->Eax = -1;
#elif defined __aarch64__ && !defined __arm64ec__
    c->Pc = c->Lr; c->X0 = -1;
#elif defined __arm64ec__
    c->Rip = ((ARM64EC_NT_CONTEXT *)c)->Lr; ((ARM64EC_NT_CONTEXT *)c)->X0 = -1;
#else
    c->Rip = *(DWORD64 *)c->Rsp; c->Rsp += 8; c->Rax = -1;
#endif
    return EXCEPTION_CONTINUE_EXECUTION;
}
static INT_PTR reads(BYTE *p) { probed = p; INT_PTR r = loads(p); probed = 0; return r; }
static INT_PTR writes(BYTE *p) { probed = p; INT_PTR r = stores(p); probed = 0; return r; }

static int zero(BYTE *p, SIZE_T size) { for (SIZE_T i = 0; i < size; i += 8) if (*(ULONGLONG *)(p + i)) return 0; return 1; }
static void paint(BYTE *p, SIZE_T size, ULONGLONG seed) { for (SIZE_T i = 0; i < size; i += 8) *(ULONGLONG *)(p + i) = seed + i; }
static int painted(BYTE *p, SIZE_T size, ULONGLONG seed) { for (SIZE_T i = 0; i < size; i += 8) if (*(ULONGLONG *)(p + i) != seed + i) return 0; return 1; }
static int told(void *p, DWORD state, DWORD protect, void *base, SIZE_T size) {
    MEMORY_BASIC_INFORMATION m = {0};
    if (VirtualQuery(p, &m, sizeof m) != sizeof m) return 0;
    return m.State == state && m.Protect == protect && m.AllocationBase == base && (!size || m.RegionSize == size);
}

// Each state that a region goes through, on one thread.
static void states(void) {
    static const SIZE_T sizes[] = { 1, PAGE, 0x5000, 0x10000, 0x14000, 0x100000, 0x101000, 0x900000 };
    DWORD old;
    for (int round = 0; round < 6; round++) for (int i = 0; i < 8; i++) {
        SIZE_T size = (sizes[i] + PAGE - 1) & ~(SIZE_T)(PAGE - 1);
        BYTE *p = VirtualAlloc(0, sizes[i], MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        CHECK(p && (UINT_PTR)p % 0x10000 == 0);
        CHECK(zero(p, size));
        CHECK(told(p, MEM_COMMIT, PAGE_READWRITE, p, size));
        // All of it, or only a byte: the next to get it has zeros either way.
        if (round & 1) paint(p, size, i); else p[size - 1] = 1;
        CHECK(VirtualProtect(p, 1, PAGE_READONLY, &old) && old == PAGE_READWRITE);
        CHECK(reads(p) >= 0 && writes(p) == -1);
        CHECK(told(p, MEM_COMMIT, PAGE_READONLY, p, PAGE));
        CHECK(VirtualProtect(p, 1, PAGE_NOACCESS, &old) && old == PAGE_READONLY && reads(p) == -1);
        if (round & 2) CHECK(VirtualProtect(p, 1, PAGE_READWRITE, &old) && old == PAGE_NOACCESS && writes(p) == 0);
        CHECK(!VirtualFree(p, size, MEM_RELEASE) && GetLastError() == ERROR_INVALID_PARAMETER);
        CHECK(VirtualFree(p, 0, MEM_RELEASE));
        CHECK(reads(p) == -1 && writes(p) == -1 && reads(p + size - 1) == -1);
        MEMORY_BASIC_INFORMATION m = {0};
        CHECK(VirtualQuery(p, &m, sizeof m) == sizeof m && m.State == MEM_FREE && m.Protect == PAGE_NOACCESS && !m.AllocationBase && m.RegionSize >= size);
        SetLastError(0);
        CHECK(!VirtualFree(p, 0, MEM_RELEASE) && GetLastError() == ERROR_INVALID_ADDRESS);
        CHECK(!VirtualProtect(p, 1, PAGE_READWRITE, &old) && GetLastError() == ERROR_INVALID_ADDRESS);
        CHECK(!VirtualAlloc(p, 1, MEM_COMMIT, PAGE_READWRITE) && GetLastError() == ERROR_INVALID_ADDRESS);
        // The address is free for who asks for it, also for more or less than was there, and for a reservation.
        SIZE_T other = round & 1 ? size + 0x10000 : PAGE;
        BYTE *q = VirtualAlloc(p, other, MEM_RESERVE, PAGE_READWRITE);
        if (q) {
            CHECK(q == p && reads(q) == -1 && told(q, MEM_RESERVE, 0, q, other));
            CHECK(VirtualAlloc(q, other, MEM_COMMIT, PAGE_READWRITE) == q && zero(q, other));
            CHECK(VirtualFree(q, 0, MEM_RELEASE));
        } else CHECK(round & 1);
    }
    // Pages one by one.
    BYTE *p = VirtualAlloc(0, 0x40000, MEM_RESERVE, PAGE_READWRITE);
    CHECK(VirtualAlloc(p + 0x3000, 0x2000, MEM_COMMIT, PAGE_READWRITE) == p + 0x3000);
    paint(p + 0x3000, 0x2000, 7);
    CHECK(reads(p + 0x2FFF) == -1 && reads(p + 0x5000) == -1);
    CHECK(VirtualAlloc(p, 0x40000, MEM_COMMIT, PAGE_READWRITE) == p && painted(p + 0x3000, 0x2000, 7) && zero(p, 0x3000) && zero(p + 0x5000, 0x3B000));
    CHECK(VirtualAlloc(p, PAGE, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD) == p);
    probed = 0;
    CHECK(told(p, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD, p, PAGE));
    CHECK(VirtualFree(p + 0x4000, PAGE, MEM_DECOMMIT) && reads(p + 0x4000) == -1 && painted(p + 0x3000, PAGE, 7));
    CHECK(told(p + 0x4000, MEM_RESERVE, 0, p, PAGE));
    CHECK(VirtualAlloc(p + 0x4000, PAGE, MEM_COMMIT, PAGE_READWRITE) && zero(p + 0x4000, PAGE));
    CHECK(VirtualFree(p, 0, MEM_DECOMMIT) && told(p, MEM_RESERVE, 0, p, 0x40000) && VirtualFree(p, 0, MEM_RELEASE));
    // The view of a file has the place of memory that was just freed, and the other way round.
    HANDLE file = CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, 0x10000, 0);
    BYTE *v = MapViewOfFile(file, FILE_MAP_WRITE, 0, 0, 0);
    CHECK(v != 0); paint(v, 0x10000, 3);
    for (int i = 0; i < 50; i++) {
        p = VirtualAlloc(0, 0x10000, MEM_COMMIT, PAGE_READWRITE); CHECK(p && zero(p, 0x10000)); paint(p, 0x10000, i);
        CHECK(VirtualFree(p, 0, MEM_RELEASE));
        BYTE *w = MapViewOfFileEx(file, FILE_MAP_WRITE, 0, 0, 0, p); CHECK(w == p && painted(w, 0x10000, 3));
        CHECK(!VirtualFree(w, 0, MEM_RELEASE) && UnmapViewOfFile(w) && reads(w) == -1);
    }
    CHECK(painted(v, 0x10000, 3) && UnmapViewOfFile(v)); CloseHandle(file);
}

#if defined __i386__ || defined __x86_64__ && !defined __arm64ec__
// `mov eax, number; ret`.
static int run(BYTE *p, DWORD number) { p[0] = 0xB8; memcpy(p + 1, &number, 4); p[5] = 0xC3; return ((DWORD (*)(void))p)() == number; }
#else
static int run(BYTE *p, DWORD number) { (void)p; (void)number; return 1; }
#endif

typedef struct { BYTE *p; SIZE_T size; ULONGLONG seed; } Range;
static BYTE *freed[THREADS][SLOTS];
static HANDLE go, emptied, quiet, looked;
static LONG here, seen;
static void meet(LONG *count, HANDLE event) { if (InterlockedIncrement(count) == THREADS) SetEvent(event); else WaitForSingleObject(event, INFINITE); }

static DWORD WINAPI work(void *me) {
    unsigned s = (unsigned)(UINT_PTR)me * 7919 + 1;
    Range have[SLOTS] = {0};
    int none = 0, dirty = 0, lost = 0, open = 0, wrong = 0, stale = 0;
    DWORD old;
    WaitForSingleObject(go, INFINITE);
    for (int i = 0; i < turns; i++) {
        Range *r = &have[next(&s) % SLOTS];
        if (r->p) {
            if (!painted(r->p, r->size, r->seed)) lost++;
            if (!VirtualFree(r->p, 0, MEM_RELEASE)) wrong++;
            r->p = 0;
            continue;
        }
        SIZE_T size = (next(&s) % 4 ? 0x10000 : (SIZE_T)PAGE * (1 + next(&s) % (next(&s) % 8 ? 40 : 400)));
        r->size = size;
        r->seed = ((ULONGLONG)(UINT_PTR)me << 48) + ((ULONGLONG)i << 24);
        BYTE *p;
        switch (next(&s) % 8) {
        case 0: // Reserved, and committed in two parts that meet.
            p = VirtualAlloc(0, size, MEM_RESERVE | (next(&s) & 1 ? MEM_TOP_DOWN : 0), PAGE_READWRITE);
            if (!p) { none++; continue; }
            if (reads(p) != -1) open++;
            if (!told(p, MEM_RESERVE, 0, p, size)) wrong++;
            if (!VirtualAlloc(p, PAGE, MEM_COMMIT, PAGE_READWRITE) || !VirtualAlloc(p, size, MEM_COMMIT, PAGE_READWRITE)) none++;
            break;
        case 1: // At an address that this thread just had. Another may be faster.
            p = VirtualAlloc(0, size, MEM_COMMIT, PAGE_READWRITE);
            if (!p) { none++; continue; }
            paint(p, size, ~r->seed);
            if (!VirtualFree(p, 0, MEM_RELEASE)) wrong++;
            p = VirtualAlloc(p, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!p) continue;
            break;
        case 2: // Code, which another may have had other code in place of.
            p = VirtualAlloc(0, size, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (!p) { none++; continue; }
            if (!zero(p, size)) dirty++;
            if (!run(p, i * THREADS + (DWORD)(UINT_PTR)me)) stale++;
            memset(p, 0, 8);
            if (!VirtualProtect(p, size, PAGE_READWRITE, &old) || old != PAGE_EXECUTE_READWRITE) wrong++;
            break;
        default:
            p = VirtualAlloc(0, size, MEM_COMMIT, PAGE_READWRITE);
            if (!p) { none++; continue; }
        }
        if (!zero(p, size)) dirty++;
        paint(p, size, r->seed);
        if (!told(p, MEM_COMMIT, PAGE_READWRITE, p, size)) wrong++;
        r->p = p;
        if (next(&s) % 4 == 0) {
            BYTE *q = p + PAGE * (next(&s) % (size / PAGE));
            if (!VirtualProtect(q, PAGE, PAGE_READONLY, &old) || old != PAGE_READWRITE) wrong++;
            if (writes(q) != -1) open++;
            if (!told(q, MEM_COMMIT, PAGE_READONLY, p, PAGE)) wrong++;
            if (!VirtualProtect(q, PAGE, PAGE_READWRITE, &old) || old != PAGE_READONLY) wrong++;
        }
        if (next(&s) % 4 == 0) {
            BYTE *q = p + PAGE * (next(&s) % (size / PAGE));
            if (!VirtualFree(q, PAGE, MEM_DECOMMIT)) wrong++;
            if (reads(q) != -1) open++;
            if (!VirtualAlloc(q, PAGE, MEM_COMMIT, PAGE_READWRITE)) none++; else if (!zero(q, PAGE)) dirty++;
            paint(q, PAGE, r->seed + (q - p));
        }
    }
    for (int i = 0; i < SLOTS; i++) if (have[i].p) {
        if (!painted(have[i].p, have[i].size, have[i].seed)) lost++;
        if (!VirtualFree(have[i].p, 0, MEM_RELEASE)) wrong++;
        freed[(UINT_PTR)me][i] = have[i].p;
    }
    // Now nobody has any, and none of it can be reached.
    meet(&here, emptied);
    WaitForSingleObject(quiet, INFINITE);
    for (int i = 0; i < SLOTS; i++) if (freed[(UINT_PTR)me][i] && reads(freed[(UINT_PTR)me][i]) != -1) open++;
    meet(&seen, looked);
    CHECK(!none); CHECK(!dirty); CHECK(!lost); CHECK(!open); CHECK(!wrong); CHECK(!stale);
    return 0;
}

// Views, and threads that come and go with their stacks, while the others work.
static LONG stop;
static DWORD WINAPI nothing(void *p) { volatile BYTE a[0x3000]; for (int i = 0; i < 0x3000; i += 512) a[i] = 1; (void)p; return a[512]; }
static DWORD WINAPI views(void *p) {
    HANDLE file = CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, 0x30000, 0);
    int bad = 0;
    (void)p;
    for (unsigned i = 0; !stop; i++) {
        BYTE *a = MapViewOfFile(file, FILE_MAP_WRITE, 0, 0, 0), *b = MapViewOfFile(file, FILE_MAP_READ, 0, 0x10000, 0x10000);
        if (!a || !b) { bad++; break; }
        paint(a, 0x30000, i);
        if (!painted(b, 0x10000, i + 0x10000) || writes(b) != -1) bad++;
        if (!UnmapViewOfFile(b) || !UnmapViewOfFile(a)) bad++;
        HANDLE t = CreateThread(0, 0, nothing, 0, 0, 0);
        if (!t || WaitForSingleObject(t, 60000)) bad++;
        CloseHandle(t);
    }
    CHECK(!bad);
    CloseHandle(file);
    return 0;
}

static DWORD WINAPI pairs(void *n) {
    WaitForSingleObject(go, INFINITE);
    for (int i = 0; i < (int)(INT_PTR)n; i++) { BYTE *p = VirtualAlloc(0, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); *p = 1; VirtualFree(p, 0, MEM_RELEASE); }
    return 0;
}
static void times(int threads) {
    HANDLE t[THREADS];
    LARGE_INTEGER a, b, f;
    ResetEvent(go);
    for (int i = 0; i < threads; i++) t[i] = CreateThread(0, 0, pairs, (void *)(INT_PTR)(turns * 4), 0, 0);
    Sleep(20);
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); SetEvent(go);
    WaitForMultipleObjects(threads, t, TRUE, INFINITE); QueryPerformanceCounter(&b);
    for (int i = 0; i < threads; i++) CloseHandle(t[i]);
    printf("  %d threads: %.2f million pairs of VirtualAlloc and VirtualFree a second\n", threads, (double)turns * 4 * threads * f.QuadPart / (b.QuadPart - a.QuadPart) / 1e6);
}

int main(int count, char **args) {
    HANDLE t[THREADS + 1];
    turns = count > 1 ? atoi(args[1]) : 2000;
    setvbuf(stdout, 0, _IONBF, 0);
    AddVectoredExceptionHandler(1, fault);
    go = CreateEventA(0, TRUE, FALSE, 0); emptied = CreateEventA(0, TRUE, FALSE, 0); quiet = CreateEventA(0, TRUE, FALSE, 0); looked = CreateEventA(0, TRUE, FALSE, 0);
    states();
    for (int i = 0; i < THREADS; i++) t[i] = CreateThread(0, 0, work, (void *)(UINT_PTR)i, 0, 0);
    t[THREADS] = CreateThread(0, 0, views, 0, 0, 0);
    SetEvent(go);
    CHECK(WaitForSingleObject(emptied, 300000) == 0);
    stop = 1;
    CHECK(WaitForSingleObject(t[THREADS], 60000) == 0);
    SetEvent(quiet);
    CHECK(WaitForMultipleObjects(THREADS, t, TRUE, 300000) < THREADS);
    states();
    if (count > 2) { times(1); times(8); }
    printf("  memory: %ld checks, %ld failed\n", checks, failures);
    return failures != 0;
}
