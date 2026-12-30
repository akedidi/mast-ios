// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The small functions of Windows that ARM64EC code calls without a crossing into x86-64 code, see host/ec-quick.h: that they do what those for
// x86-64 code do with the same memory at the same time, that hooks and refused accesses are the program's as ever, and that a thread
// that is stopped is never in Mast's own code. With -DDLL it is the DLL whose threads are at the same locks, x86-64 code or ARM64EC code.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    SRWLOCK srw, readers; CRITICAL_SECTION section; HANDLE event, mutex, semaphore, turn[2]; INIT_ONCE once; CONDITION_VARIABLE filled;
    // What each lock guards: two numbers that are the same whenever nobody has it.
    volatile LONG64 under_srw[2], under_section[2], under_event[2], under_mutex[2], under_semaphore[2], under_readers[2];
    volatile LONG64 items, taken, wrong, made; volatile LONG tries; int rounds;
} Shared;

static BOOL CALLBACK make(PINIT_ONCE o, void *p, void **c) { (void)o; ((Shared *)p)->made++; *c = (void *)0x40; return TRUE; }
static void both(Shared *s, volatile LONG64 *two) { LONG64 v = two[0]; if (two[1] != v) InterlockedIncrement64(&s->wrong); two[0] = v + 1; two[1] = v + 1; }
#ifdef DLL
__declspec(dllexport)
#else
static
#endif
DWORD WINAPI work(void *a) {
    Shared *s = a;
    DWORD slot = TlsAlloc();
    for (int i = 0; i < s->rounds; i++) {
        AcquireSRWLockExclusive(&s->srw); both(s, s->under_srw); ReleaseSRWLockExclusive(&s->srw);
        if (TryAcquireSRWLockExclusive(&s->srw)) { both(s, s->under_srw); InterlockedIncrement(&s->tries); ReleaseSRWLockExclusive(&s->srw); }
        EnterCriticalSection(&s->section); EnterCriticalSection(&s->section); both(s, s->under_section); LeaveCriticalSection(&s->section);
        if (s->section.RecursionCount != 1) InterlockedIncrement64(&s->wrong);
        LeaveCriticalSection(&s->section);
        if (TryEnterCriticalSection(&s->section)) { both(s, s->under_section); InterlockedIncrement(&s->tries); LeaveCriticalSection(&s->section); }
        if (i % 8) { AcquireSRWLockShared(&s->readers); if (s->under_readers[0] != s->under_readers[1]) InterlockedIncrement64(&s->wrong); ReleaseSRWLockShared(&s->readers); }
        else { AcquireSRWLockExclusive(&s->readers); both(s, s->under_readers); ReleaseSRWLockExclusive(&s->readers); }
        if (i % 16 == 0) {
            WaitForSingleObject(s->event, INFINITE); both(s, s->under_event); SetEvent(s->event);
            WaitForSingleObject(s->mutex, INFINITE); WaitForSingleObject(s->mutex, INFINITE); both(s, s->under_mutex); ReleaseMutex(s->mutex); ReleaseMutex(s->mutex);
            WaitForSingleObject(s->semaphore, INFINITE); both(s, s->under_semaphore); ReleaseSemaphore(s->semaphore, 1, 0);
        }
        void *c = 0;
        if (!InitOnceExecuteOnce(&s->once, make, s, &c) || c != (void *)0x40) InterlockedIncrement64(&s->wrong);
        SetLastError((DWORD)i);
        TlsSetValue(slot, (void *)(ULONG_PTR)(i + 1));
        if (GetLastError() != (DWORD)i || TlsGetValue(slot) != (void *)(ULONG_PTR)(i + 1) || GetLastError()) InterlockedIncrement64(&s->wrong);
        // One puts something down and wakes another, or takes something and waits for it.
        AcquireSRWLockExclusive(&s->srw);
        if (GetCurrentThreadId() & 4) { s->items++; ReleaseSRWLockExclusive(&s->srw); WakeConditionVariable(&s->filled); }
        else { if (!s->items) SleepConditionVariableSRW(&s->filled, &s->srw, 1, 0); if (s->items) { s->items--; s->taken++; } ReleaseSRWLockExclusive(&s->srw); }
    }
    TlsFree(slot);
    return 7;
}
// The time of day, which nobody gets before one that somebody had: by the function of this kind of code, by the other one's, and by the runtime, which
// has it again each millisecond.
typedef struct { volatile LONG64 newest, back, furthest; volatile LONG stop; } Clock;
#ifdef DLL
__declspec(dllexport)
#else
static
#endif
DWORD WINAPI clocks(void *a) {
    Clock *c = a; LONG64 last = 0;
    for (int i = 0; !c->stop; i++) {
        LONG64 known = InterlockedCompareExchange64(&c->newest, 0, 0), now;
        if (i & 1) GetSystemTimePreciseAsFileTime((FILETIME *)&now); else GetSystemTimeAsFileTime((FILETIME *)&now);
        LONG64 least = known > last ? known : last;
        if (now < least) { InterlockedIncrement64(&c->back); if (least - now > c->furthest) c->furthest = least - now; }
        last = now;
        while (known < now) { LONG64 was = InterlockedCompareExchange64(&c->newest, now, known); if (was == known) break; known = was; }
    }
    return 7;
}
#ifndef DLL

