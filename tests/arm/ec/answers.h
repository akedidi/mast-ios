// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What each function of signatures/guest.s that has a quick version answers, by Microsoft's page of it or by the plain loop beside it.
// side.c includes this twice: once each function is called as programs call it, by its import, and once through a pointer.
// T(RESULT, NAME, ARGUMENTS) begins the test of NAME, F(NAME) is the function. `is` compares, `say` only remembers what each way has to say alike.

// Threads, processes and the last error.
T(void, RtlCaptureContext, (CONTEXT *)) {
    static CONTEXT c;
    memset(&c, 0, sizeof c);
    F(RtlCaptureContext)(&c);
    ULONG_PTR low, high; GetCurrentThreadStackLimits(&low, &high);
    is((c.ContextFlags & CONTEXT_FULL) == CONTEXT_FULL, 1);
    is(c.Rsp > low && c.Rsp < high && !(c.Rsp & 15), 1);
    void *base = 0;
    is(RtlPcToFileHeader((void *)c.Rip, &base) == own_base(), 1);
}
T(DWORD, GetCurrentThreadId, (void)) { is(F(GetCurrentThreadId)(), GetThreadId(GetCurrentThread())); is(F(GetCurrentThreadId)(), NtCurrentTeb() ? ((DWORD *)NtCurrentTeb())[0x48 / 4] : 0); kept(); }
T(DWORD, GetCurrentProcessId, (void)) { is(F(GetCurrentProcessId)(), GetProcessId(GetCurrentProcess())); kept(); }
T(HANDLE, GetCurrentProcess, (void)) { is(F(GetCurrentProcess)(), -1); kept(); }
T(HANDLE, GetCurrentThread, (void)) { is(F(GetCurrentThread)(), -2); kept(); }
T(HANDLE, GetProcessHeap, (void)) { HANDLE h = F(GetProcessHeap)(); void *p = HeapAlloc(h, 0, 10); is(h && p && HeapSize(h, 0, p) == 10 && HeapFree(h, 0, p), 1); is(HeapValidate(h, 0, 0), 1); kept(); }
T(void *, RtlGetCurrentPeb, (void)) { is(F(RtlGetCurrentPeb)(), *(void **)((char *)NtCurrentTeb() + 0x60)); kept(); }
T(DWORD, GetLastError, (void)) { for (DWORD i = 1; i; i <<= 1) { SetLastError(i); is(F(GetLastError)(), i); } }
T(DWORD, RtlGetLastWin32Error, (void)) { for (DWORD i = 1; i; i <<= 1) { SetLastError(i); is(F(RtlGetLastWin32Error)(), i); } }
T(void, SetLastError, (DWORD)) { for (DWORD i = 1; i; i <<= 1) { F(SetLastError)(i); is(GetLastError(), i); } F(SetLastError)(0xFFFFFFFF); is(GetLastError(), 0xFFFFFFFF); }
T(void, RtlSetLastWin32Error, (DWORD)) { for (DWORD i = 1; i; i <<= 1) { F(RtlSetLastWin32Error)(i); is(GetLastError(), i); } }

// Thread local storage: the slots of the TEB, those behind it, and numbers that are none.
T(void *, TlsGetValue, (DWORD)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) { TlsSetValue(slots[i], (void *)(i * 0x100000001ull + 3)); SetLastError(5); is(F(TlsGetValue)(slots[i]), i * 0x100000001ull + 3); is(GetLastError(), 0); }
    SetLastError(5); is(F(TlsGetValue)(5000), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(5); is(F(TlsGetValue)(0xFFFFFFFF), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
}
T(void *, TlsGetValue2, (DWORD)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) { TlsSetValue(slots[i], (void *)(i + 9)); SetLastError(5); is(F(TlsGetValue2)(slots[i]), i + 9); is(GetLastError(), 5); }
    is(F(TlsGetValue2)(5000), 0);
}
T(BOOL, TlsSetValue, (DWORD, void *)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) { is(F(TlsSetValue)(slots[i], (void *)~i), 1); is(TlsGetValue(slots[i]), ~i); }
    SetLastError(5); is(F(TlsSetValue)(5000, 0), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
}

// The clocks go one way and are one clock, whoever asks.
T(BOOL, QueryPerformanceCounter, (LARGE_INTEGER *)) {
    LARGE_INTEGER a, b, c;
    for (int i = 0; i < 200; i++) { QueryPerformanceCounter(&a); b.QuadPart = 0; is(F(QueryPerformanceCounter)(&b) != 0, 1); QueryPerformanceCounter(&c); is(a.QuadPart <= b.QuadPart && b.QuadPart <= c.QuadPart, 1); }
    kept();
}
T(void, QueryInterruptTimePrecise, (ULONGLONG *)) {
    ULONGLONG a = 0, b = 0;
    F(QueryInterruptTimePrecise)(&a); Sleep(2); F(QueryInterruptTimePrecise)(&b);
    is(a && b - a >= 10000 && b - a < 50000000, 1);
}
T(BOOL, QueryPerformanceFrequency, (LARGE_INTEGER *)) { LARGE_INTEGER a = { { 0 } }; is(F(QueryPerformanceFrequency)(&a) != 0, 1); say(a.QuadPart); is(a.QuadPart > 0, 1); kept(); }
T(DWORD, GetTickCount, (void)) { DWORD a = GetTickCount(), b = F(GetTickCount)(), c = GetTickCount(); is(b - a <= c - a, 1); kept(); }
T(ULONGLONG, GetTickCount64, (void)) { ULONGLONG a = GetTickCount64(), b = F(GetTickCount64)(), c = GetTickCount64(); is(a <= b && b <= c, 1); kept(); }

