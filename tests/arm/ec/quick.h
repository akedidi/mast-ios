// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What quick.c and quickly.dll share. Both have side.c, one as ARM64EC code and the other as x86-64 code, so that each thing is
// done by both kinds of code, to the same objects and through each other.
#pragma once
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <float.h>
#include <process.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <synchapi.h>

// The functions whose names the headers make macros of, or don't have.
#undef RtlMoveMemory
#undef RtlCopyMemory
#undef RtlFillMemory
#undef RtlZeroMemory
#undef GetCurrentProcess
#undef GetCurrentThread
#ifdef __cplusplus
extern "C" {
#endif
__declspec(dllimport) void NTAPI RtlMoveMemory(void *, const void *, SIZE_T);
__declspec(dllimport) void NTAPI RtlCopyMemory(void *, const void *, SIZE_T);
__declspec(dllimport) void NTAPI RtlFillMemory(void *, SIZE_T, int);
__declspec(dllimport) void NTAPI RtlZeroMemory(void *, SIZE_T);
__declspec(dllimport) BOOLEAN NTAPI RtlIsEcCode(DWORD64);

// One run of all answers by one side in one way.
#define MOST 180
typedef struct { ULONG64 hash[MOST]; int asked[MOST], bad; } Answers;

typedef int (*Compare)(const void *, const void *);
typedef int (*CompareWith)(void *, const void *, const void *);

// What eight threads do at once, four of each kind of code.
enum { SECTION, SLIM, BUFFER, BUFFER_SLIM, EVENT, SEMAPHORE, MUTEX, ONCE, HEAP, C_HEAP, ADDRESS, PINGPONG, SLOTS, JOBS };
#define THREADS 8
#define ONCES 400
typedef struct {
    int job, turns, threads;
    HANDLE go;
    CRITICAL_SECTION *section;
    SRWLOCK *lock;
    CONDITION_VARIABLE filled, emptied;
    HANDLE event, semaphore, mutex, sets[4], heap;
    INIT_ONCE once[ONCES];
    volatile LONG began[ONCES];
    void *volatile blocks[64];
    volatile LONG word, inside, readers, wrong, line;
    volatile LONG64 plain, twin;
    int queue, produced, consumed;
    DWORD slot[90];
} Shared;
enum { ONE_SLOT, ONE_SLOT_IS, ONE_ERROR, ONE_ERROR_IS, ONE_ALLOCATE, ONE_FREE, ONE_SIZE, ONE_RESIZE, ONE_EC };
typedef struct Side Side;
typedef struct { Shared *shared; const Side *other; int me; HANDLE thread; } Worker;

// Functions that get hooked, and that threads call when they are stopped.
enum { H_PROCESS, H_THREAD, H_COUNTER, H_TICKS, H_SLOT, H_ERROR, H_ALLOCATE, H_FREE, H_ENTER, H_LEAVE, H_EXCLUSIVE, H_SHARED, H_WAIT, H_SET, H_LENGTH, H_UPPER,
    H_COPY, H_COMPARE, H_FLOOR, H_FIRST, H_WIDE, HOOKED };

// Calls with a pointer that isn't right.
enum { F_STRLEN, F_WCSLEN, F_STRCMP, F_MEMCHR, F_READ, F_WRITE, F_FILL, F_STRCPY, F_ENTER, F_TRY, F_EXCLUSIVE, F_SHARED, F_COUNTER, F_MODF, F_ONCE, F_SORT, F_SEARCH, FAULTS };
typedef struct {
    DWORD code, count, thread; ULONG64 kind, at, rip, rsp, address; int flags, steps, vectored, filtered, finished, found, walked;
} Seen;

typedef struct {
    volatile LONG stop, ready, jobs, done; volatile LONG64 rounds; LONG64 bad; int which; HANDLE thread; DWORD id; ULONG_PTR low, high;
} Runner;
#define HELD 0x1111000011110000ull

struct Side {
    int ec;
    // answers.h
    void (*answers)(void *const *given, Answers *out, int show, const char *way);
    void *const *addresses;
    const char *const *names;
    // Threads.
    unsigned (__stdcall *work)(void *);
    LONG64 (*one)(int what, DWORD a, LONG64 b);     // see ONE_
    // Hooks.
    LONG64 (*call)(int which);
    LONG64 (*call_at)(int which, void *f);
    void *const *replaced;
    unsigned (__stdcall *watch)(void *);
    // Exceptions.
    int (*guard)(const Side *other, int which, void *bad, Seen *seen);
    int (*inner)(int which, void *bad, Seen *seen);
    LONG(NTAPI *vectored)(EXCEPTION_POINTERS *);
    void (*look)(Seen *seen, void **mend);
    int (*leave)(const Side *other, int how, int from);
    int (*thrown)(int from);
    // Threads that are stopped.
    unsigned (__stdcall *run)(void *);
    unsigned (__stdcall *hold)(void *);
    void (NTAPI *apc)(ULONG_PTR);
    void (*elsewhere)(void);
    // Callbacks.
    int (*callbacks)(const Side *other, int *line);
    Compare compare;
    CompareWith compare_with;
    int (*pass)(int from, const Side *back, volatile int *finished);
    Compare compare_out;
    CompareWith compare_with_out;
    PINIT_ONCE_FN once_out;
    LOCALE_ENUMPROCEX locale, locale_out;
    PTP_TIMER_CALLBACK timer;
    PTP_WORK_CALLBACK job;
    WAITORTIMERCALLBACK waited;
    PFLS_CALLBACK_FUNCTION gone;
    LPTHREAD_START_ROUTINE begins;
    int (*walk)(const CONTEXT *from, const void *to); // how many frames it is to that function, 0 if it isn't there
    volatile LONG *loads;                           // calls of DllMain and of a TLS callback: 0 to 3 and 4 to 7, by the reason
    // Numbers.
    int (*rounding)(const Side *other, int *line);
    double (*third)(void);
    double (*tiny)(void);
};
extern const Side mine;
int throws_through(int from);

// What each of the two says of itself.
void wrong(const char *what, int line, long long got, long long want);
extern int failures;
#define CHECK(what, ok) do { if (!(ok)) wrong(what, __LINE__, 0, 1); } while (0)
#define SAME(what, got, want) do { long long g_ = (long long)(got), w_ = (long long)(want); if (g_ != w_) wrong(what, __LINE__, g_, w_); } while (0)
#ifdef __cplusplus
}
#endif