static int failed;
#define CHECK(what, ok) do { if (!(ok)) { printf("wrong: %s\n", what); failed++; } } while (0)

// The same words from threads of both kinds.
static void together(LPTHREAD_START_ROUTINE theirs) {
    static Shared s;
    s.rounds = 4000;
    InitializeCriticalSection(&s.section);
    s.event = CreateEventW(0, FALSE, TRUE, 0); s.mutex = CreateMutexW(0, FALSE, 0); s.semaphore = CreateSemaphoreW(0, 1, 1, 0);
    HANDLE t[8];
    for (int i = 0; i < 8; i++) t[i] = CreateThread(0, 0, i & 1 ? theirs : work, &s, 0, 0);
    CHECK("the threads end", WaitForMultipleObjects(8, t, TRUE, 60000) == WAIT_OBJECT_0);
    for (int i = 0; i < 8; i++) { DWORD code = 0; GetExitCodeThread(t[i], &code); CHECK("a thread's end", code == 7); CloseHandle(t[i]); }
    LONG64 n = 8 * s.rounds;
    if (s.wrong) printf("%lld times\n", s.wrong);
    CHECK("two threads had a lock at once", !s.wrong);
    CHECK("each had the locks as often as it asked", s.under_srw[0] + s.under_section[0] == 2 * n + s.tries && s.under_srw[0] >= n && s.under_section[0] >= n);
    CHECK("the event, the mutex and the semaphore", s.under_event[0] == n / 16 && s.under_mutex[0] == n / 16 && s.under_semaphore[0] == n / 16);
    CHECK("the readers' lock", s.under_readers[0] == n / 8);
    CHECK("made once", s.made == 1);
    CHECK("the locks are free", !s.srw.Ptr && !s.readers.Ptr && s.section.LockCount == -1 && !s.section.OwningThread && !s.section.RecursionCount);
}

static void one_time(LPTHREAD_START_ROUTINE theirs) {
    static Clock c; HANDLE t[6];
    for (int i = 0; i < 6; i++) t[i] = CreateThread(0, 0, i & 1 ? theirs : clocks, &c, 0, 0);
    Sleep(1500); c.stop = 1;
    CHECK("the clocks end", WaitForMultipleObjects(6, t, TRUE, 60000) == WAIT_OBJECT_0);
    for (int i = 0; i < 6; i++) CloseHandle(t[i]);
    if (c.back) printf("%lld times, by up to %lld\n", c.back, c.furthest);
    CHECK("the time of day went back", !c.back);
}