// The heap.
T(void *, RtlAllocateHeap, (HANDLE, DWORD, SIZE_T)) {
    static const DWORD flags[] = { 0, HEAP_ZERO_MEMORY, HEAP_NO_SERIALIZE, HEAP_GENERATE_EXCEPTIONS, HEAP_ZERO_MEMORY | HEAP_NO_SERIALIZE | HEAP_GENERATE_EXCEPTIONS };
    static const SIZE_T sizes[] = { 0, 1, 7, 8, 15, 16, 17, 31, 32, 33, 63, 64, 100, 128, 255, 256, 500, 1008, 1023, 1024, 1025, 1040, 4096, 70000 };
    for (int h = 0; h < HEAPS; h++) for (int f = 0; f < 5; f++) {
        unsigned char *p[24][3];
        for (int i = 0; i < 24; i++) for (int k = 0; k < 3; k++) {
            p[i][k] = F(RtlAllocateHeap)(heaps[h], flags[f], sizes[i]);
            is(p[i][k] && !((ULONG_PTR)p[i][k] & 15), 1);
            if (!p[i][k]) return;
            is(HeapSize(heaps[h], 0, p[i][k]), sizes[i]);
            if (flags[f] & HEAP_ZERO_MEMORY) is(all_are(p[i][k], 0, sizes[i]), 1);
            fill(p[i][k], (unsigned char)(i * 3 + k + 1), sizes[i]);
        }
        for (int i = 0; i < 24; i++) for (int k = 0; k < 3; k++) { is(all_are(p[i][k], (unsigned char)(i * 3 + k + 1), sizes[i]), 1); is(HeapFree(heaps[h], 0, p[i][k]) != 0, 1); }
        is(HeapValidate(heaps[h], 0, 0) != 0, 1);
    }
    kept();
    is(F(RtlAllocateHeap)(heaps[0], 0, (SIZE_T)1 << 50), 0);
    DWORD code = 0;
    __try { F(RtlAllocateHeap)(heaps[0], HEAP_GENERATE_EXCEPTIONS, (SIZE_T)1 << 50); } __except (EXCEPTION_EXECUTE_HANDLER) { code = GetExceptionCode(); }
    is(code, STATUS_NO_MEMORY);
    // One that may not grow.
    is(F(RtlAllocateHeap)(heaps[FIXED], 0, 0x300000), 0);
}
T(BOOLEAN, RtlFreeHeap, (HANDLE, DWORD, void *)) {
    for (int h = 0; h < HEAPS; h++) {
        void *p[80];
        for (int k = 0; k < 2; k++) {
            for (int i = 0; i < 80; i++) { p[i] = HeapAlloc(heaps[h], 0, i * 17); is(p[i] != 0, 1); if (p[i]) fill(p[i], 0xEE, i * 17); }
            for (int i = 0; i < 80; i++) is(F(RtlFreeHeap)(heaps[h], i & 1 ? HEAP_NO_SERIALIZE : 0, p[i * 7 % 80]) != 0, 1);
            is(HeapValidate(heaps[h], 0, 0) != 0, 1);
        }
        is(F(RtlFreeHeap)(heaps[h], 0, 0) != 0, 1);
    }
    kept();
}
T(void *, RtlReAllocateHeap, (HANDLE, DWORD, void *, SIZE_T)) {
    static const SIZE_T sizes[] = { 1, 16, 17, 40, 48, 47, 100, 1000, 1024, 1025, 1024, 900, 5000, 80, 0, 24, 33 };
    for (int h = 0; h < HEAPS; h++) for (int f = 0; f < 2; f++) {
        SIZE_T before = 13;
        unsigned char *p = HeapAlloc(heaps[h], 0, before), *n;
        numbers(p, before);
        for (int i = 0; i < 17; i++) {
            n = F(RtlReAllocateHeap)(heaps[h], f ? HEAP_ZERO_MEMORY : 0, p, sizes[i]);
            is(n && !((ULONG_PTR)n & 15), 1);
            if (!n) return;
            SIZE_T both = before < sizes[i] ? before : sizes[i];
            is(numbered(n, both), 1); is(HeapSize(heaps[h], 0, n), sizes[i]);
            if (f) is(all_are(n + both, 0, sizes[i] - both), 1);
            p = n; before = sizes[i]; numbers(p, before);
        }
        n = F(RtlReAllocateHeap)(heaps[h], HEAP_REALLOC_IN_PLACE_ONLY, p, 8);
        if (n) { is(n, p); is(HeapSize(heaps[h], 0, p), 8); is(numbered(p, 8), 1); }
        // Heap 2 was made to raise what the others give 0 for.
        DWORD code = 0; void *none = 0;
        __try { none = F(RtlReAllocateHeap)(heaps[h], 0, p, (SIZE_T)1 << 50); } __except (EXCEPTION_EXECUTE_HANDLER) { code = GetExceptionCode(); }
        is(none, 0); is(code, h == 2 ? STATUS_NO_MEMORY : 0);
        is(numbered(p, 8), 1);
        is(HeapFree(heaps[h], 0, p) != 0, 1); is(HeapValidate(heaps[h], 0, 0) != 0, 1);
    }
}
T(SIZE_T, RtlSizeHeap, (HANDLE, DWORD, const void *)) {
    for (int h = 0; h < HEAPS; h++) for (SIZE_T i = 0; i < 2100; i += 41) {
        void *p = HeapAlloc(heaps[h], 0, i);
        is(F(RtlSizeHeap)(heaps[h], 0, p), i); is(F(RtlSizeHeap)(heaps[h], HEAP_NO_SERIALIZE, p), i);
        HeapFree(heaps[h], 0, p);
    }
    kept();
}
T(void *, malloc, (size_t)) {
    unsigned char *p[100];
    for (int i = 0; i < 100; i++) { p[i] = F(malloc)(i * 13); is(p[i] && !((ULONG_PTR)p[i] & 15), 1); is(_msize(p[i]), i * 13); fill(p[i], (unsigned char)i, i * 13); }
    for (int i = 0; i < 100; i++) { is(all_are(p[i], (unsigned char)i, i * 13), 1); free(p[i]); }
    set_errno(0); is(F(malloc)((size_t)1 << 50), 0); is_errno(ENOMEM);
}
T(void, free, (void *)) {
    void *p[100];
    for (int k = 0; k < 3; k++) { for (int i = 0; i < 100; i++) { p[i] = malloc(i * 13); is(p[i] != 0, 1); fill(p[i], 0xDD, i * 13); } for (int i = 0; i < 100; i++) F(free)(p[i * 7 % 100]); }
    set_errno(33); F(free)(0); is_errno(33); is(HeapValidate(GetProcessHeap(), 0, 0) != 0, 1);
    kept();
}
T(void *, realloc, (void *, size_t)) {
    static const size_t sizes[] = { 5, 16, 17, 1024, 1025, 30, 31, 32, 33, 700, 90000, 1 };
    unsigned char *p = F(realloc)(0, 11); is(p != 0, 1); if (!p) return;
    size_t before = 11; numbers(p, before);
    for (int i = 0; i < 12; i++) {
        p = F(realloc)(p, sizes[i]); is(p != 0, 1); if (!p) return;
        is(numbered(p, before < sizes[i] ? before : sizes[i]), 1); is(_msize(p), sizes[i]);
        before = sizes[i]; numbers(p, before);
    }
    is(F(realloc)(p, (size_t)1 << 50), 0); is(numbered(p, 1), 1);
    is(F(realloc)(p, 0), 0);
}

// Objects that threads wait for.
T(BOOL, SetEvent, (HANDLE)) {
    for (int i = 0; i < 3; i++) { is(F(SetEvent)(manual) != 0, 1); is(WaitForSingleObject(manual, 0), 0); is(WaitForSingleObject(manual, 0), 0); ResetEvent(manual); is(WaitForSingleObject(manual, 0), WAIT_TIMEOUT); }
    is(F(SetEvent)(automatic) != 0, 1); is(F(SetEvent)(automatic) != 0, 1); is(WaitForSingleObject(automatic, 0), 0); is(WaitForSingleObject(automatic, 0), WAIT_TIMEOUT);
    is(F(SetEvent)((HANDLE)(ULONG_PTR)0x7777FC), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
    is(F(SetEvent)(0), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
    is(F(SetEvent)(semaphore), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
}
T(BOOL, ResetEvent, (HANDLE)) {
    SetEvent(manual); is(F(ResetEvent)(manual) != 0, 1); is(WaitForSingleObject(manual, 0), WAIT_TIMEOUT); is(F(ResetEvent)(manual) != 0, 1);
    SetEvent(automatic); is(F(ResetEvent)(automatic) != 0, 1); is(WaitForSingleObject(automatic, 0), WAIT_TIMEOUT);
    is(F(ResetEvent)(mutex), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
}
T(BOOL, ReleaseSemaphore, (HANDLE, LONG, LONG *)) {
    LONG before = -1;
    is(F(ReleaseSemaphore)(semaphore, 2, &before) != 0, 1); is(before, 0); is(F(ReleaseSemaphore)(semaphore, 1, 0) != 0, 1);
    is(F(ReleaseSemaphore)(semaphore, 3, 0), 0); is(GetLastError(), ERROR_TOO_MANY_POSTS);
    is(F(ReleaseSemaphore)(semaphore, 0, 0), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
    for (int i = 0; i < 3; i++) is(WaitForSingleObject(semaphore, 0), 0);
    is(WaitForSingleObject(semaphore, 0), WAIT_TIMEOUT);
    is(F(ReleaseSemaphore)(manual, 1, 0), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
}
T(DWORD, WaitForSingleObject, (HANDLE, DWORD)) {
    is(F(WaitForSingleObject)(manual, 0), WAIT_TIMEOUT); SetEvent(manual); is(F(WaitForSingleObject)(manual, INFINITE), 0); is(F(WaitForSingleObject)(manual, 1), 0); ResetEvent(manual);
    is(F(WaitForSingleObject)(automatic, 1), WAIT_TIMEOUT); SetEvent(automatic); is(F(WaitForSingleObject)(automatic, INFINITE), 0); is(F(WaitForSingleObject)(automatic, 0), WAIT_TIMEOUT);
    ReleaseSemaphore(semaphore, 2, 0); is(F(WaitForSingleObject)(semaphore, 0), 0); is(F(WaitForSingleObject)(semaphore, 5), 0); is(F(WaitForSingleObject)(semaphore, 0), WAIT_TIMEOUT);
    for (int i = 0; i < 3; i++) is(F(WaitForSingleObject)(mutex, i ? INFINITE : 0), 0);
    for (int i = 0; i < 3; i++) is(ReleaseMutex(mutex) != 0, 1);
    kept();
    is(F(WaitForSingleObject)((HANDLE)(ULONG_PTR)0x7777FC, 0), WAIT_FAILED); is(GetLastError(), ERROR_INVALID_HANDLE);
}
T(BOOL, ReleaseMutex, (HANDLE)) {
    for (int i = 0; i < 3; i++) is(WaitForSingleObject(mutex, 0), 0);
    for (int i = 0; i < 3; i++) is(F(ReleaseMutex)(mutex) != 0, 1);
    is(F(ReleaseMutex)(mutex), 0); is(GetLastError(), ERROR_NOT_OWNER);
    is(F(ReleaseMutex)(manual), 0); is(GetLastError(), ERROR_INVALID_HANDLE);
}

// Locks: what others see of them, from another thread too.
T(NTSTATUS, RtlEnterCriticalSection, (CRITICAL_SECTION *)) {
    for (int k = 0; k < 2; k++) {
        CRITICAL_SECTION *s = places[k];
        F(RtlEnterCriticalSection)(s); is(taken(s), 1); F(RtlEnterCriticalSection)(s); is(s->RecursionCount, 2); is((ULONG_PTR)s->OwningThread, GetCurrentThreadId());
        LeaveCriticalSection(s); is(taken(s), 1); LeaveCriticalSection(s); is(taken(s), 0);
    }
    kept();
}
T(BOOLEAN, RtlTryEnterCriticalSection, (CRITICAL_SECTION *)) {
    for (int k = 0; k < 2; k++) {
        CRITICAL_SECTION *s = places[k];
        is(F(RtlTryEnterCriticalSection)(s) != 0, 1); is(F(RtlTryEnterCriticalSection)(s) != 0, 1); is(taken(s), 1); LeaveCriticalSection(s); is(taken(s), 1); LeaveCriticalSection(s); is(taken(s), 0);
        hold_there(1, s); is(F(RtlTryEnterCriticalSection)(s), 0); hold_there(0, s); is(taken(s), 0);
    }
}
T(NTSTATUS, RtlLeaveCriticalSection, (CRITICAL_SECTION *)) {
    for (int k = 0; k < 2; k++) {
        CRITICAL_SECTION *s = places[k];
        EnterCriticalSection(s); EnterCriticalSection(s); F(RtlLeaveCriticalSection)(s); is(taken(s), 1); is(s->RecursionCount, 1); F(RtlLeaveCriticalSection)(s); is(taken(s), 0); is(s->RecursionCount, 0); is(s->OwningThread, 0);
    }
    kept();
}
T(void, RtlAcquireSRWLockExclusive, (SRWLOCK *)) { for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; F(RtlAcquireSRWLockExclusive)(l); is(TryAcquireSRWLockExclusive(l), 0); is(TryAcquireSRWLockShared(l), 0); ReleaseSRWLockExclusive(l); is(l->Ptr, 0); } kept(); }
T(BOOLEAN, RtlTryAcquireSRWLockExclusive, (SRWLOCK *)) {
    for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; is(F(RtlTryAcquireSRWLockExclusive)(l), 1); is(F(RtlTryAcquireSRWLockExclusive)(l), 0); ReleaseSRWLockExclusive(l); AcquireSRWLockShared(l); is(F(RtlTryAcquireSRWLockExclusive)(l), 0); ReleaseSRWLockShared(l); }
}
T(void, RtlReleaseSRWLockExclusive, (SRWLOCK *)) { for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; AcquireSRWLockExclusive(l); F(RtlReleaseSRWLockExclusive)(l); is(l->Ptr, 0); is(TryAcquireSRWLockShared(l), 1); ReleaseSRWLockShared(l); } kept(); }
T(void, RtlAcquireSRWLockShared, (SRWLOCK *)) { for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; for (int i = 0; i < 9; i++) F(RtlAcquireSRWLockShared)(l); is(TryAcquireSRWLockExclusive(l), 0); is(TryAcquireSRWLockShared(l), 1); for (int i = 0; i < 10; i++) ReleaseSRWLockShared(l); is(l->Ptr, 0); } kept(); }
T(BOOLEAN, RtlTryAcquireSRWLockShared, (SRWLOCK *)) {
    for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; for (int i = 0; i < 3; i++) is(F(RtlTryAcquireSRWLockShared)(l), 1); for (int i = 0; i < 3; i++) ReleaseSRWLockShared(l); AcquireSRWLockExclusive(l); is(F(RtlTryAcquireSRWLockShared)(l), 0); ReleaseSRWLockExclusive(l); }
}
T(void, RtlReleaseSRWLockShared, (SRWLOCK *)) { for (int k = 0; k < 2; k++) { SRWLOCK *l = slims[k]; for (int i = 0; i < 5; i++) AcquireSRWLockShared(l); for (int i = 0; i < 5; i++) { is(TryAcquireSRWLockExclusive(l), 0); F(RtlReleaseSRWLockShared)(l); } is(l->Ptr, 0); is(TryAcquireSRWLockExclusive(l), 1); ReleaseSRWLockExclusive(l); } kept(); }
T(void, RtlWakeConditionVariable, (CONDITION_VARIABLE *)) { CONDITION_VARIABLE v = CONDITION_VARIABLE_INIT; F(RtlWakeConditionVariable)(&v); is(v.Ptr, 0); is(woken((void *)F(RtlWakeConditionVariable), 0), 1); }
T(void, RtlWakeAllConditionVariable, (CONDITION_VARIABLE *)) { CONDITION_VARIABLE v = CONDITION_VARIABLE_INIT; F(RtlWakeAllConditionVariable)(&v); is(v.Ptr, 0); is(woken((void *)F(RtlWakeAllConditionVariable), 0), 1); }
T(void, WakeByAddressSingle, (void *)) { LONG word = 7; F(WakeByAddressSingle)(&word); is(word, 7); is(woken((void *)F(WakeByAddressSingle), 1), 1); }
T(void, WakeByAddressAll, (void *)) { LONG word = 7; F(WakeByAddressAll)(&word); is(word, 7); is(woken((void *)F(WakeByAddressAll), 1), 1); }
T(void, RtlWakeAddressSingle, (void *)) { LONG word = 7; F(RtlWakeAddressSingle)(&word); is(word, 7); is(woken((void *)F(RtlWakeAddressSingle), 1), 1); }
T(void, RtlWakeAddressAll, (void *)) { LONG word = 7; F(RtlWakeAddressAll)(&word); is(word, 7); is(woken((void *)F(RtlWakeAddressAll), 1), 1); }
T(BOOL, InitOnceExecuteOnce, (INIT_ONCE *, PINIT_ONCE_FN, void *, void **)) {
    INIT_ONCE o = INIT_ONCE_STATIC_INIT; void *c = 0; onces = 0;
    is(F(InitOnceExecuteOnce)(&o, refuses, 0, &c), 0); is(onces, 1);
    is(F(InitOnceExecuteOnce)(&o, once, (void *)0x1230, &c), 1); is(c, 0x1230); is(onces, 2); c = 0;
    for (int i = 0; i < 3; i++) { is(F(InitOnceExecuteOnce)(&o, once, (void *)0x4560, &c), 1); is(c, 0x1230); is(F(InitOnceExecuteOnce)(&o, once, 0, 0), 1); }
    is(onces, 2);
}
T(NTSTATUS, RtlRunOnceExecuteOnce, (INIT_ONCE *, PINIT_ONCE_FN, void *, void **)) {
    INIT_ONCE o = INIT_ONCE_STATIC_INIT; void *c = 0; onces = 0;
    is(F(RtlRunOnceExecuteOnce)(&o, once, (void *)0x1230, &c), 0); is(c, 0x1230); c = 0;
    is(F(RtlRunOnceExecuteOnce)(&o, once, (void *)0x4560, &c), 0); is(c, 0x1230); is(onces, 1);
}

// Text: `text` makes some, which ends with the last byte before memory that isn't there, `a` and `b` are in it.
#define LENGTH(name, type) T(size_t, name, (const type *)) { ROUNDS { text(r, sizeof(type)); is(F(name)((type *)a), length_of(a, sizeof(type))); is(F(name)((type *)b), length_of(b, sizeof(type))); } same_text(); kept(); }
LENGTH(strlen, char)
LENGTH(wcslen, wchar_t)
// Which other letters are the same but for their case depends on the locale, so those that ignore it get none.
#define COMPARED(name, type, letters) T(int, name, (const type *, const type *)) { ROUNDS { text(letters ? ASCII | r : r, sizeof(type)); int n = F(name)((type *)a, (type *)b); is(sign(n), order_of(a, b, sizeof(type), letters, -1)); say(n); is(F(name)((type *)a, (type *)a), 0); } same_text(); kept(); }
COMPARED(strcmp, char, 0)
COMPARED(wcscmp, wchar_t, 0)
COMPARED(_stricmp, char, 1)
COMPARED(_wcsicmp, wchar_t, 1)
#define COUNTED(name, type, letters) T(int, name, (const type *, const type *, size_t)) { ROUNDS { text(letters ? ASCII | r : r, sizeof(type)); size_t most = random() % 60; int n = F(name)((type *)a, (type *)b, most); \
    is(sign(n), order_of(a, b, sizeof(type), letters, most)); say(n); is(sign(F(name)((type *)a, (type *)b, 0x7FFFFFFF)), order_of(a, b, sizeof(type), letters, -1)); \
    /* No more is read than the count. */ is(F(name)((type *)(end - 3 * sizeof(type)), (type *)(end - 3 * sizeof(type)), 3), 0); } same_text(); kept(); }