// What each gives, in the order of host/ec-quick.s.
static void alone(void) {
    NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
    CHECK("the numbers of thread and process", GetCurrentThreadId() == *(DWORD *)((char *)tib + 0x48) && GetCurrentProcessId() == *(DWORD *)((char *)tib + 0x40));
    CHECK("the handles that mean oneself", GetCurrentProcess() == (HANDLE)-1 && GetCurrentThread() == (HANDLE)-2 && GetProcessHeap());
    DWORD slots[200]; int bad = 0;
    for (int i = 0; i < 200; i++) slots[i] = TlsAlloc();
    for (int i = 0; i < 200; i++) if (TlsGetValue(slots[i])) bad++;
    for (int i = 0; i < 200; i++) if (!TlsSetValue(slots[i], (void *)(ULONG_PTR)(i + 0x100000000))) bad++;
    for (int i = 0; i < 200; i++) { SetLastError(5); if (TlsGetValue(slots[i]) != (void *)(ULONG_PTR)(i + 0x100000000) || GetLastError()) bad++; }
    for (int i = 0; i < 200; i++) TlsFree(slots[i]);
    CHECK("200 slots", !bad);
    CHECK("a slot that can't be", !TlsGetValue(5000) && GetLastError() == ERROR_INVALID_PARAMETER && !TlsSetValue(5000, 0));

    LARGE_INTEGER f, a, b; ULONGLONG x, y; bad = 0;
    CHECK("the clock's rate", QueryPerformanceFrequency(&f) && f.QuadPart == 10000000);
    QueryPerformanceCounter(&a); x = GetTickCount64();
    for (int i = 0; i < 100000; i++) { QueryPerformanceCounter(&b); if (b.QuadPart < a.QuadPart) bad++; a = b; }
    CHECK("the clock never goes back", !bad);
    QueryPerformanceCounter(&a); Sleep(100); QueryPerformanceCounter(&b); y = GetTickCount64();
    CHECK("a tenth of a second", b.QuadPart - a.QuadPart >= 900000 && b.QuadPart - a.QuadPart < 50000000 && y - x >= 90 && y - x < 5000 && (DWORD)y - GetTickCount() + 1000 < 2000);

    CRITICAL_SECTION c; InitializeCriticalSection(&c);
    CHECK("a free section", TryEnterCriticalSection(&c) && c.OwningThread == (HANDLE)(ULONG_PTR)GetCurrentThreadId() && c.RecursionCount == 1 && c.LockCount == -2);
    EnterCriticalSection(&c); CHECK("twice", c.RecursionCount == 2); LeaveCriticalSection(&c); LeaveCriticalSection(&c);
    CHECK("left", !c.OwningThread && !c.RecursionCount && c.LockCount == -1);
    SRWLOCK l = SRWLOCK_INIT;
    AcquireSRWLockShared(&l); AcquireSRWLockShared(&l);
    CHECK("readers", !TryAcquireSRWLockExclusive(&l) && TryAcquireSRWLockShared(&l));
    ReleaseSRWLockShared(&l); ReleaseSRWLockShared(&l); ReleaseSRWLockShared(&l);
    CHECK("a writer", !l.Ptr && TryAcquireSRWLockExclusive(&l) && !TryAcquireSRWLockExclusive(&l) && !TryAcquireSRWLockShared(&l));
    ReleaseSRWLockExclusive(&l); CHECK("a free lock", !l.Ptr);
    CONDITION_VARIABLE v = CONDITION_VARIABLE_INIT; WakeConditionVariable(&v); WakeAllConditionVariable(&v);

    HANDLE e = CreateEventW(0, FALSE, FALSE, 0), s = CreateEventW(0, TRUE, FALSE, 0), m = CreateMutexW(0, FALSE, 0), n = CreateSemaphoreW(0, 0, 3, 0);
    CHECK("an event that resets", WaitForSingleObject(e, 0) == WAIT_TIMEOUT && SetEvent(e) && !WaitForSingleObject(e, 0) && WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
    CHECK("one that stays set", SetEvent(s) && !WaitForSingleObject(s, 0) && !WaitForSingleObject(s, INFINITE) && ResetEvent(s) && WaitForSingleObject(s, 0) == WAIT_TIMEOUT);
    CHECK("a mutex", !WaitForSingleObject(m, 0) && !WaitForSingleObject(m, INFINITE) && ReleaseMutex(m) && ReleaseMutex(m) && !ReleaseMutex(m) && GetLastError() == ERROR_NOT_OWNER);
    CHECK("a semaphore", ReleaseSemaphore(n, 2, 0) && !ReleaseSemaphore(n, 2, 0) && GetLastError() == ERROR_TOO_MANY_POSTS && !WaitForSingleObject(n, 0) && !WaitForSingleObject(n, 0) && WaitForSingleObject(n, 0) == WAIT_TIMEOUT);
    CHECK("one of another kind", !SetEvent(m) && GetLastError() == ERROR_INVALID_HANDLE && !ReleaseMutex(e) && !ReleaseSemaphore(e, 1, 0));
    CloseHandle(e); CloseHandle(s); CloseHandle(m); CloseHandle(n);
    CHECK("a handle that is gone", !SetEvent(e) && GetLastError() == ERROR_INVALID_HANDLE && WaitForSingleObject(e, 0) == WAIT_FAILED && !SetEvent((HANDLE)6) && !SetEvent(0));
}

// Hooks: x86-64 code over an export's beginning, in the middle of its use, by either way to write there.
static volatile LONG hooked;
static void WINAPI instead(DWORD e) { (void)e; hooked++; }
static void *export(const char *module, const char *name) { return (void *)GetProcAddress(GetModuleHandleA(module), name); }
static int uses(int n) { int same = 0; for (int i = 0; i < n; i++) same += GetCurrentThreadId() == 4242; return same; }
static volatile LONG over; static volatile LONG saw;
static DWORD WINAPI looks(void *a) { (void)a; while (!over) if (GetCurrentThreadId() == 4242) saw = 1; return 0; }
static void hooks(void) {
    unsigned char *id = export("kernel32.dll", "GetCurrentThreadId"), *last = export("kernel32.dll", "SetLastError"), *lock = export("ntdll.dll", "RtlAcquireSRWLockExclusive"), kept[16], more[16];
    static const unsigned char mine[8] = { 0xB8, 0x92, 0x10, 0, 0, 0xC3, 0xCC, 0xCC };   // mov eax, 4242; ret
    DWORD old; SIZE_T done;
    HANDLE t = CreateThread(0, 0, looks, 0, 0, 0);
    CHECK("before a hook", uses(100) == 0);
    memcpy(kept, id, 16);
    CHECK("an export can be made writable", VirtualProtect(id, 16, PAGE_EXECUTE_READWRITE, &old) && old == PAGE_EXECUTE_READ);
    CHECK("which changes nothing yet", uses(100) == 0);
    // At once, as another thread runs it.
    LONG64 whole; memcpy(&whole, mine, 8);
    InterlockedExchange64((LONG64 *)id, whole);
    CHECK("a hook by VirtualProtect", uses(100) == 100);
    for (int i = 0; i < 200 && !saw; i++) Sleep(5);
    CHECK("and in a thread that was at it", saw);
    over = 1; WaitForSingleObject(t, INFINITE); CloseHandle(t);
    memcpy(id, kept, 16);
    VirtualProtect(id, 16, old, &old);
    FlushInstructionCache(GetCurrentProcess(), id, 16);
    CHECK("without it again", uses(100) == 0);
    CHECK("a hook by WriteProcessMemory", WriteProcessMemory(GetCurrentProcess(), id, mine, sizeof mine, &done) && done == sizeof mine && uses(100) == 100);
    CHECK("and back", WriteProcessMemory(GetCurrentProcess(), id, kept, 16, &done) && uses(100) == 0);
    // One that leads to a function of the program's: jmp [rip]; its address.
    unsigned char jump[14] = { 0xFF, 0x25 }; void *to = (void *)instead;
    memcpy(jump + 6, &to, 8);
    SetLastError(3);
    memcpy(kept, last, 16);
    VirtualProtect(last, 16, PAGE_EXECUTE_READWRITE, &old);
    memcpy(last, jump, 14);
    SetLastError(9); SetLastError(10);
    CHECK("a hook that is the program's own function", hooked == 2 && GetLastError() == 3);
    memcpy(last, kept, 16); VirtualProtect(last, 16, old, &old);
    SetLastError(9);
    CHECK("and gone", hooked == 2 && GetLastError() == 9);
    // A breakpoint on a function whose name kernel32.dll passes on.
    memcpy(more, lock, 1);
    WriteProcessMemory(GetCurrentProcess(), lock, "\xCC", 1, &done);
    SRWLOCK l = SRWLOCK_INIT; DWORD code = 0; void *where = 0; EXCEPTION_RECORD r;
    __try { AcquireSRWLockExclusive(&l); } __except (r = *GetExceptionInformation()->ExceptionRecord, code = r.ExceptionCode, where = r.ExceptionAddress, 1) { }
    WriteProcessMemory(GetCurrentProcess(), lock, more, 1, &done);
    CHECK("a breakpoint on a function", code == STATUS_BREAKPOINT && where == lock && !l.Ptr);
}

// Refused accesses.
static EXCEPTION_RECORD record; static CONTEXT at_it; static char *page;
static int note(EXCEPTION_POINTERS *p) { record = *p->ExceptionRecord; at_it = *p->ContextRecord; return EXCEPTION_EXECUTE_HANDLER; }
static LONG CALLBACK mends(EXCEPTION_POINTERS *p) {
    DWORD old;
    if (p->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION || (p->ExceptionRecord->ExceptionInformation[1] & ~4095ull) != (ULONG_PTR)page) return EXCEPTION_CONTINUE_SEARCH;
    record = *p->ExceptionRecord;
    return VirtualProtect(page, 4096, PAGE_READWRITE, &old) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
static int in(const char *module) {
    HMODULE m = 0;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (char *)record.ExceptionAddress, &m);
    return m && m == GetModuleHandleA(module) && at_it.Rip == (DWORD64)record.ExceptionAddress;
}
#define REFUSED(what, module, where, call) do { memset(&record, 0, sizeof record); int kept = 77, caught = 0; __try { call; } __except (note(GetExceptionInformation())) { caught = 1; } \
    CHECK(what, caught && kept == 77 && record.ExceptionCode == STATUS_ACCESS_VIOLATION && record.ExceptionInformation[1] == (ULONG_PTR)(where) && in(module)); } while (0)