COUNTED(strncmp, char, 0)
COUNTED(wcsncmp, wchar_t, 0)
COUNTED(_strnicmp, char, 1)
COUNTED(_wcsnicmp, wchar_t, 1)
#define FOUND(name, type, letter, last) T(type *, name, (const type *, letter)) { ROUNDS { text(r, sizeof(type)); for (int i = 0; i < 4; i++) { int c = i ? letters[random() % sizeof letters] : 0; is(where(F(name)((type *)a, (letter)c)), where(place_of(a, c, sizeof(type), last))); } } same_text(); kept(); }
FOUND(strchr, char, int, 0)
FOUND(wcschr, wchar_t, wchar_t, 0)
FOUND(strrchr, char, int, 1)
FOUND(wcsrchr, wchar_t, wchar_t, 1)
#define WITHIN(name, type) T(type *, name, (const type *, const type *)) { ROUNDS { text(r, sizeof(type)); type some[8]; size_t n = random() % 7, all = length_of(a, sizeof(type)), from = all ? random() % all : 0; \
    if (r & 1) { for (size_t i = 0; i < n; i++) some[i] = letters[random() % sizeof letters]; } else { if (n > all - from) n = all - from; for (size_t i = 0; i < n; i++) some[i] = ((type *)a)[from + i]; } some[n] = 0; \
    is(where(F(name)((type *)a, some)), where(part_of(a, some, sizeof(type)))); } same_text(); kept(); }
WITHIN(strstr, char)
WITHIN(wcsstr, wchar_t)
T(void *, memchr, (const void *, int, size_t)) {
    ROUNDS {
        text(r, 1); int c = letters[random() % sizeof letters] | (r & 1 ? 0x100 : 0);
        size_t most = end - a;
        for (size_t n = 0; n <= most; n += 1 + random() % 40) { unsigned char *p = a; size_t i = 0; while (i < n && p[i] != (unsigned char)c) i++; is(where(F(memchr)(a, c, n)), i < n ? where(a + i) : (ULONG64)-1); }
        // What is behind the first one needn't be there.
        end[-1] = 5; is(where(F(memchr)(end - 1, 5, 0x7FFFFFFFFFFFFFFF)), where(end - 1)); end[-1] = 0;
    }
    kept();
}
T(int, memcmp, (const void *, const void *, size_t)) {
    ROUNDS {
        text(r, 1); size_t n = random() % 200; if (r % 9 == 0) n += 300;
        const unsigned char *p = end - n, *q = here - n; copy(here - n, p, n);
        is(F(memcmp)(p, q, n), 0);
        if (n) { size_t i = random() % n; unsigned char old = here[i - n]; here[i - n] ^= 1 << random() % 8; int k = F(memcmp)(p, q, n); is(sign(k), p[i] < q[i] ? -1 : 1); say(k); is(F(memcmp)(p, q, i), 0); here[i - n] = old; }
    }
    kept();
}
// Copies: from text at its end to a place that ends there too, or near it.
#define COPIES(name, type, gives) T(type, name, (void *, const void *, size_t)) { ROUNDS { size_t n = sizes_of(r); text(r, 1); unsigned char *to = room(r, n); const unsigned char *from = end - n - (r & 2 ? random() % 20 : 0); \
    expect_copy(to, from, n); gives(F(name)(to, from, n), to); is(as_expected(), 1); is(same_text(), 1); } kept(); }
#define MOVES(name, type, gives) T(type, name, (void *, const void *, size_t)) { ROUNDS { size_t n = sizes_of(r); unsigned char *to = room(r, n + 40), *from = to + random() % 41; if (r & 1) { unsigned char *t = to; to = from; from = t; } \
    expect_copy(to, from, n); gives(F(name)(to, from, n), to); is(as_expected(), 1); } kept(); }
#define NOTHING(call, to) call
COPIES(memcpy, void *, is)
MOVES(memmove, void *, is)
COPIES(RtlCopyMemory, void, NOTHING)
MOVES(RtlMoveMemory, void, NOTHING)
#define CHECKED(name, clears) T(int, name, (void *, size_t, const void *, size_t)) { \
    ROUNDS { size_t n = sizes_of(r); text(r, 1); unsigned char *to = room(r, n); const unsigned char *from = end - n; expect_copy(to, from, n); is(F(name)(to, n + r % 3, from, n), 0); is(as_expected(), 1); } \
    kept(); \
    if (!handled()) return; \
    unsigned char some[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }; \
    is(F(name)(0, 0, 0, 0), 0); is(F(name)(some, 8, 0, 3), EINVAL); is(all_are(some, 0, 8), clears); is(F(name)(0, 8, some, 3), EINVAL); \
    fill(some, 9, 8); is(F(name)(some, 4, end - 20, 5), ERANGE); is(all_are(some, clears ? 0 : 9, 4) && some[4] == 9, 1); }
CHECKED(memcpy_s, 1)
CHECKED(memmove_s, 0)
T(void *, memset, (void *, int, size_t)) { ROUNDS { size_t n = sizes_of(r); unsigned char *to = room(r, n); int c = (int)random(); expect_fill(to, (unsigned char)c, n); is(F(memset)(to, c, n), to); is(as_expected(), 1); } kept(); }
T(void, RtlFillMemory, (void *, SIZE_T, int)) { ROUNDS { size_t n = sizes_of(r); unsigned char *to = room(r, n); int c = random() & 255; expect_fill(to, (unsigned char)c, n); F(RtlFillMemory)(to, n, c); is(as_expected(), 1); } kept(); }
T(void, RtlZeroMemory, (void *, SIZE_T)) { ROUNDS { size_t n = sizes_of(r); unsigned char *to = room(r, n); expect_fill(to, 0, n); F(RtlZeroMemory)(to, n); is(as_expected(), 1); } kept(); }
#define TEXT_COPY(name, type) T(type *, name, (type *, const type *)) { ROUNDS { text(r, sizeof(type)); size_t n = (length_of(a, sizeof(type)) + 1) * sizeof(type); unsigned char *to = room(r, n); if (sizeof(type) == 2 && (ULONG_PTR)to & 1) continue; \
    expect_copy(to, a, n); is(F(name)((type *)to, (type *)a), to); is(as_expected(), 1); is(same_text(), 1); } kept(); }
TEXT_COPY(strcpy, char)
TEXT_COPY(wcscpy, wchar_t)
#define TEXT_ADDED(name, type) T(type *, name, (type *, const type *)) { ROUNDS { text(r, sizeof(type)); size_t n = (length_of(a, sizeof(type)) + 1) * sizeof(type), first = random() % 50 * sizeof(type); unsigned char *to = room(r, n + first); \
    if (sizeof(type) == 2 && (ULONG_PTR)to & 1) continue; for (size_t i = 0; i < first; i++) to[i] = 'x'; for (size_t i = 0; i < sizeof(type); i++) to[first + i] = 0; keep_room(); \
    expect_copy(to + first, a, n); is(F(name)((type *)to, (type *)a), to); is(as_expected(), 1); is(same_text(), 1); } kept(); }
TEXT_ADDED(strcat, char)
TEXT_ADDED(wcscat, wchar_t)
#define TEXT_SOME(name, type) T(type *, name, (type *, const type *, size_t)) { ROUNDS { text(r, sizeof(type)); size_t n = sizes_of(r) % 300, all = length_of(a, sizeof(type)), k = n < all ? n : all; unsigned char *to = room(r, n * sizeof(type)); if (sizeof(type) == 2 && (ULONG_PTR)to & 1) continue; \
    expect_copy(to, a, k * sizeof(type)); expect_more(to + k * sizeof(type), 0, (n - k) * sizeof(type)); is(F(name)((type *)to, (type *)a, n), to); is(as_expected(), 1); \
    /* A source without an end, of which no more is read than the count. */ fill(end - 6, 'q', 6); is(F(name)((type *)to, (type *)(end - 6), n < 6 / sizeof(type) ? n : 6 / sizeof(type)), to); } kept(); }
TEXT_SOME(strncpy, char)
TEXT_SOME(wcsncpy, wchar_t)
#define CASES(name, type, first) T(type *, name, (type *)) { ROUNDS { text(ASCII | r, sizeof(type)); size_t n = length_of(a, sizeof(type)); unsigned char *to = room(r, (n + 1) * sizeof(type)); if (sizeof(type) == 2 && (ULONG_PTR)to & 1) continue; \
    copy(to, a, (n + 1) * sizeof(type)); keep_room(); for (size_t i = 0; i < n; i++) { type c = ((type *)a)[i]; if (c >= first && c < first + 26) expect_flip(to + i * sizeof(type)); } is(F(name)((type *)to), to); is(as_expected(), 1); } kept(); }
CASES(_strlwr, char, 'A')
CASES(_strupr, char, 'a')
CASES(_wcslwr, wchar_t, 'A')
CASES(_wcsupr, wchar_t, 'a')

// Characters: 0 to 127 as in every locale, up to 255 and EOF as in "C", where no more are letters.
#define KIND(name, wide, truth) T(int, name, (int)) { for (int c = wide ? 0 : -1; c < (wide ? 128 : 256); c++) { int k = F(name)(c); is(k != 0, c >= 0 && c < 128 && (truth)); say(k); } if (wide) for (int c = 128; c < 0x3000; c += 7) say(F(name)(c)); kept(); }
#define UP (c >= 'A' && c <= 'Z')
#define LOW (c >= 'a' && c <= 'z')
#define NUMBER (c >= '0' && c <= '9')
#define KINDS(name, truth) KIND(is##name, 0, truth) KIND(isw##name, 1, truth)
KINDS(upper, UP)
KINDS(lower, LOW)
KINDS(digit, NUMBER)
KINDS(alpha, UP || LOW)
KINDS(alnum, UP || LOW || NUMBER)
KINDS(xdigit, NUMBER || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
KINDS(space, c == ' ' || (c >= 9 && c <= 13))
KINDS(cntrl, c < 32 || c == 127)
KINDS(graph, c > 32 && c < 127)
KINDS(print, c >= 32 && c < 127)
KINDS(punct, c > 32 && c < 127 && !(UP || LOW || NUMBER))
#define CHANGED(name, result, wide, condition) T(result, name, (int)) { for (int c = wide ? 0 : -1; c < (wide ? 128 : 256); c++) is((int)F(name)(c), (condition) ? c ^ 32 : c); if (wide) for (int c = 128; c < 0x3000; c += 7) say(F(name)(c)); kept(); }
CHANGED(tolower, int, 0, UP)
CHANGED(toupper, int, 0, LOW)
CHANGED(towlower, wint_t, 1, UP)
CHANGED(towupper, wint_t, 1, LOW)

// Numbers: by their bits, as 0 and -0 are equal and a NaN is not. What becomes of a NaN's bits every way says alike.
#define DOUBLES for (int i = 0; i < REALS; i++) { double x = real(i); ULONG64 u = bits(x);
#define FLOATS for (int i = 0; i < REALS; i++) { float x = small(i); DWORD u = small_bits(x);
#define WHOLES(name, kind) T(double, name, (double)) { DOUBLES double y = F(name)(x); say(bits(y)); if (is_nan(u)) is(is_nan(bits(y)), 1); else is(bits(y), bits(whole(x, kind))); } kept(); } \
    T(float, name##f, (float)) { FLOATS float y = F(name##f)(x); say(small_bits(y)); if (small_nan(u)) is(small_nan(small_bits(y)), 1); else is(small_bits(y), small_bits((float)whole((double)x, kind))); } kept(); }
WHOLES(floor, -1)
WHOLES(ceil, 1)
WHOLES(trunc, 0)
WHOLES(round, 2)
T(double, modf, (double, double *)) { DOUBLES struct { ULONG64 before; double whole; ULONG64 after; } o = { 1, 2, 3 }; double y = F(modf)(x, &o.whole); say(bits(y)); say(bits(o.whole)); is(o.before == 1 && o.after == 3, 1);
    if (is_nan(u)) { is(is_nan(bits(y)), 1); continue; } double w = whole(x, 0); is(bits(o.whole), bits(w)); is(bits(y), is_infinite(u) ? u & SIGN : bits(x - w) | (u & SIGN)); } kept(); }
T(float, modff, (float, float *)) { FLOATS struct { DWORD before; float whole; DWORD after; } o = { 1, 2, 3 }; float y = F(modff)(x, &o.whole); say(small_bits(y)); say(small_bits(o.whole)); is(o.before == 1 && o.after == 3, 1);
    if (small_nan(u)) { is(small_nan(small_bits(y)), 1); continue; } float w = (float)whole((double)x, 0); is(small_bits(o.whole), small_bits(w)); is(small_bits(y), small_infinite(u) ? u & 0x80000000 : small_bits(x - w) | (u & 0x80000000)); } kept(); }