static void faults(void) {
    DWORD old;
    page = VirtualAlloc(0, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    REFUSED("a lock at a bad address", "ntdll.dll", 16, AcquireSRWLockExclusive((SRWLOCK *)16));
    REFUSED("its release", "ntdll.dll", 16, ReleaseSRWLockExclusive((SRWLOCK *)16));
    REFUSED("a reader's", "ntdll.dll", 0x7FF000000010, AcquireSRWLockShared((SRWLOCK *)0x7FF000000010));
    REFUSED("a section at a bad address", "ntdll.dll", 0x40 + 16, EnterCriticalSection((CRITICAL_SECTION *)0x40));
    REFUSED("leaving it", "ntdll.dll", 0x40 + 12, LeaveCriticalSection((CRITICAL_SECTION *)0x40));
    REFUSED("a clock's place", "kernel32.dll", 24, QueryPerformanceCounter((LARGE_INTEGER *)24));
    REFUSED("a condition variable", "ntdll.dll", 32, WakeConditionVariable((CONDITION_VARIABLE *)32));
    VirtualProtect(page, 4096, PAGE_READONLY, &old);
    REFUSED("a lock that can't be written", "ntdll.dll", page + 8, AcquireSRWLockExclusive((SRWLOCK *)(page + 8)));
    CHECK("which wrote", record.ExceptionInformation[0] == 1);
    // A handler that sees to it, and the call goes on.
    void *h = AddVectoredExceptionHandler(1, mends);
    AcquireSRWLockExclusive((SRWLOCK *)(page + 8));
    CHECK("a call that goes on after a handler", record.ExceptionInformation[1] == (ULONG_PTR)page + 8 && *(ULONG64 *)(page + 8) == 1);
    VirtualProtect(page, 4096, PAGE_READONLY, &old);
    ReleaseSRWLockExclusive((SRWLOCK *)(page + 8));
    CHECK("and its release", !*(ULONG64 *)(page + 8));
    // A section over the edge of two pages, of which the second can't be written: the lock is taken by then, and the call goes on all the same.
    CRITICAL_SECTION *c = (CRITICAL_SECTION *)(page + 4096 - 16);
    InitializeCriticalSection(c);
    page += 4096;
    for (int i = 0; i < 4; i++) {
        VirtualProtect(page, 4096, PAGE_READONLY, &old); memset(&record, 0, sizeof record);
        if (i & 1) CHECK("trying a section in two pages", TryEnterCriticalSection(c)); else EnterCriticalSection(c);
        CHECK("a section in two pages", record.ExceptionInformation[1] == (ULONG_PTR)page && c->RecursionCount == 1 && c->LockCount == -2 && c->OwningThread == (HANDLE)(ULONG_PTR)GetCurrentThreadId());
        VirtualProtect(page, 4096, PAGE_READONLY, &old); memset(&record, 0, sizeof record);
        LeaveCriticalSection(c);
        CHECK("leaving it there", record.ExceptionInformation[1] == (ULONG_PTR)page && !c->RecursionCount && c->LockCount == -1 && !c->OwningThread);
    }
    RemoveVectoredExceptionHandler(h);
    // And with nobody who sees to it.
    VirtualProtect(page, 4096, PAGE_READONLY, &old);
    int caught = 0;
    __try { EnterCriticalSection(c); } __except (note(GetExceptionInformation())) { caught = 1; }
    CHECK("a section that can't be written", caught && record.ExceptionCode == STATUS_ACCESS_VIOLATION && record.ExceptionInformation[1] == (ULONG_PTR)page);
    page -= 4096;
    // One that isn't aligned, over the edge of 16 bytes.
    c = (CRITICAL_SECTION *)(page + 64 + 6);
    memset(c, 0, sizeof *c); c->LockCount = -1;
    EnterCriticalSection(c); EnterCriticalSection(c); LeaveCriticalSection(c); LeaveCriticalSection(c);
    CHECK("a section at an odd place", c->LockCount == -1 && !c->RecursionCount && !c->OwningThread);
    // A guard page, once.
    VirtualProtect(page, 4096, PAGE_READWRITE | PAGE_GUARD, &old);
    memset(&record, 0, sizeof record);
    __try { AcquireSRWLockExclusive((SRWLOCK *)(page + 8)); } __except (note(GetExceptionInformation())) { }
    CHECK("a guard page", record.ExceptionCode == STATUS_GUARD_PAGE_VIOLATION && record.ExceptionInformation[1] == (ULONG_PTR)page + 8);
    AcquireSRWLockExclusive((SRWLOCK *)(page + 8));
    CHECK("which is one no more", *(ULONG64 *)(page + 8) == 1);
    VirtualFree(page, 0, MEM_RELEASE);
}

// A thread that uses them all the time is stopped a few thousand times.
static volatile LONG64 rounds; static volatile int stop_it, went_wrong;
static DWORD WINAPI busy(void *a) {
    SRWLOCK l = SRWLOCK_INIT; CRITICAL_SECTION c; LARGE_INTEGER q, before = { 0 };
    HANDLE e = a; DWORD id = GetCurrentThreadId(), slot = TlsAlloc();
    InitializeCriticalSection(&c);
    for (DWORD i = 0; !stop_it; i++) {
        AcquireSRWLockExclusive(&l); if (GetCurrentThreadId() != id) went_wrong |= 1; ReleaseSRWLockExclusive(&l);
        SetLastError(i); if (GetLastError() != i) went_wrong |= 2;
        EnterCriticalSection(&c); QueryPerformanceCounter(&q); LeaveCriticalSection(&c);
        if (q.QuadPart < before.QuadPart) went_wrong |= 4;
        before = q;
        TlsSetValue(slot, (void *)(ULONG_PTR)i); if (TlsGetValue(slot) != (void *)(ULONG_PTR)i) went_wrong |= 8;
        SetEvent(e); if (WaitForSingleObject(e, 0)) went_wrong |= 16;
        AcquireSRWLockShared(&l); ReleaseSRWLockShared(&l);
        if (l.Ptr || c.LockCount != -1) went_wrong |= 32;
        rounds++;
    }
    return 9;
}
static void stopped(void) {
    HANDLE e = CreateEventW(0, FALSE, FALSE, 0), t = CreateThread(0, 0, busy, e, 0, 0);
    int outside = 0, set = 0, still = 0, found = 0, walks = 0;
    while (!rounds) Sleep(1);
    for (int i = 0; i < 3000; i++) {
        if (SuspendThread(t) == (DWORD)-1) { CHECK("SuspendThread", 0); break; }
        CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL | CONTEXT_FLOATING_POINT;
        if (!GetThreadContext(t, &c)) { CHECK("GetThreadContext", 0); }
        LONG64 before = rounds;
        HMODULE m = 0;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (char *)c.Rip, &m) || !m) outside++;
        if (i % 3 == 0 && SetThreadContext(t, &c)) set++;
        // Up its stack, as a profiler goes.
        CONTEXT w = c; walks++;
        for (int k = 0; k < 12 && w.Rip; k++) {
            ULONG64 base = 0, frame = 0; void *data = 0;
            if (w.Rip >= (ULONG_PTR)busy && w.Rip < (ULONG_PTR)busy + 2048) { found++; break; }
            PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(w.Rip, &base, 0);
            if (f) RtlVirtualUnwind(0, base, w.Rip, f, &w, &data, &frame, 0);
#ifdef __arm64ec__
            else if (((BOOLEAN(NTAPI *)(DWORD64))export("ntdll.dll", "RtlIsEcCode"))(w.Rip)) w.Rip = w.FltSave.FloatRegisters[0].Low;
#endif
            else { w.Rip = *(ULONG64 *)w.Rsp; w.Rsp += 8; }
        }
        if (rounds != before) still++;
        ResumeThread(t);
        if (i % 64 == 0) Sleep(1);
    }
    LONG64 now = rounds;
    for (int i = 0; i < 500 && rounds == now; i++) Sleep(1);
    CHECK("it goes on", rounds != now);
    stop_it = 1;
    CHECK("it ends", WaitForSingleObject(t, 10000) == WAIT_OBJECT_0);
    if (outside) printf("%d of 3000 outside of all modules\n", outside);
    CHECK("where it was stopped", !outside);
    CHECK("it stood still", !still);
    CHECK("SetThreadContext", set > 900);
    if (found * 100 < walks * 95) printf("%d of %d\n", found, walks);
    CHECK("the function it was in is on its stack", found * 100 >= walks * 95);
    if (went_wrong) printf("%#x\n", went_wrong);
    CHECK("nothing got lost", !went_wrong);
    CloseHandle(t); CloseHandle(e);
}