T(double, fabs, (double)) { DOUBLES is(bits(F(fabs)(x)), u & ~SIGN); } kept(); }
T(float, fabsf, (float)) { FLOATS is(small_bits(F(fabsf)(x)), u & 0x7FFFFFFF); } kept(); }
T(double, sqrt, (double)) {
    is(bits(F(sqrt)(2)), 0x3FF6A09E667F3BCD); is(bits(F(sqrt)(-0.0)), SIGN); is(bits(F(sqrt)(4.9406564584124654e-324)), 0x1E60000000000000);
    DOUBLES set_errno(0); double y = F(sqrt)(x); say(bits(y)); if (u > SIGN && !is_nan(u)) { is(is_nan(bits(y)), 1); is_errno(EDOM); } else { is_errno(0); if (u < 0x7FE0000000000000 && u > 0x0360000000000000) is(close_to(y * y, x), 1); if (u == 0x7FF0000000000000) is(bits(y), u); } } kept();
}
T(float, sqrtf, (float)) {
    is(small_bits(F(sqrtf)(2)), 0x3FB504F3); is(small_bits(F(sqrtf)(-0.0f)), 0x80000000);
    FLOATS set_errno(0); float y = F(sqrtf)(x); say(small_bits(y)); if (u > 0x80000000 && !small_nan(u)) { is(small_nan(small_bits(y)), 1); is_errno(EDOM); } else is_errno(0); } kept();
}
T(int, _finite, (double)) { DOUBLES is(F(_finite)(x) != 0, !is_nan(u) && !is_infinite(u)); } kept(); }
T(int, _isnan, (double)) { DOUBLES is(F(_isnan)(x) != 0, is_nan(u)); } kept(); }
T(int, _finitef, (float)) { FLOATS is(F(_finitef)(x) != 0, !small_nan(u) && !small_infinite(u)); } kept(); }
T(int, _isnanf, (float)) { FLOATS is(F(_isnanf)(x) != 0, small_nan(u)); } kept(); }
T(int, _fpclass, (double)) { DOUBLES is(F(_fpclass)(x), class_of(u)); } kept(); }
// The functions behind fpclassify and signbit. FP_ZERO and the others are what float.h's page says of them.
#define CLASSES(name, type, each) T(short, name, (type)) { each int k = F(name)(x); is(k, FP_KIND(u)); } kept(); }
#define FP_KIND(u) (kind_of(u))
CLASSES(_dclass, double, DOUBLES)
CLASSES(_ldclass, double, DOUBLES)
#undef FP_KIND
#define FP_KIND(u) (small_kind(u))
CLASSES(_fdclass, float, FLOATS)
#undef FP_KIND
T(int, _dsign, (double)) { DOUBLES is(F(_dsign)(x) != 0, u >> 63); } kept(); }
T(int, _ldsign, (double)) { DOUBLES is(F(_ldsign)(x) != 0, u >> 63); } kept(); }
T(int, _fdsign, (float)) { FLOATS is(F(_fdsign)(x) != 0, u >> 31); } kept(); }

// Sorts and searches, with comparisons of this kind of code and of the other.
T(void, qsort, (void *, size_t, size_t, Compare)) {
    static const int counts[] = { 0, 1, 2, 3, 10, 100, 700 }, widths[] = { 4, 5, 8, 12, 24 };
    for (int k = 0; k < 2; k++) for (int c = 0; c < 7; c++) for (int w = 0; w < 5; w++) {
        int n = counts[c], size = widths[w]; unsigned char *p = room(1, n * size); LONG64 sum = 0;
        for (int i = 0; i < n * size; i++) p[i] = (unsigned char)random();
        for (int i = 0; i < n; i++) { *(int *)(p + i * size) = (int)random() % 300; sum += digest(p + i * size, size); }
        F(qsort)(p, n, size, k && other ? other->compare : compare);
        for (int i = 0; i < n; i++) { sum -= digest(p + i * size, size); if (i) is(*(int *)(p + (i - 1) * size) <= *(int *)(p + i * size), 1); say(digest(p + i * size, size)); }
        is(sum, 0);
    }
    kept();
}
T(void, qsort_s, (void *, size_t, size_t, CompareWith, void *)) {
    for (int k = 0; k < 2; k++) {
        int v[200], calls = 0; for (int i = 0; i < 200; i++) v[i] = (int)random() % 100;
        F(qsort_s)(v, 200, 4, k && other ? other->compare_with : compare_with, &calls);
        for (int i = 1; i < 200; i++) is(v[i - 1] <= v[i], 1);
        is(calls > 199, 1); say(calls);
    }
    kept();
}
T(void *, bsearch, (const void *, const void *, size_t, size_t, Compare)) {
    int *v = (int *)room(1, 400); for (int i = 0; i < 100; i++) v[i] = i * 3;
    for (int k = 0; k < 2; k++) for (int key = -2; key < 304; key++) { int *p = F(bsearch)(&key, v, 100, 4, k && other ? other->compare : compare); is(p ? p - v : -1, key >= 0 && key < 300 && key % 3 == 0 ? key / 3 : -1); }
    int key = 3; is(F(bsearch)(&key, v, 0, 4, compare), 0);
    kept();
}
T(void *, bsearch_s, (const void *, const void *, size_t, size_t, CompareWith, void *)) {
    int *v = (int *)room(1, 400), calls = 0; for (int i = 0; i < 100; i++) v[i] = i * 3;
    for (int k = 0; k < 2; k++) for (int key = -2; key < 304; key++) { int *p = F(bsearch_s)(&key, v, 100, 4, k && other ? other->compare_with : compare_with, &calls); is(p ? p - v : -1, key >= 0 && key < 300 && key % 3 == 0 ? key / 3 : -1); }
    say(calls); kept();
}

// What programs read all the time.
T(void *, FlsGetValue, (DWORD)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) { FlsSetValue(fibers[i], (void *)(i * 0x100000001ull)); SetLastError(5); is(F(FlsGetValue)(fibers[i]), i * 0x100000001ull); is(GetLastError(), 0); }
    static const DWORD none[] = { 0, 4080, 100000, 0xFFFFFFFF };
    for (int i = 0; i < 4; i++) { SetLastError(5); is(F(FlsGetValue)(none[i]), 0); is(GetLastError(), ERROR_INVALID_PARAMETER); }
}
T(void *, FlsGetValue2, (DWORD)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) { FlsSetValue(fibers[i], (void *)(i + 9)); SetLastError(5); is(F(FlsGetValue2)(fibers[i]), i + 9); is(GetLastError(), 5); }
    is(F(FlsGetValue2)(0), 0); is(F(FlsGetValue2)(100000), 0);
}
T(BOOL, FlsSetValue, (DWORD, void *)) {
    for (ULONG_PTR i = 0; i < SLOTS_USED; i++) for (int k = 0; k < 3; k++) { void *v = k == 1 ? 0 : (void *)~i; is(F(FlsSetValue)(fibers[i], v) != 0, 1); is(FlsGetValue(fibers[i]), v); }
    DWORD gone = FlsAlloc(0); is(F(FlsSetValue)(gone, (void *)3) != 0, 1); FlsFree(gone);
    SetLastError(5); is(F(FlsSetValue)(gone, (void *)3), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(5); is(F(FlsSetValue)(0, 0), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
}
T(int *, _errno, (void)) { int *p = F(_errno)(); *p = 4711; is(*F(_errno)(), 4711); is(p, error_now()); *p = 0; kept(); }
T(BOOL, IsDebuggerPresent, (void)) { unsigned char *peb = RtlGetCurrentPeb(); is(F(IsDebuggerPresent)(), 0); peb[2] = 1; is(F(IsDebuggerPresent)(), 1); peb[2] = 0; is(F(IsDebuggerPresent)(), 0); kept(); }
T(UINT, GetACP, (void)) { is(F(GetACP)(), 1252); kept(); }
T(UINT, GetOEMCP, (void)) { is(F(GetOEMCP)(), 437); kept(); }
#define MODULE(name, text) T(HMODULE, name, (__typeof__(&*text))) { is(F(name)(0), *(void **)((char *)RtlGetCurrentPeb() + 0x10)); kept(); is(F(name)(text), own_base_of(text)); SetLastError(5); is(F(name)(text + 1), 0); is(GetLastError(), ERROR_MOD_NOT_FOUND); }
#define own_base_of(text) (sizeof *text == 1 ? (void *)GetModuleHandleW(L"ntdll.dll") : (void *)GetModuleHandleA("ntdll.dll"))
MODULE(GetModuleHandleW, (const wchar_t *)L"ntdll.dll")
MODULE(GetModuleHandleA, (const char *)"ntdll.dll")
#undef MODULE
#undef own_base_of
T(DWORD, GetActiveProcessorCount, (WORD)) {
    SYSTEM_INFO i; GetSystemInfo(&i); is(F(GetActiveProcessorCount)(0), i.dwNumberOfProcessors); is(F(GetActiveProcessorCount)(0xFFFF), i.dwNumberOfProcessors); kept();
    is(F(GetActiveProcessorCount)(3), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
}
T(BOOL, IsProcessorFeaturePresent, (DWORD)) { for (DWORD i = 0; i < 64; i++) is(F(IsProcessorFeaturePresent)(i), *(volatile BYTE *)(ULONG_PTR)(0x7FFE0274 + i) != 0); is(F(IsProcessorFeaturePresent)(64), 0); is(F(IsProcessorFeaturePresent)(0xFFFFFFFF), 0); kept(); }
T(void *, RtlEncodePointer, (void *)) { for (ULONG64 i = 0; i < 200; i++) { void *p = (void *)(mixed((int)i) * (i != 0)), *e = F(RtlEncodePointer)(p); is(e, EncodePointer(p)); is(DecodePointer(e), p); } kept(); }
T(void *, RtlDecodePointer, (void *)) { for (ULONG64 i = 0; i < 200; i++) { void *p = (void *)(mixed((int)i) * (i != 0)); is(F(RtlDecodePointer)(EncodePointer(p)), p); is(F(RtlDecodePointer)(p), DecodePointer(p)); } kept(); }
// The same clock whoever asks, and a place that needn't be aligned.
#define CLOCK(name) T(void, name, (FILETIME *)) { \
    char three[40]; ULONG64 *times[3] = { (ULONG64 *)three, (ULONG64 *)(three + 12), (ULONG64 *)(three + 26) }; \
    for (int i = 0; i < 3000; i++) { GetSystemTimeAsFileTime((FILETIME *)times[0]); F(name)((FILETIME *)times[1]); GetSystemTimePreciseAsFileTime((FILETIME *)times[2]); if (*times[0] > *times[1] || *times[1] > *times[2] || *times[2] - *times[0] > 100000000) is(*times[1], *times[0]); } \
    SYSTEMTIME s; ULONG64 t; GetSystemTime(&s); SystemTimeToFileTime(&s, (FILETIME *)&t); is(t - *times[0] + 1000000 < 100000000, 1); kept(); }
CLOCK(GetSystemTimeAsFileTime)
CLOCK(GetSystemTimePreciseAsFileTime)
#undef CLOCK
// The value is another at each size. That the same one waits is said for the shortest time.
#define WAITS(name, time, over, yes, no) T(__typeof__(name(0, 0, 0, 0)), name, (const volatile void *, const void *, SIZE_T, __typeof__(time))) { \
    unsigned char x[24], y[24]; LARGE_INTEGER least = { .QuadPart = -1 }; (void)least; \
    for (int by = 0; by < 2; by++) for (int size = 1; size <= 8; size *= 2) for (int i = 0; i <= size; i++) { \
        fill(x, 1, 24); fill(y, 1, 24); y[by * 8 + i] = 2; \
        if (i < size) { SetLastError(KEPT); is(F(name)(x + by * 8, y + by * 8, size, time), yes); kept(); } else is(F(name)(x + by * 8, y + by * 8, size, over), no); } \
    int bad = F(name)(x, y, 3, over); say(bad); is(bad != yes || yes != no, 1); }
WAITS(WaitOnAddress, INFINITE, 0, 1, 0)
WAITS(RtlWaitOnAddress, (const LARGE_INTEGER *)0, &least, 0, STATUS_TIMEOUT)
#undef WAITS
#define VARIABLE(name, type, set, L) T(DWORD, name, (const type *, type *, DWORD)) { \
    static const type one[] = { 'Q', 'u', 'i', 'c', 'k', '_', '1', 0 }, other[] = { 'q', 'U', 'I', 'C', 'K', '_', '1', 0 }, more[] = { 'Q', 'U', 'I', 'C', 'K', '_', '1', '1', 0 }, less[] = { 'Q', 'U', 'I', 'C', 'K', '_', 0 }, nothing[] = { 0 }, wrong_[] = { 'Q', '=', 0 }, at_[] = { 'Q', 'U', 'I', 'C', 'K', 0x7F, '1', 0 }; \
    type value[200]; set(more, one); \
    ROUNDS { \
        int n = r < 100 ? r : (int)(random() % 199); for (int i = 0; i < n; i++) value[i] = (type)(1 + random() % 127); if (r % 5 == 4 && n) value[random() % n] = 0xE4; value[n] = 0; is(set(one, value) != 0, 1); \
        unsigned char *to = room(r, (n + 1) * sizeof(type)); expect_copy(to, (unsigned char *)value, (n + 1) * sizeof(type)); \
        SetLastError(5); is(F(name)(r & 2 ? one : other, (type *)to, n + 1 + r % 3), n); is(GetLastError(), 0); is(as_expected(), 1); \
        to = room(r, n * sizeof(type)); is(F(name)(one, (type *)to, n), n + 1); is(as_expected(), 1); SetLastError(5); is(F(name)(other, 0, 0), n + 1); is(GetLastError(), 0); \
        SetLastError(5); is(F(name)(r & 1 ? less : at_, (type *)to, 0), 0); is(GetLastError(), ERROR_ENVVAR_NOT_FOUND); \
    } \
    /* The name is in the room for the value, or ends where memory does. */ \
    set(one, more); type both[40]; for (int k = 0; k < 8; k++) { copy((unsigned char *)(both + k), (const unsigned char *)one, sizeof one); is(F(name)(both + k, both + 4, 30), 8); is(memcmp(both + 4, more, sizeof more), 0); } \
    unsigned char *to = room(0, sizeof one); copy(to, (const unsigned char *)one, sizeof one); is(F(name)((type *)to, both, 40), 8); \
    SetLastError(5); is(F(name)(nothing, both, 40), 0); is(GetLastError(), ERROR_ENVVAR_NOT_FOUND); SetLastError(5); is(F(name)(wrong_, both, 40), 0); say(GetLastError()); \
    set(one, 0); SetLastError(5); is(F(name)(one, both, 40), 0); is(GetLastError(), ERROR_ENVVAR_NOT_FOUND); is(F(name)(more, both, 40), 7); set(more, 0); SetLastError(KEPT); }