// Without a crossing: a call costs a small part of one of a function that has to cross.
static void small(void) {
    double best[2] = { 1e9, 1e9 }; LARGE_INTEGER a, b; volatile DWORD sink = 0;
    for (int k = 0; k < 40; k++) {
        QueryPerformanceCounter(&a); for (int i = 0; i < 20000; i++) sink += GetCurrentThreadId(); QueryPerformanceCounter(&b);
        if (b.QuadPart - a.QuadPart < best[0]) best[0] = (double)(b.QuadPart - a.QuadPart);
        QueryPerformanceCounter(&a); for (int i = 0; i < 20000; i++) sink += GetFileType(0); QueryPerformanceCounter(&b);
        if (b.QuadPart - a.QuadPart < best[1]) best[1] = (double)(b.QuadPart - a.QuadPart);
    }
    if (best[0] * 3 > best[1]) printf("%.1f ns and %.1f ns\n", best[0] / 200, best[1] / 200);
    CHECK("a call that needs no crossing", best[0] * 3 <= best[1]);
}

int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
    LPTHREAD_START_ROUTINE theirs = (LPTHREAD_START_ROUTINE)(void *)GetProcAddress(LoadLibraryA("small.dll"), "work");
    CHECK("the DLL", theirs != 0);
    alone(); puts("alone");
    hooks(); puts("hooks");
    alone();
    faults(); puts("faults");
    stopped(); puts("stopped");
    if (theirs) together(theirs);
    puts("together");
    LPTHREAD_START_ROUTINE clock = (LPTHREAD_START_ROUTINE)(void *)GetProcAddress(GetModuleHandleA("small.dll"), "clocks");
    CHECK("its clocks", clock != 0);
    if (clock) one_time(clock);
    puts("one time");
    if (argc < 2) small();
    printf("%d wrong\n", failed);
    return failed;
}
#endif