VARIABLE(GetEnvironmentVariableW, wchar_t, SetEnvironmentVariableW, 0)
VARIABLE(GetEnvironmentVariableA, char, SetEnvironmentVariableA, 0)
#undef VARIABLE
// ASCII is the same in all of `pages`. With a letter past it both kinds of code have to say the same.
T(int, MultiByteToWideChar, (UINT, DWORD, const char *, int, wchar_t *, int)) {
    for (int p = 0; p < 4; p++) ROUNDS {
        text(r % 4 ? ASCII | r : r, 1); int n = (int)length_of(a, 1) + 1, plain = 1; for (int i = 0; i < n; i++) if (a[i] > 127) plain = 0;
        unsigned char *to = room(r, n * 2); int k = F(MultiByteToWideChar)(pages[p], 0, (char *)a, r & 8 ? n : -1, (wchar_t *)to, n + r % 3);
        if (plain) { is(k, n); wchar_t w[600]; for (int i = 0; i < n; i++) w[i] = a[i]; expect_copy(to, (unsigned char *)w, n * 2); is(as_expected(), 1); } else { say(k); say(digest(to, n * 2)); }
        k = F(MultiByteToWideChar)(pages[p], 0, (char *)a, r & 8 ? -1 : n, 0, 0); if (plain) is(k, n); else say(k);
        is(same_text(), 1); if (plain) kept();
        if (n > 1 && plain) { SetLastError(5); is(F(MultiByteToWideChar)(pages[p], 0, (char *)a, n, (wchar_t *)to, n - 1), 0); is(GetLastError(), ERROR_INSUFFICIENT_BUFFER); }
        SetLastError(KEPT);
    }
    // Over each other a little is allowed, and to be the same isn't.
    wchar_t w[30]; static const wchar_t same[] = L"0123456789";
    for (int by = 0; by < 12; by++) { char *t = (char *)w + by; copy((unsigned char *)t, (const unsigned char *)"0123456789", 11); is(F(MultiByteToWideChar)(CP_UTF8, 0, t, 11, w, 30), by ? 11 : 0); say(memcmp(w, same, 22) == 0); }
    SetLastError(5); is(F(MultiByteToWideChar)(CP_UTF8, 0, "a", 0, w, 9), 0); is(GetLastError(), ERROR_INVALID_PARAMETER); SetLastError(5); is(F(MultiByteToWideChar)(CP_UTF8, 0, 0, 1, w, 9), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(5); is(F(MultiByteToWideChar)(CP_UTF8, 0, "a", 1, w, -1), 0); is(GetLastError(), ERROR_INVALID_PARAMETER); SetLastError(5); is(F(MultiByteToWideChar)(CP_UTF8, 1, "a", 1, w, 9), 0); is(GetLastError(), ERROR_INVALID_FLAGS);
}
T(int, WideCharToMultiByte, (UINT, DWORD, const wchar_t *, int, char *, int, const char *, BOOL *)) {
    for (int p = 0; p < 4; p++) ROUNDS {
        text(r % 4 ? ASCII | r : r, 2); int n = (int)length_of(a, 2) + 1, plain = 1; for (int i = 0; i < n; i++) if (((wchar_t *)a)[i] > 127) plain = 0;
        unsigned char *to = room(r, n); int k = F(WideCharToMultiByte)(pages[p], 0, (wchar_t *)a, r & 8 ? n : -1, (char *)to, n, 0, 0);
        if (plain) { is(k, n); unsigned char c[600]; for (int i = 0; i < n; i++) c[i] = a[2 * i]; expect_copy(to, c, n); is(as_expected(), 1); } else say(k);
        k = F(WideCharToMultiByte)(pages[p], 0, (wchar_t *)a, r & 8 ? -1 : n, 0, 0, 0, 0); if (plain) is(k, n); else say(k);
        is(same_text(), 1); if (plain) kept();
        if (n > 1 && plain) { SetLastError(5); is(F(WideCharToMultiByte)(pages[p], 0, (wchar_t *)a, n, (char *)to, n - 1, 0, 0), 0); is(GetLastError(), ERROR_INSUFFICIENT_BUFFER); }
        SetLastError(KEPT);
    }
    char c[60]; BOOL used = 7; is(F(WideCharToMultiByte)(CP_ACP, 0, L"abc\x3B1", 4, c, 9, "?", &used), 4); is(used, 1); say(c[3]); is(F(WideCharToMultiByte)(CP_ACP, 0, L"abc", 3, c, 9, 0, &used), 3); is(used, 0);
    for (int by = 0; by < 24; by += 2) { copy((unsigned char *)c + by, (const unsigned char *)L"0123456789", 22); is(F(WideCharToMultiByte)(CP_UTF8, 0, (wchar_t *)(c + by), 11, c + 8, 40, 0, 0), by != 8 ? 11 : 0); say(digest((unsigned char *)c + 8, 11)); }
    SetLastError(5); is(F(WideCharToMultiByte)(CP_UTF8, 0, L"a", 0, c, 9, 0, 0), 0); is(GetLastError(), ERROR_INVALID_PARAMETER); SetLastError(5); is(F(WideCharToMultiByte)(CP_UTF8, 0, L"a", 1, c, 9, "?", 0), 0); is(GetLastError(), ERROR_INVALID_PARAMETER);
}
