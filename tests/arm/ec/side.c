// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// One side of quick.c: what a kind of code does with the functions of signatures/guest.s that have quick versions. See quick.h.
#include "quick.h"
#include <errno.h>
#include <math.h>

#ifdef __arm64ec__
#define EC 1
#else
#define EC 0
#endif
#define NOINLINE __attribute__((noinline))
extern IMAGE_DOS_HEADER __ImageBase;
int failures;
void wrong(const char *what, int line, long long got, long long want) {
    if (++failures <= 40) printf("wrong: %s, line %d: %#llx and not %#llx, last error %lu\n", what, line, got, want, GetLastError());
}

// ---- What the answers need.
static Answers *answers_now; static int at, showing; static const char *the_way; static const char *const names[]; static const Side *other; static HMODULE current;
static void note(ULONG64 v) { ULONG64 *h = &answers_now->hash[at]; *h = (*h ^ v) * 0x100000001B3ull; *h ^= *h >> 29; answers_now->asked[at]++; }
static void is_(ULONG64 got, ULONG64 want, int line) {
    note(got == want ? 1 : got);
    if (got == want) return;
    if (++answers_now->bad <= 12 && showing) printf("wrong: %s by %s code, %s, answers.h:%d: %#llx and not %#llx\n", names[at], EC ? "ARM64EC" : "x86-64", the_way, line, got, want);
}
#define is(got, want) is_((ULONG64)(got), (ULONG64)(want), __LINE__)
#define say(what) note((ULONG64)(what))
// A function that has nothing to say of an error leaves the last one alone.
#define KEPT 0x77
#define kept() is(GetLastError(), KEPT)
static HMODULE own_base(void) { return (HMODULE)&__ImageBase; }
static int *error_now(void) { int *(*f)(void) = (int *(*)(void))(void *)GetProcAddress(current, "_errno"); return f ? f() : 0; }
static void set_errno(int n) { DWORD e = GetLastError(); int *p = error_now(); if (p) *p = n; SetLastError(e); }
static void is_errno_(int want, int line) { DWORD e = GetLastError(); int *p = error_now(); SetLastError(e); if (p) is_(*p, want, line); }
#define is_errno(want) is_errno_(want, __LINE__)
static void ignores(const wchar_t *a, const wchar_t *b, const wchar_t *c, unsigned d, uintptr_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static int handled(void) { void *(*f)(void *) = (void *(*)(void *))(void *)GetProcAddress(current, "_set_invalid_parameter_handler"); if (f) f((void *)ignores); return f != 0; }

static unsigned seed = 1;
static unsigned random_(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
#define random random_
static void fill(void *p, unsigned char c, size_t n) { for (unsigned char *q = p; n; n--) *q++ = c; }
static int all_are(const void *p, unsigned char c, size_t n) { for (const unsigned char *q = p; n; n--) if (*q++ != c) return 0; return 1; }
static void copy(unsigned char *to, const unsigned char *from, size_t n) { for (size_t i = 0; i < n; i++) to[i] = from[i]; }
static void numbers(unsigned char *p, size_t n) { for (size_t i = 0; i < n; i++) p[i] = (unsigned char)(i * 7 + 1); }
static int numbered(const unsigned char *p, size_t n) { for (size_t i = 0; i < n; i++) if (p[i] != (unsigned char)(i * 7 + 1)) return 0; return 1; }

#define SLOTS_USED 80
static DWORD slots[SLOTS_USED], fibers[SLOTS_USED];
#define HEAPS 5
#define FIXED 3
static HANDLE heaps[HEAPS], manual, automatic, semaphore, mutex;
// Locks as they should lie, and across 16 bytes, as a program with packed structures has them.
static char room_sections[2][160] __attribute__((aligned(16))), room_slims[2][64] __attribute__((aligned(16)));
static CRITICAL_SECTION *places[2]; static SRWLOCK *slims[2];

// Another thread, which tries and holds sections.
static HANDLE ask, answer; static volatile int question; static CRITICAL_SECTION *volatile asked_of; static volatile int replied;
static DWORD WINAPI there(void *p) {
    (void)p;
    for (;;) {
        WaitForSingleObject(ask, INFINITE);
        if (question == 0) { replied = !TryEnterCriticalSection(asked_of); if (!replied) LeaveCriticalSection(asked_of); }
        if (question == 1) EnterCriticalSection(asked_of);
        if (question == 2) LeaveCriticalSection(asked_of);
        SetEvent(answer);
    }
}
static int ask_there(int what, CRITICAL_SECTION *s) { DWORD e = GetLastError(); question = what; asked_of = s; SetEvent(ask); WaitForSingleObject(answer, INFINITE); SetLastError(e); return replied; }
#define taken(s) ask_there(0, s)
#define hold_there(on, s) ask_there(on ? 1 : 2, s)

// A thread that sleeps until this function wakes it: 1 if it did.
static struct { volatile LONG sleeps, word; SRWLOCK lock; CONDITION_VARIABLE is; int address; } sleep_;
static DWORD WINAPI sleeper(void *p) {
    (void)p; LONG old = 0; BOOL ok = TRUE;
    if (sleep_.address) { sleep_.sleeps = 1; while (ok && !sleep_.word) ok = WaitOnAddress(&sleep_.word, &old, 4, 5000); return ok; }
    AcquireSRWLockExclusive(&sleep_.lock); sleep_.sleeps = 1;
    while (ok && !sleep_.word) ok = SleepConditionVariableSRW(&sleep_.is, &sleep_.lock, 5000, 0);
    ReleaseSRWLockExclusive(&sleep_.lock);
    return ok;
}
static int woken(void (WINAPI *wakes)(void *), int address) {
    DWORD good = 1;
    for (int i = 0; i < 4 && good; i++) {
        sleep_.sleeps = sleep_.word = 0; sleep_.address = address;
        HANDLE t = CreateThread(0, 0, sleeper, 0, 0, 0);
        while (!sleep_.sleeps) SwitchToThread();
        if (i & 1) Sleep(1);
        if (address) { sleep_.word = 1; wakes((void *)&sleep_.word); }
        else { AcquireSRWLockExclusive(&sleep_.lock); sleep_.word = 1; ReleaseSRWLockExclusive(&sleep_.lock); wakes(&sleep_.is); }
        WaitForSingleObject(t, INFINITE); GetExitCodeThread(t, &good); CloseHandle(t);
    }
    return (int)good;
}
static int onces;
static BOOL CALLBACK once(INIT_ONCE *o, void *p, void **c) { (void)o; onces++; if (c) *c = p; return TRUE; }
static BOOL CALLBACK refuses(INIT_ONCE *o, void *p, void **c) { (void)o; (void)p; (void)c; onces++; return FALSE; }

// Memory that ends where none is: at the end of a page of 4 KB, whose neighbour nobody may touch, and before memory that is only reserved.
#define TEXT_SIZE 1024
#define ROOM 20480
static unsigned char *text_ends[2], *room_ends[2], *end, *here, *a, *b, *room_at, *room_end;
static unsigned char text_was[TEXT_SIZE], room_was[ROOM], beside[TEXT_SIZE + 64];
static const char letters[] = { 'a', 'A', 'b', 'z', 'Z', '@', '[', '`', '{', ' ', '0', 0x7F, 'k', 'K', (char)0x80, (char)0xE1, (char)0xC1, (char)0xFF };
#define ROUNDS for (int r = 0; r < 120; r++)
#define ASCII 0x10000
static void text(int r, int unit) {
    int most = r & ASCII ? 14 : sizeof letters; r &= ~ASCII;
    int zeros = 3 + r % 7 * 40;
    end = text_ends[r & 1];
    for (unsigned char *p = end - TEXT_SIZE; p < end; p += unit) {
        unsigned v = random(); unsigned c = v % zeros ? (unsigned char)letters[(v >> 12) % most] : 0;
        if (unit == 1) *p = (unsigned char)c; else *(wchar_t *)p = (wchar_t)((v >> 20) % 9 || most == 14 ? c : c | 0x100);
    }
    for (int i = 1; i <= unit; i++) end[-i] = 0;
    a = end - unit * (1 + random() % 200); b = end - unit * (1 + random() % 200);
    // Often the second is the first one again, but for a letter.
    if (r % 3) {
        size_t n = 0; while (unit == 1 ? a[n] : ((wchar_t *)a)[n]) n++;
        if (n > 200) { a += (n - 200) * unit; n = 200; }
        b = a - (n + 1 + random() % 9) * unit; copy(b, a, (n + 1) * unit);
        if (n && r % 3 == 1) b[random() % n * unit] ^= 32;
        if (n && r % 6 == 5) b[random() % n * unit] = 0;
        if (r & 4) { unsigned char *t = a; a = b; b = t; }
    }
    here = beside + TEXT_SIZE + random() % 32;
    copy(text_was, end - TEXT_SIZE, TEXT_SIZE);
}
static int same_text(void) { for (int i = 0; i < TEXT_SIZE; i++) if (end[i - TEXT_SIZE] != text_was[i]) return 0; return 1; }
static unsigned unit_at(const unsigned char *p, size_t i, int unit) { return unit == 1 ? p[i] : ((const wchar_t *)p)[i]; }
static size_t length_of(const unsigned char *p, int unit) { size_t n = 0; while (unit_at(p, n, unit)) n++; return n; }
static int sign(int n) { return n < 0 ? -1 : n > 0; }
static int order_of(const unsigned char *p, const unsigned char *q, int unit, int same, size_t most) {
    for (size_t i = 0; i < most; i++) {
        unsigned x = unit_at(p, i, unit), y = unit_at(q, i, unit);
        if (same) { if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; }
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}
static ULONG64 where(const void *p) { return p ? (ULONG64)((const unsigned char *)p - (end - TEXT_SIZE)) : (ULONG64)-1; }
static const void *place_of(const unsigned char *p, int c, int unit, int last) {
    const void *found = 0; unsigned want = unit == 1 ? (unsigned char)c : (wchar_t)c;
    for (size_t i = 0;; i++) { unsigned x = unit_at(p, i, unit); if (x == want) { found = p + i * unit; if (!last) return found; } if (!x) return found; }
}
static const void *part_of(const unsigned char *p, const void *some, int unit) {
    for (size_t i = 0;; i++) {
        size_t k = 0; while (unit_at(some, k, unit) && unit_at(some, k, unit) == unit_at(p, i + k, unit)) k++;
        if (!unit_at(some, k, unit)) return p + i * unit;
        if (!unit_at(p, i, unit)) return 0;
    }
}
static size_t sizes_of(int r) { static const short more[] = { 71, 80, 95, 96, 97, 111, 112, 127, 128, 129, 143, 160, 191, 192, 193, 255, 256, 300, 511, 513 }; return r < 71 ? (size_t)r : (size_t)more[(r - 71) % 20]; }
static void keep_room(void) { copy(room_was, room_at, room_end - room_at); }
static unsigned char *room(int r, size_t n) {
    room_end = room_ends[r & 1];
    unsigned char *p = room_end - n - (r & 4 ? random() % 64 : 0);
    room_at = p - 64;
    for (unsigned char *q = room_at; q < room_end; q++) *q = (unsigned char)(random() | 1);
    keep_room();
    return p;
}
static void expect_copy(const unsigned char *to, const unsigned char *from, size_t n) { for (size_t i = 0; i < n; i++) room_was[to - room_at + i] = from[i]; }
static void expect_fill(const unsigned char *to, unsigned char c, size_t n) { for (size_t i = 0; i < n; i++) room_was[to - room_at + i] = c; }
#define expect_more expect_fill
static void expect_flip(const unsigned char *p) { room_was[p - room_at] ^= 32; }
static int as_expected(void) { for (unsigned char *q = room_at; q < room_end; q++) if (*q != room_was[q - room_at]) return 0; return 1; }

#define SIGN 0x8000000000000000ull
#define REALS 200
static const ULONG64 reals[] = { 0, 1, 0xFFFFFFFFFFFFF, 0x10000000000000, 0x3FDFFFFFFFFFFFFF, 0x3FE0000000000000, 0x3FE0000000000001, 0x3FEFFFFFFFFFFFFF, 0x3FF0000000000000, 0x3FF0000000000001, 0x3FF8000000000000,
    0x4000000000000000, 0x4004000000000000, 0x400C000000000000, 0x40DFFFFFC0000000, 0x41DFFFFFFFC00000, 0x41E0000000000000, 0x432FFFFFFFFFFFFF, 0x4330000000000000, 0x4330000000000001, 0x4340000000000000, 0x43E0000000000000, 0x7FEFFFFFFFFFFFFF,
    0x7FF0000000000000, 0x7FF8000000000000, 0x7FF8000000001234, 0x7FF0000000000001, 0x7FF4000000000000 };
static const DWORD smalls[] = { 0, 1, 0x7FFFFF, 0x800000, 0x3EFFFFFF, 0x3F000000, 0x3F000001, 0x3F7FFFFF, 0x3F800000, 0x3F800001, 0x3FC00000, 0x40000000, 0x40200000, 0x40600000, 0x4AFFFFFF, 0x4B000000, 0x4B000001, 0x4AFFFFFE,
    0x4EFFFFFF, 0x4F000000, 0x5F000000, 0x7F7FFFFF, 0x7F800000, 0x7FC00000, 0x7FC01234, 0x7F800001, 0x7FA00000 };
static double from_bits(ULONG64 u) { double d; __builtin_memcpy(&d, &u, 8); return d; }
static float from_small(DWORD u) { float d; __builtin_memcpy(&d, &u, 4); return d; }
static ULONG64 bits(double d) { ULONG64 u; __builtin_memcpy(&u, &d, 8); return u; }
static DWORD small_bits(float d) { DWORD u; __builtin_memcpy(&u, &d, 4); return u; }
static ULONG64 mixed(int i) { ULONG64 v = (ULONG64)i * 0x9E3779B97F4A7C15ull; v ^= v >> 31; v *= 0xBF58476D1CE4E5B9ull; return v ^ v >> 27; }
// Beside those of the table: any bits, and numbers near one.
static double real(int i) { int n = sizeof reals / sizeof *reals; if (i < 2 * n) return from_bits(reals[i / 2] | (i & 1 ? SIGN : 0)); ULONG64 v = mixed(i); return from_bits(i & 1 ? v : (v & 0x800FFFFFFFFFFFFF) | (ULONG64)(1020 + v % 55) << 52); }
static float small(int i) { int n = sizeof smalls / sizeof *smalls; if (i < 2 * n) return from_small(smalls[i / 2] | (i & 1 ? 0x80000000 : 0)); DWORD v = (DWORD)mixed(i); return from_small(i & 1 ? v : (v & 0x807FFFFF) | (124 + v % 27) << 23); }
static int is_nan(ULONG64 u) { return (u & ~SIGN) > 0x7FF0000000000000; }
static int is_infinite(ULONG64 u) { return (u & ~SIGN) == 0x7FF0000000000000; }
static int small_nan(DWORD u) { return (u & 0x7FFFFFFF) > 0x7F800000; }
static int small_infinite(DWORD u) { return (u & 0x7FFFFFFF) == 0x7F800000; }
static double whole(double x, int kind) {
    ULONG64 u = bits(x);
    if ((u & ~SIGN) >= 0x4330000000000000) return x;
    double t = (double)(long long)x;
    if (kind == -1 && t > x) t -= 1;
    if (kind == 1 && t < x) t += 1;
    if (kind == 2) { double d = x - t; if (d >= 0.5) t += 1; if (d <= -0.5) t -= 1; }
    return from_bits(bits(t) | (u & SIGN));
}
static int close_to(double x, double y) { double d = x - y; if (d < 0) d = -d; return d <= y * 5e-16; }
static int kind_of(ULONG64 u) { u &= ~SIGN; return !u ? 0 : u < 0x10000000000000 ? -2 : u < 0x7FF0000000000000 ? -1 : u == 0x7FF0000000000000 ? 1 : 2; }
static int small_kind(DWORD u) { u &= 0x7FFFFFFF; return !u ? 0 : u < 0x800000 ? -2 : u < 0x7F800000 ? -1 : u == 0x7F800000 ? 1 : 2; }
static int class_of(ULONG64 u) {
    int minus = (int)(u >> 63);
    switch (kind_of(u)) {
        case 0: return minus ? _FPCLASS_NZ : _FPCLASS_PZ;
        case -2: return minus ? _FPCLASS_ND : _FPCLASS_PD;
        case -1: return minus ? _FPCLASS_NN : _FPCLASS_PN;
        case 1: return minus ? _FPCLASS_NINF : _FPCLASS_PINF;
        default: return u & 0x8000000000000 ? _FPCLASS_QNAN : _FPCLASS_SNAN;
    }
}
static LONG64 digest(const unsigned char *p, size_t n) { ULONG64 h = 7; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull; return (LONG64)(h >> 8); }
static int __cdecl compare(const void *x, const void *y) { int p = *(const int *)x, q = *(const int *)y; return p < q ? -1 : p > q; }
static int __cdecl compare_with(void *c, const void *x, const void *y) { ++*(int *)c; return compare(x, y); }

__declspec(dllimport) void *NTAPI RtlGetCurrentPeb(void); __declspec(dllimport) DWORD NTAPI RtlGetLastWin32Error(void); __declspec(dllimport) void NTAPI RtlSetLastWin32Error(DWORD);
__declspec(dllimport) void *WINAPI TlsGetValue2(DWORD); __declspec(dllimport) void WINAPI QueryInterruptTimePrecise(ULONGLONG *);
__declspec(dllimport) void *NTAPI RtlAllocateHeap(HANDLE, DWORD, SIZE_T); __declspec(dllimport) BOOLEAN NTAPI RtlFreeHeap(HANDLE, DWORD, void *); __declspec(dllimport) void *NTAPI RtlReAllocateHeap(HANDLE, DWORD, void *, SIZE_T);
__declspec(dllimport) SIZE_T NTAPI RtlSizeHeap(HANDLE, DWORD, const void *);
__declspec(dllimport) NTSTATUS NTAPI RtlEnterCriticalSection(CRITICAL_SECTION *); __declspec(dllimport) BOOLEAN NTAPI RtlTryEnterCriticalSection(CRITICAL_SECTION *); __declspec(dllimport) NTSTATUS NTAPI RtlLeaveCriticalSection(CRITICAL_SECTION *);
__declspec(dllimport) void NTAPI RtlAcquireSRWLockExclusive(SRWLOCK *); __declspec(dllimport) void NTAPI RtlAcquireSRWLockShared(SRWLOCK *); __declspec(dllimport) void NTAPI RtlReleaseSRWLockExclusive(SRWLOCK *);
__declspec(dllimport) void NTAPI RtlReleaseSRWLockShared(SRWLOCK *); __declspec(dllimport) BOOLEAN NTAPI RtlTryAcquireSRWLockExclusive(SRWLOCK *); __declspec(dllimport) BOOLEAN NTAPI RtlTryAcquireSRWLockShared(SRWLOCK *);
__declspec(dllimport) void NTAPI RtlWakeConditionVariable(CONDITION_VARIABLE *); __declspec(dllimport) void NTAPI RtlWakeAllConditionVariable(CONDITION_VARIABLE *);
__declspec(dllimport) void NTAPI RtlWakeAddressSingle(void *); __declspec(dllimport) void NTAPI RtlWakeAddressAll(void *);
__declspec(dllimport) NTSTATUS NTAPI RtlRunOnceExecuteOnce(INIT_ONCE *, PINIT_ONCE_FN, void *, void **);
__declspec(dllimport) void *WINAPI FlsGetValue2(DWORD); __declspec(dllimport) void *NTAPI RtlEncodePointer(void *); __declspec(dllimport) void *NTAPI RtlDecodePointer(void *);
__declspec(dllimport) NTSTATUS NTAPI RtlWaitOnAddress(const volatile void *, const void *, SIZE_T, const LARGE_INTEGER *);
static const UINT pages[] = { CP_ACP, CP_UTF8, 1252, CP_OEMCP };
short _dclass(double); short _ldclass(double); short _fdclass(float); int _dsign(double); int _ldsign(double); int _fdsign(float);

#define T(type, name, args) typedef type (*name##_t) args; NOINLINE static void name##_via(name##_t way_)
#define F(name) way_
#include "answers.h"
#undef T
#undef F
#undef LENGTH
#undef COMPARED
#undef COUNTED
#undef FOUND
#undef WITHIN
#undef COPIES
#undef MOVES
#undef NOTHING
#undef CHECKED
#undef TEXT_COPY
#undef TEXT_ADDED
#undef TEXT_SOME
#undef CASES
#undef KIND
#undef UP
#undef LOW
#undef NUMBER
#undef KINDS
#undef CHANGED
#undef DOUBLES
#undef FLOATS
#undef WHOLES
#undef CLASSES
#define T(type, name, args) NOINLINE static void name##_direct(void)
#define F(name) name
#include "answers.h"

// Each function with a quick version. run.sh compares this list with signatures/guest.s.
#define NAMES \
    X(RtlCaptureContext) X(GetCurrentThreadId) X(GetCurrentProcessId) X(GetCurrentProcess) X(GetCurrentThread) X(GetProcessHeap) X(RtlGetCurrentPeb) X(GetLastError) X(RtlGetLastWin32Error) \
    X(SetLastError) X(RtlSetLastWin32Error) X(TlsGetValue) X(TlsGetValue2) X(TlsSetValue) X(QueryPerformanceCounter) X(QueryInterruptTimePrecise) X(QueryPerformanceFrequency) X(GetTickCount) X(GetTickCount64) \
    X(RtlAllocateHeap) X(RtlFreeHeap) X(RtlReAllocateHeap) X(RtlSizeHeap) X(malloc) X(free) X(realloc) X(SetEvent) X(ResetEvent) X(ReleaseSemaphore) X(WaitForSingleObject) X(ReleaseMutex) \
    X(RtlEnterCriticalSection) X(RtlTryEnterCriticalSection) X(RtlLeaveCriticalSection) X(RtlAcquireSRWLockExclusive) X(RtlTryAcquireSRWLockExclusive) X(RtlReleaseSRWLockExclusive) \
    X(RtlAcquireSRWLockShared) X(RtlTryAcquireSRWLockShared) X(RtlReleaseSRWLockShared) X(RtlWakeConditionVariable) X(RtlWakeAllConditionVariable) X(WakeByAddressSingle) X(WakeByAddressAll) \
    X(RtlWakeAddressSingle) X(RtlWakeAddressAll) X(InitOnceExecuteOnce) X(RtlRunOnceExecuteOnce) X(strlen) X(wcslen) X(strcmp) X(wcscmp) X(_stricmp) X(_wcsicmp) X(strncmp) X(wcsncmp) X(_strnicmp) X(_wcsnicmp) \
    X(strchr) X(wcschr) X(strrchr) X(wcsrchr) X(strstr) X(wcsstr) X(memchr) X(memcmp) X(memcpy) X(memmove) X(RtlCopyMemory) X(RtlMoveMemory) X(memcpy_s) X(memmove_s) X(memset) X(RtlFillMemory) X(RtlZeroMemory) \
    X(strcpy) X(wcscpy) X(strcat) X(wcscat) X(strncpy) X(wcsncpy) X(_strlwr) X(_strupr) X(_wcslwr) X(_wcsupr) \
    X(isupper) X(iswupper) X(islower) X(iswlower) X(isdigit) X(iswdigit) X(isalpha) X(iswalpha) X(isalnum) X(iswalnum) X(isxdigit) X(iswxdigit) X(isspace) X(iswspace) X(iscntrl) X(iswcntrl) \
    X(isgraph) X(iswgraph) X(isprint) X(iswprint) X(ispunct) X(iswpunct) X(tolower) X(toupper) X(towlower) X(towupper) \
    X(floor) X(floorf) X(ceil) X(ceilf) X(trunc) X(truncf) X(round) X(roundf) X(modf) X(modff) X(fabs) X(fabsf) X(sqrt) X(sqrtf) X(_finite) X(_isnan) X(_finitef) X(_isnanf) X(_fpclass) \
    X(_dclass) X(_ldclass) X(_fdclass) X(_dsign) X(_ldsign) X(_fdsign) X(qsort) X(qsort_s) X(bsearch) X(bsearch_s) \
    X(FlsGetValue) X(FlsGetValue2) X(FlsSetValue) X(_errno) X(IsDebuggerPresent) X(GetACP) X(GetOEMCP) X(GetModuleHandleW) X(GetModuleHandleA) X(GetActiveProcessorCount) X(IsProcessorFeaturePresent) \
    X(RtlEncodePointer) X(RtlDecodePointer) X(GetSystemTimeAsFileTime) X(GetSystemTimePreciseAsFileTime) X(WaitOnAddress) X(RtlWaitOnAddress) X(GetEnvironmentVariableW) X(GetEnvironmentVariableA) \
    X(MultiByteToWideChar) X(WideCharToMultiByte)
#define X(name) #name,
static const char *const names[] = { NAMES 0 };
#undef X
static void *addresses[MOST];
static unsigned char *before_nothing(int kind) {
    DWORD old;
    if (kind) { unsigned char *p = VirtualAlloc(0, 0x40000, MEM_RESERVE, PAGE_READWRITE); VirtualAlloc(p, 0x10000, MEM_COMMIT, PAGE_READWRITE); return p + 0x10000; }
    unsigned char *p = VirtualAlloc(0, 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    VirtualProtect(p + 0x9000, 0x1000, PAGE_NOACCESS, &old);
    return p + 0x9000;
}
static void prepare(void) {
    if (manual) return;
    manual = CreateEventW(0, TRUE, FALSE, 0); automatic = CreateEventW(0, FALSE, FALSE, 0); semaphore = CreateSemaphoreW(0, 0, 3, 0); mutex = CreateMutexW(0, FALSE, 0);
    ask = CreateEventW(0, FALSE, FALSE, 0); answer = CreateEventW(0, FALSE, FALSE, 0); CloseHandle(CreateThread(0, 0, there, 0, 0, 0));
    for (int i = 0; i < SLOTS_USED; i++) { slots[i] = TlsAlloc(); fibers[i] = FlsAlloc(0); }
    heaps[0] = HeapCreate(0, 0, 0); heaps[1] = HeapCreate(HEAP_NO_SERIALIZE, 0, 0); heaps[2] = HeapCreate(HEAP_GENERATE_EXCEPTIONS, 0x10000, 0); heaps[FIXED] = HeapCreate(0, 0x1000, 0x200000); heaps[4] = GetProcessHeap();
    places[0] = (void *)room_sections[0]; places[1] = (void *)(room_sections[1] + 6); slims[0] = (void *)room_slims[0]; slims[1] = (void *)(room_slims[1] + 12);
    for (int i = 0; i < 2; i++) { InitializeCriticalSection(places[i]); InitializeSRWLock(slims[i]); text_ends[i] = before_nothing(i); room_ends[i] = before_nothing(i); }
    int n = 0;
#define X(name) addresses[n++] = (void *)name;
    NAMES
#undef X
}
static void answers(void *const *given, Answers *out, int show, const char *way) {
    prepare();
    memset(out, 0, sizeof *out); answers_now = out; showing = show; the_way = way; at = 0; seed = 12345;
    current = GetModuleHandleA(given && strchr(way, '.') ? way : "ucrtbase.dll");
#define X(name) if (!given || given[at]) { seed = 12345 + at; SetLastError(KEPT); if (given) name##_via((name##_t)given[at]); else name##_direct(); } at++;
    NAMES
#undef X
}

// ---- Threads of both kinds at the same objects.
static void bad_at(Shared *s, int line) { InterlockedIncrement(&s->wrong); InterlockedCompareExchange(&s->line, line, 0); }
#define GOOD(s, ok) do { if (!(ok)) bad_at(s, __LINE__); } while (0)
static void hold(Shared *s, int most, int n) {
    GOOD(s, InterlockedIncrement(&s->inside) <= most);
    if (most == 1) { LONG64 v = s->plain; for (volatile int i = 0; i < n; i++) { } s->plain = v + 1; s->twin++; } else { for (volatile int i = 0; i < n; i++) { } InterlockedIncrement64(&s->plain); }
    InterlockedDecrement(&s->inside);
}
static BOOL CALLBACK begin(INIT_ONCE *o, void *p, void **c) { Shared *s = p; LONG64 i = o - s->once; InterlockedIncrement(&s->began[i]); if (i % 5 == 0) SwitchToThread(); if (i % 50 == 0) Sleep(1); *c = (void *)((i + 1) * 16); return TRUE; }
typedef struct { SIZE_T size; DWORD mark, by; unsigned char rest[]; } Block;
static Block *block_new(Shared *s, unsigned v) { SIZE_T n = v >> 9 & 15 ? v % 900 : v % 9000; Block *p = s->job == HEAP ? HeapAlloc(s->heap, 0, sizeof *p + n) : malloc(sizeof *p + n); if (!p) return 0; p->size = n; p->mark = v; p->by = EC; for (SIZE_T i = 0; i < n; i++) p->rest[i] = (unsigned char)(v + i); return p; }
static int block_good(Shared *s, Block *p) { for (SIZE_T i = 0; i < p->size; i++) if (p->rest[i] != (unsigned char)(p->mark + i)) return 0; return (s->job == HEAP ? HeapSize(s->heap, 0, p) : _msize(p)) == sizeof *p + p->size; }
static void blocks(Shared *s, int me) {
    unsigned v = 77 + me * 1001;
    for (int i = 0; i < s->turns; i++) {
        v ^= v << 13; v ^= v >> 17; v ^= v << 5;
        Block *p = block_new(s, v);
        GOOD(s, p); if (!p) return;
        p = InterlockedExchangePointer(&s->blocks[v >> 5 & 63], p);
        if (!p) continue;
        GOOD(s, block_good(s, p));
        if (v & 0x1000) {
            SIZE_T n = v >> 14 & 1023, was = p->size; Block *q = s->job == HEAP ? HeapReAlloc(s->heap, 0, p, sizeof *p + n) : realloc(p, sizeof *p + n);
            GOOD(s, q); if (!q) return;
            p = q; if (n < was) p->size = n; else for (SIZE_T k = was; k < n; k++) p->rest[k] = (unsigned char)(p->mark + k);
            p->size = n; GOOD(s, block_good(s, p));
        }
        if (s->job == HEAP) GOOD(s, HeapFree(s->heap, 0, p)); else free(p);
    }
}
static LONG64 one(int what, DWORD x, LONG64 y) {
    switch (what) {
        case ONE_SLOT: return TlsSetValue(x, (void *)y);
        case ONE_SLOT_IS: return (LONG64)TlsGetValue(x);
        case ONE_ERROR: SetLastError(x); return 0;
        case ONE_ERROR_IS: return GetLastError();
        case ONE_ALLOCATE: return (LONG64)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, x);
        case ONE_FREE: return HeapFree(GetProcessHeap(), 0, (void *)y);
        case ONE_SIZE: return (LONG64)HeapSize(GetProcessHeap(), 0, (void *)y);
        case ONE_RESIZE: return (LONG64)HeapReAlloc(GetProcessHeap(), 0, (void *)y, x);
        default: return EC;
    }
}
static unsigned __stdcall work(void *p) {
    Worker *w = p; Shared *s = w->shared; const Side *o = w->other; int me = w->me;
    WaitForSingleObject(s->go, INFINITE);
    for (int i = 0; i < s->turns; i++) switch (s->job) {
        case SECTION:
            if (i % 7 == 0) { while (!TryEnterCriticalSection(s->section)) SwitchToThread(); } else EnterCriticalSection(s->section);
            EnterCriticalSection(s->section); hold(s, 1, i % 50 ? 5 : 2000); if (i % 900 == 0 && !me) Sleep(1);
            LeaveCriticalSection(s->section); GOOD(s, (DWORD)(ULONG_PTR)s->section->OwningThread == GetCurrentThreadId() && s->section->RecursionCount == 1); LeaveCriticalSection(s->section);
            break;
        case SLIM:
            if ((i + me) % 3) {
                if (i % 5 == 0) { while (!TryAcquireSRWLockShared(s->lock)) SwitchToThread(); } else AcquireSRWLockShared(s->lock);
                InterlockedIncrement(&s->readers); GOOD(s, !s->inside && s->plain == s->twin); InterlockedDecrement(&s->readers);
                ReleaseSRWLockShared(s->lock);
            } else {
                if (i % 5 == 0) { while (!TryAcquireSRWLockExclusive(s->lock)) SwitchToThread(); } else AcquireSRWLockExclusive(s->lock);
                GOOD(s, !s->readers); hold(s, 1, i % 50 ? 5 : 2000);
                ReleaseSRWLockExclusive(s->lock);
            }
            break;
        case BUFFER: case BUFFER_SLIM: {
            int section = s->job == BUFFER;
            if (i >= s->turns / 4) break;
            if (section) EnterCriticalSection(s->section); else AcquireSRWLockExclusive(s->lock);
            CONDITION_VARIABLE *mine_ = me & 2 ? &s->emptied : &s->filled, *theirs = me & 2 ? &s->filled : &s->emptied;
            while (me & 2 ? s->queue == 4 : !s->queue) { BOOL ok = section ? SleepConditionVariableCS(mine_, s->section, 20000) : SleepConditionVariableSRW(mine_, s->lock, 20000, 0); GOOD(s, ok); if (!ok) break; }
            hold(s, 1, 0);
            if (me & 2) { s->queue++; s->produced++; } else { s->queue--; s->consumed++; }
            if (section) LeaveCriticalSection(s->section); else ReleaseSRWLockExclusive(s->lock);
            if (i & 1) WakeConditionVariable(theirs); else WakeAllConditionVariable(theirs);
            break; }
        case EVENT: { DWORD r = i % 3 ? WaitForSingleObject(s->event, 20000) : WaitForMultipleObjects(1, &s->event, i & 1, 20000); GOOD(s, r == WAIT_OBJECT_0); hold(s, 1, 5); GOOD(s, SetEvent(s->event)); break; }
        case SEMAPHORE: GOOD(s, WaitForSingleObject(s->semaphore, 20000) == WAIT_OBJECT_0); hold(s, 2, 5); GOOD(s, ReleaseSemaphore(s->semaphore, 1, 0)); break;
        case MUTEX: for (int k = 0; k < 2; k++) GOOD(s, WaitForSingleObject(s->mutex, 20000) == WAIT_OBJECT_0); hold(s, 1, 5); GOOD(s, ReleaseMutex(s->mutex)); GOOD(s, s->inside == 0); GOOD(s, ReleaseMutex(s->mutex)); break;
        case ONCE: { if (i >= ONCES) break; void *c = 0; GOOD(s, InitOnceExecuteOnce(&s->once[i], begin, s, &c)); GOOD(s, c == (void *)(LONG64)((i + 1) * 16) && s->began[i] == 1); break; }
        case HEAP: case C_HEAP: blocks(s, me); return 0;
        case ADDRESS: {
            LONG c = InterlockedCompareExchange(&s->word, 1, 0), two = 2;
            if (c) { if (c != 2) c = InterlockedExchange(&s->word, 2); while (c) { GOOD(s, WaitOnAddress(&s->word, &two, 4, 20000)); c = InterlockedExchange(&s->word, 2); } }
            hold(s, 1, 2);
            if (InterlockedExchange(&s->word, 0) == 2) { if (i % 16) WakeByAddressSingle((void *)&s->word); else WakeByAddressAll((void *)&s->word); }
            break; }
        case PINGPONG: {
            if (me >= 4 || i >= s->turns / 4) return 0;
            HANDLE *e = s->sets + (me & 2);
            if (me & 1) { GOOD(s, WaitForSingleObject(e[1], 20000) == WAIT_OBJECT_0); InterlockedIncrement64(&s->plain); SetEvent(e[0]); }
            else { SetEvent(e[1]); GOOD(s, WaitForSingleObject(e[0], 20000) == WAIT_OBJECT_0); InterlockedIncrement64(&s->twin); }
            break; }
        case SLOTS: {
            DWORD slot = s->slot[(i * 7 + me) % 90]; LONG64 v = (LONG64)i << 32 | (me * 100000 + i);
            one(ONE_SLOT, slot, v); GOOD(s, o->one(ONE_SLOT_IS, slot, 0) == v); o->one(ONE_SLOT, slot, ~v); GOOD(s, one(ONE_SLOT_IS, slot, 0) == ~v);
            one(ONE_ERROR, i, 0); GOOD(s, o->one(ONE_ERROR_IS, 0, 0) == i); o->one(ONE_ERROR, i + 1, 0); GOOD(s, one(ONE_ERROR_IS, 0, 0) == i + 1);
            LONG64 h = one(ONE_ALLOCATE, i % 1100, 0); GOOD(s, h && o->one(ONE_SIZE, 0, h) == i % 1100); h = o->one(ONE_RESIZE, i % 700 + 1, h); GOOD(s, h && one(ONE_SIZE, 0, h) == i % 700 + 1 && (i & 1 ? one(ONE_FREE, 0, h) : o->one(ONE_FREE, 0, h)));
            break; }
    }
    return 0;
}

// ---- Hooks: a call of one function, 1 if it did what it does, 2 if the hook of either side did.
static DWORD process_now; static DWORD hook_slot; static HANDLE hook_event; static char hook_block[64];
static NOINLINE LONG64 call_at(int which, void *f) {
#define P(name) (f ? (__typeof__(&name))f : (__typeof__(&name))name)
#define IS(got, real, hook) do { LONG64 g_ = (LONG64)(got); return g_ == (LONG64)(real) ? 1 : g_ == (LONG64)(hook) ? 2 : 0; } while (0)
    CRITICAL_SECTION s; SRWLOCK l = SRWLOCK_INIT; LARGE_INTEGER n; char some[8] = "abc", to[8]; double x = 2.5; void *p; LONG64 r;
    switch (which) {
        case H_PROCESS: if (f) IS(P(GetCurrentProcessId)(), process_now, 0x5151); IS(GetCurrentProcessId(), process_now, 0x5151);
        case H_THREAD: { DWORD id = ((DWORD *)NtCurrentTeb())[0x48 / 4]; if (f) IS(P(GetCurrentThreadId)(), id, 0x5252); IS(GetCurrentThreadId(), id, 0x5252); }
        case H_COUNTER: n.QuadPart = 0; if (f) P(QueryPerformanceCounter)(&n); else QueryPerformanceCounter(&n); return n.QuadPart == 0x5353 ? 2 : n.QuadPart > 0x10000;
        case H_TICKS: r = f ? P(GetTickCount64)() : GetTickCount64(); return r == 5 ? 2 : r > 5;
        case H_SLOT: TlsSetValue(hook_slot, (void *)99); if (f) IS(P(TlsGetValue)(hook_slot), 99, 0x5555); IS(TlsGetValue(hook_slot), 99, 0x5555);
        case H_ERROR: if (f) P(SetLastError)(98); else SetLastError(98); IS(((DWORD *)NtCurrentTeb())[0x68 / 4], 98, 0x5656);
        case H_ALLOCATE: p = f ? P(HeapAlloc)(GetProcessHeap(), 0, 24) : HeapAlloc(GetProcessHeap(), 0, 24); if (!p) return 0; if (*(LONG64 *)p == 0x5757 ) { *(LONG64 *)p = 0; return 2; } *(LONG64 *)p = 0; return HeapFree(GetProcessHeap(), 0, p);
        case H_FREE: p = HeapAlloc(GetProcessHeap(), 0, 24); r = f ? P(HeapFree)(GetProcessHeap(), 0, p) : HeapFree(GetProcessHeap(), 0, p); return r == 0x58 ? 2 : r != 0;
        case H_ENTER: InitializeCriticalSection(&s); if (f) P(EnterCriticalSection)(&s); else EnterCriticalSection(&s); if (s.SpinCount == 0x59) return 2; r = s.RecursionCount == 1; LeaveCriticalSection(&s); DeleteCriticalSection(&s); return r;
        case H_LEAVE: InitializeCriticalSection(&s); EnterCriticalSection(&s); if (f) P(LeaveCriticalSection)(&s); else LeaveCriticalSection(&s); if (s.SpinCount == 0x5A) return 2; r = s.RecursionCount == 0 && s.LockCount == -1; DeleteCriticalSection(&s); return r;
        case H_EXCLUSIVE: if (f) P(AcquireSRWLockExclusive)(&l); else AcquireSRWLockExclusive(&l); if (l.Ptr == (void *)0x5B00) return 2; r = l.Ptr != 0; ReleaseSRWLockExclusive(&l); return r && !l.Ptr;
        case H_SHARED: if (f) P(AcquireSRWLockShared)(&l); else AcquireSRWLockShared(&l); if (l.Ptr == (void *)0x5C00) return 2; r = l.Ptr != 0; ReleaseSRWLockShared(&l); return r && !l.Ptr;
        case H_WAIT: if (f) IS(P(WaitForSingleObject)(hook_event, 0), 0, 0x5D); IS(WaitForSingleObject(hook_event, 0), 0, 0x5D);
        case H_SET: if (f) IS(P(SetEvent)(hook_event), 1, 0x5E); IS(SetEvent(hook_event), 1, 0x5E);
        case H_LENGTH: if (f) IS(P(strlen)(some), 3, 0x5F); IS(strlen(some), 3, 0x5F);
        case H_UPPER: if (f) IS(P(toupper)('q'), 'Q', 0x60); IS(toupper('q'), 'Q', 0x60);
        case H_COPY: to[0] = 0; if (f) P(memcpy)(to, some, 4); else memcpy(to, some, 4); IS(to[0], 'a', 0x6B);
        case H_COMPARE: if (f) IS(P(memcmp)(some, some, 3), 0, 0x62); IS(memcmp(some, some, 3), 0, 0x62);
        case H_FLOOR: if (f) x = P(floor)(x); else x = floor(x); return x == 2 ? 1 : x == 2.75 ? 2 : 0;
        case H_FIRST: if (f) IS(P(strchr)(some, 'b') - some, 1, 2); IS(strchr(some, 'b') - some, 1, 2);
        case H_WIDE: if (f) IS(P(wcslen)(L"four"), 4, 0x64); IS(wcslen(L"four"), 4, 0x64);
    }
    return -1;
}
static LONG64 call(int which) { return call_at(which, 0); }
static DWORD WINAPI on_process(void) { return 0x5151; }
static DWORD WINAPI on_thread(void) { return 0x5252; }
static BOOL WINAPI on_counter(LARGE_INTEGER *p) { p->QuadPart = 0x5353; return TRUE; }
static ULONGLONG WINAPI on_ticks(void) { return 5; }
static void *WINAPI on_slot(DWORD n) { (void)n; return (void *)0x5555; }
static void WINAPI on_error(DWORD n) { (void)n; ((volatile DWORD *)NtCurrentTeb())[0x68 / 4] = 0x5656; }
static void *WINAPI on_allocate(HANDLE h, DWORD f, SIZE_T n) { (void)h; (void)f; (void)n; *(LONG64 *)hook_block = 0x5757; return hook_block; }
static BOOL WINAPI on_free(HANDLE h, DWORD f, void *p) { (void)h; (void)f; (void)p; return 0x58; }
static void WINAPI on_enter(CRITICAL_SECTION *s) { s->SpinCount = 0x59; }
static void WINAPI on_leave(CRITICAL_SECTION *s) { s->SpinCount = 0x5A; }
static void WINAPI on_exclusive(SRWLOCK *l) { l->Ptr = (void *)0x5B00; }
static void WINAPI on_shared(SRWLOCK *l) { l->Ptr = (void *)0x5C00; }
static DWORD WINAPI on_wait(HANDLE h, DWORD ms) { (void)h; (void)ms; return 0x5D; }
static BOOL WINAPI on_set(HANDLE h) { (void)h; return 0x5E; }
static size_t on_length(const char *p) { (void)p; return 0x5F; }
static int on_upper(int c) { (void)c; return 0x60; }
static void *on_copy(void *to, const void *from, size_t n) { (void)from; (void)n; *(volatile char *)to = 0x6B; return to; }
static int on_compare(const void *x, const void *y, size_t n) { (void)x; (void)y; (void)n; return 0x62; }
static double on_floor(double x) { return x + 0.25; }
static char *on_first(const char *p, int c) { (void)c; return (char *)p + 2; }
static size_t on_wide(const wchar_t *p) { (void)p; return 0x64; }
static void *const replaced[HOOKED] = { (void *)on_process, (void *)on_thread, (void *)on_counter, (void *)on_ticks, (void *)on_slot, (void *)on_error, (void *)on_allocate, (void *)on_free, (void *)on_enter, (void *)on_leave,
    (void *)on_exclusive, (void *)on_shared, (void *)on_wait, (void *)on_set, (void *)on_length, (void *)on_upper, (void *)on_copy, (void *)on_compare, (void *)on_floor, (void *)on_first, (void *)on_wide };
static unsigned __stdcall watch(void *p) {
    Runner *r = p; ULONG_PTR low, high; GetCurrentThreadStackLimits(&low, &high); r->low = low; r->high = high; r->id = GetCurrentThreadId(); while (!r->ready) SwitchToThread(); r->jobs = 1;
    while (!r->stop) { LONG before = r->ready; LONG64 v = call(r->which); if (before == r->ready && v != before) r->bad++; r->rounds++; }
    return 0;
}

// ---- Exceptions.
static Seen *seen_now; static void **mend_now;
// Whether that is in this function, whose first instruction its entry for unwinding names.
static int in_code(ULONG64 at, const void *f) {
    ULONG64 base = 0, other_ = 0; PRUNTIME_FUNCTION e = RtlLookupFunctionEntry(at, &base, 0), g = RtlLookupFunctionEntry((ULONG64)f, &other_, 0);
    return e && g && base == other_ && e->BeginAddress == g->BeginAddress;
}
static NOINLINE int inner(int which, void *bad, Seen *seen);
// The frames from a CONTEXT on, with the functions that a program has for that. A leaf of x86-64 code has its return address on the stack, one of ARM64EC code in x30,
// and so have the helpers that the loader gives such code, which are in no module.
static int walk(const CONTEXT *from, const void *to) {
    CONTEXT c = *from;
    for (int i = 0; i < 60 && c.Rip; i++) {
        ULONG64 base = 0, frame = 0; void *data = 0;
        if (i && in_code(c.Rip, to)) return i;
        PRUNTIME_FUNCTION e = RtlLookupFunctionEntry(c.Rip, &base, 0);
        if (e) RtlVirtualUnwind(0, base, c.Rip, e, &c, &data, &frame, 0);
        else if (RtlIsEcCode(c.Rip) || !RtlPcToFileHeader((void *)c.Rip, &data)) { ULONG64 to_ = c.FltSave.FloatRegisters[0].Low; if (to_ == c.Rip) return 0; c.Rip = to_; }
        else { if (c.Rsp & 7 || c.Rsp < 0x10000) return 0; c.Rip = *(ULONG64 *)c.Rsp; c.Rsp += 8; }
    }
    return 0;
}
static LONG NTAPI vectored(EXCEPTION_POINTERS *p) {
    Seen *s = seen_now; EXCEPTION_RECORD *r = p->ExceptionRecord; CONTEXT *c = p->ContextRecord;
    if (!s || r->ExceptionCode != STATUS_ACCESS_VIOLATION || s->vectored) return EXCEPTION_CONTINUE_SEARCH;
    s->vectored = ++s->steps; s->code = r->ExceptionCode; s->count = r->NumberParameters; s->flags = r->ExceptionFlags; s->thread = GetCurrentThreadId();
    s->kind = r->ExceptionInformation[0]; s->at = r->ExceptionInformation[1]; s->rip = c->Rip; s->rsp = c->Rsp; s->address = (ULONG64)r->ExceptionAddress;
    if (mend_now) { DWORD old; return VirtualProtect(*mend_now, 0x1000, PAGE_READWRITE, &old) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH; }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void look(Seen *seen, void **mend) { seen_now = seen; mend_now = mend; }
static int filter(EXCEPTION_POINTERS *p, const Side *o, Seen *s) {
    void *frames[60]; int n = RtlCaptureStackBackTrace(0, 60, frames, 0);
    for (int i = 0; i < n; i++) if (in_code((ULONG64)frames[i], (void *)o->inner)) s->found = 1;
    s->walked = walk(p->ContextRecord, (void *)o->inner) != 0;
    s->filtered = ++s->steps;
    if (s->rip != p->ContextRecord->Rip || s->rsp != p->ContextRecord->Rsp || s->code != p->ExceptionRecord->ExceptionCode) s->filtered = -1;
    return EXCEPTION_EXECUTE_HANDLER;
}
static NOINLINE int call_bad(int which, void *bad) {
    static char some[64] = "some text", other[64]; CRITICAL_SECTION *s = bad; double d; int key = 1; volatile LONG64 sum = 0;
    switch (which) {
        case F_STRLEN: sum = strlen(bad); break;
        case F_WCSLEN: sum = wcslen(bad); break;
        case F_STRCMP: sum = strcmp(some, bad); break;
        case F_MEMCHR: sum = memchr(bad, 1, 30) != 0; break;
        case F_READ: memcpy(other, bad, 40); break;
        case F_WRITE: memcpy(bad, some, 40); break;
        case F_FILL: memset(bad, 0, 40); break;
        case F_STRCPY: strcpy(bad, some); break;
        case F_ENTER: EnterCriticalSection(s); break;
        case F_TRY: sum = TryEnterCriticalSection(s); break;
        case F_EXCLUSIVE: AcquireSRWLockExclusive(bad); break;
        case F_SHARED: AcquireSRWLockShared(bad); break;
        case F_COUNTER: QueryPerformanceCounter(bad); break;
        case F_MODF: d = modf(2.5, bad); sum = d == 0.5; break;
        case F_ONCE: sum = InitOnceExecuteOnce(bad, once, 0, 0); break;
        case F_SORT: qsort(bad, 9, 4, compare); break;
        case F_SEARCH: sum = bsearch(&key, bad, 9, 4, compare) != 0; break;
    }
    return (int)sum + 1000;
}
static NOINLINE int inner(int which, void *bad, Seen *seen) {
    int r = 0;
    __try { r = call_bad(which, bad); } __finally { seen->finished = ++seen->steps; }
    return r + 1;
}
static NOINLINE int guard(const Side *o, int which, void *bad, Seen *seen) {
    volatile int kept_ = which * 7 + 1; int r;
    __try { r = o->inner(which, bad, seen); } __except (filter(GetExceptionInformation(), o, seen)) { r = -kept_; }
    return r;
}
// Out of a comparison or another callback, by an exception or a longjmp, through the function of Windows that called it and the other side.
static jmp_buf place; static volatile int out_how, out_calls;
static void out(void) { if (++out_calls % 3) return; if (out_how) longjmp(place, 5); ULONG_PTR what[2] = { 11, 22 }; RaiseException(0xE0000077, 0, 2, what); }
static int __cdecl compare_out(const void *x, const void *y) { out(); return compare(x, y); }
static int __cdecl compare_with_out(void *c, const void *x, const void *y) { out(); return compare_with(c, x, y); }
static BOOL CALLBACK once_out(INIT_ONCE *o, void *p, void **c) { (void)o; (void)p; (void)c; out_calls = 2; out(); return TRUE; }
static BOOL CALLBACK locale(LPWSTR name, DWORD flags, LPARAM p) { (void)flags; ++*(int *)p; return name != 0; }
static BOOL CALLBACK locale_out(LPWSTR name, DWORD flags, LPARAM p) { (void)name; (void)flags; ++*(int *)p; out(); return TRUE; }
static NOINLINE int pass(int from, const Side *back, volatile int *finished) {
    int v[30], n = 0, key = 5; for (int i = 0; i < 30; i++) v[i] = from == 1 || from == 3 ? i : i * 7 % 30;
    INIT_ONCE o = INIT_ONCE_STATIC_INIT;
    __try {
        switch (from) {
            case 0: qsort(v, 30, 4, back->compare_out); break;
            case 1: bsearch(&key, v, 30, 4, back->compare_out); break;
            case 2: qsort_s(v, 30, 4, back->compare_with_out, &n); break;
            case 3: bsearch_s(&key, v, 30, 4, back->compare_with_out, &n); break;
            case 4: InitOnceExecuteOnce(&o, back->once_out, 0, 0); break;
            case 5: EnumSystemLocalesEx(back->locale_out, LOCALE_ALL, (LPARAM)&n, 0); break;
        }
        n = 1000;
    } __finally { ++*finished; }
    return n;
}
static int out_filter(EXCEPTION_RECORD *r) { return r->ExceptionCode == 0xE0000077 && r->NumberParameters == 2 && r->ExceptionInformation[1] == 22 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH; }
static NOINLINE int leave_raise(const Side *o, int from, volatile int *finished) { __try { o->pass(from, &mine, finished); } __except (out_filter(GetExceptionInformation()->ExceptionRecord)) { return 5; } return 0; }
static NOINLINE int leave_jump(const Side *o, int from, volatile int *finished) { int r = setjmp(place); if (!r) { o->pass(from, &mine, finished); return 0; } return r; }
static int leave(const Side *o, int how, int from) {
    volatile int finished = 0, good = 0;
    for (volatile int i = 0; i < 40; i++) { out_how = how; out_calls = 0; if ((how ? leave_jump(o, from, &finished) : leave_raise(o, from, &finished)) == 5) good++; }
    return good * 100 + finished;
}

// ---- Threads that are stopped: they do nothing but call, and count what isn't right.
static void begins_(Runner *r) { ULONG_PTR low, high; GetCurrentThreadStackLimits(&low, &high); r->low = low; r->high = high; r->id = GetCurrentThreadId(); r->jobs = 0; InterlockedExchange(&r->ready, 1); }
static unsigned __stdcall run(void *p) {
    Runner *r = p; begins_(r);
    CRITICAL_SECTION s; SRWLOCK l = SRWLOCK_INIT; LARGE_INTEGER last = { { 0 } }, now; DWORD slot = TlsAlloc(), id = r->id; HANDLE e = CreateEventW(0, FALSE, FALSE, 0);
    InitializeCriticalSection(&s);
    char words[48], to[48]; int v[12];
#define RIGHT(ok) do { if (!(ok)) { r->bad++; if (!r->done) r->done = __LINE__; } } while (0)
    for (unsigned i = 0; !r->stop; i++) {
        for (int k = 0; k < 4; k++) {
            RIGHT(GetCurrentThreadId() == id);
            SetLastError(i * 4 + k); RIGHT(GetLastError() == i * 4 + k);
            RIGHT(QueryPerformanceCounter(&now) && now.QuadPart >= last.QuadPart); last = now;
            TlsSetValue(slot, (void *)(ULONG_PTR)(i ^ k)); RIGHT(TlsGetValue(slot) == (void *)(ULONG_PTR)(i ^ k));
            size_t n = (i + k) % 40; memset(words, 'a' + k, n); words[n] = 0; RIGHT(strlen(words) == n);
            memcpy(to, words, n + 1); RIGHT(!memcmp(to, words, n + 1)); RIGHT(floor(n + 0.75) == (double)n); RIGHT(toupper('a' + k) == 'A' + k);
        }
        r->rounds++;
        if (r->which) continue;
        EnterCriticalSection(&s); EnterCriticalSection(&s); RIGHT(s.RecursionCount == 2); LeaveCriticalSection(&s); LeaveCriticalSection(&s); RIGHT(s.LockCount == -1);
        AcquireSRWLockExclusive(&l); RIGHT(!TryAcquireSRWLockShared(&l)); ReleaseSRWLockExclusive(&l); AcquireSRWLockShared(&l); ReleaseSRWLockShared(&l); RIGHT(!l.Ptr);
        unsigned char *h = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, i % 600); RIGHT(h && HeapSize(GetProcessHeap(), 0, h) == i % 600); if (i % 600) { RIGHT(!h[0] && !h[i % 600 - 1]); h[i % 600 - 1] = 1; } RIGHT(HeapFree(GetProcessHeap(), 0, h));
        RIGHT(SetEvent(e) && WaitForSingleObject(e, 0) == 0 && WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
        if (i % 16 == 0) { for (int k = 0; k < 12; k++) v[k] = (int)((i + k * 5) % 12); qsort(v, 12, 4, compare); for (int k = 0; k < 12; k++) RIGHT(v[k] == k); }
        if (i % 64 == 0) SleepEx(0, TRUE);
    }
    while (SleepEx(0, TRUE) == WAIT_IO_COMPLETION) { }
    CloseHandle(e); TlsFree(slot); DeleteCriticalSection(&s);
    return 7;
}
static void NTAPI apc(ULONG_PTR p) { Runner *r = (Runner *)p; if (GetCurrentThreadId() != r->id) r->bad++; r->jobs++; }
static void elsewhere(void) { ExitThread(GetCurrentThreadId() ? 78 : 79); }

// Registers that a function has to give back hold what they should, over a million calls. `step` makes those, from code that uses few registers.
static LARGE_INTEGER step_time; static SRWLOCK step_lock; static char step_text[] = "text";
NOINLINE __attribute__((used)) static void step(unsigned n) {
    switch (n & 7) {
        case 0: GetCurrentThreadId(); break;
        case 1: SetLastError(n); break;
        case 2: QueryPerformanceCounter(&step_time); break;
        case 3: AcquireSRWLockShared(&step_lock); break;
        case 4: ReleaseSRWLockShared(&step_lock); break;
        case 5: strlen(step_text); break;
        case 6: floor(2.5); break;
        case 7: GetTickCount64(); break;
    }
}
// Calls it `n` times and gives how many registers were others at the end, by their bits.
static NOINLINE ULONG64 hold_registers(void (*f)(unsigned), ULONG64 n) {
    ULONG64 in[3] = { (ULONG64)f, n & ~7ull, 0 };
#ifdef __arm64ec__
    register ULONG64 *at_ __asm__("x0") = in;
    __asm__ volatile(
        "stp x29, x30, [sp, #-48]!\n str %0, [sp, #16]\n"
        "ldr x9, [%0, #8]\n str x9, [sp, #24]\n"
        "ldr x16, 9f\n mov x19, x16\n add x20, x16, #1\n add x21, x16, #2\n add x22, x16, #3\n add x25, x16, #4\n add x26, x16, #5\n add x27, x16, #6\n"
        "fmov d8, x19\n fmov d9, x20\n fmov d10, x21\n fmov d11, x22\n fmov d12, x25\n fmov d13, x26\n fmov d14, x27\n fmov d15, x16\n"
        "1: ldr x9, [sp, #24]\n subs x0, x9, #1\n b.lo 2f\n str x0, [sp, #24]\n ldr x9, [sp, #16]\n ldr x9, [x9]\n blr x9\n b 1b\n"
        "9: .quad 0x1111000011110000\n"
        "2: ldr x16, 9b\n mov x9, #0\n"
        "cmp x19, x16\n cinc x9, x9, ne\n add x10, x16, #1\n cmp x20, x10\n cinc x9, x9, ne\n add x10, x16, #2\n cmp x21, x10\n cinc x9, x9, ne\n add x10, x16, #3\n cmp x22, x10\n cinc x9, x9, ne\n"
        "add x10, x16, #4\n cmp x25, x10\n cinc x9, x9, ne\n add x10, x16, #5\n cmp x26, x10\n cinc x9, x9, ne\n add x10, x16, #6\n cmp x27, x10\n cinc x9, x9, ne\n"
        "fmov x11, d8\n cmp x11, x19\n cinc x9, x9, ne\n fmov x11, d9\n cmp x11, x20\n cinc x9, x9, ne\n fmov x11, d10\n cmp x11, x21\n cinc x9, x9, ne\n fmov x11, d11\n cmp x11, x22\n cinc x9, x9, ne\n"
        "fmov x11, d12\n cmp x11, x25\n cinc x9, x9, ne\n fmov x11, d13\n cmp x11, x26\n cinc x9, x9, ne\n fmov x11, d14\n cmp x11, x27\n cinc x9, x9, ne\n fmov x11, d15\n cmp x11, x16\n cinc x9, x9, ne\n"
        "ldr x10, [sp, #16]\n str x9, [x10, #16]\n ldp x29, x30, [sp], #48\n"
        : "+r"(at_) : : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x15", "x16", "x17", "x19", "x20", "x21", "x22", "x25", "x26", "x27", "x30",
        "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "cc", "memory");
#else
    ULONG64 *at_ = in;
    // Of the vector registers x86-64 code has all 128 bits given back, from xmm6 on.
    __asm__ volatile(
        "pushq %%rbp\n pushq %%rax\n subq $48, %%rsp\n movq 8(%%rax), %%rcx\n movq %%rcx, 32(%%rsp)\n"
        "movabsq $0x1111000011110000, %%rbx\n leaq 1(%%rbx), %%rsi\n leaq 2(%%rbx), %%rdi\n leaq 3(%%rbx), %%rbp\n leaq 4(%%rbx), %%r12\n leaq 5(%%rbx), %%r13\n leaq 6(%%rbx), %%r14\n leaq 7(%%rbx), %%r15\n"
        "movq %%rbx, %%xmm6\n movq %%rsi, %%xmm7\n punpcklqdq %%xmm7, %%xmm6\n pshufd $0x4E, %%xmm6, %%xmm7\n movdqa %%xmm6, %%xmm8\n movdqa %%xmm7, %%xmm9\n movdqa %%xmm6, %%xmm10\n movdqa %%xmm7, %%xmm11\n"
        "movdqa %%xmm6, %%xmm12\n movdqa %%xmm7, %%xmm13\n movdqa %%xmm6, %%xmm14\n movdqa %%xmm7, %%xmm15\n"
        "1: movq 32(%%rsp), %%rcx\n subq $1, %%rcx\n jb 2f\n movq %%rcx, 32(%%rsp)\n movq 48(%%rsp), %%rax\n callq *(%%rax)\n jmp 1b\n"
        "2: xorl %%eax, %%eax\n movabsq $0x1111000011110000, %%rcx\n"
        "cmpq %%rcx, %%rbx\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%rsi\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%rdi\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%rbp\n je 3f\n incl %%eax\n"
        "3: incq %%rcx\n cmpq %%rcx, %%r12\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%r13\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%r14\n je 3f\n incl %%eax\n 3: incq %%rcx\n cmpq %%rcx, %%r15\n je 3f\n incl %%eax\n"
        "3: movq %%rbx, %%xmm0\n movq %%rsi, %%xmm1\n punpcklqdq %%xmm1, %%xmm0\n pshufd $0x4E, %%xmm0, %%xmm1\n"
        "pcmpeqd %%xmm0, %%xmm6\n pcmpeqd %%xmm1, %%xmm7\n pcmpeqd %%xmm0, %%xmm8\n pcmpeqd %%xmm1, %%xmm9\n pcmpeqd %%xmm0, %%xmm10\n pcmpeqd %%xmm1, %%xmm11\n pcmpeqd %%xmm0, %%xmm12\n pcmpeqd %%xmm1, %%xmm13\n pcmpeqd %%xmm0, %%xmm14\n pcmpeqd %%xmm1, %%xmm15\n"
        "pand %%xmm7, %%xmm6\n pand %%xmm8, %%xmm6\n pand %%xmm9, %%xmm6\n pand %%xmm10, %%xmm6\n pand %%xmm11, %%xmm6\n pand %%xmm12, %%xmm6\n pand %%xmm13, %%xmm6\n pand %%xmm14, %%xmm6\n pand %%xmm15, %%xmm6\n"
        "pmovmskb %%xmm6, %%ecx\n cmpl $0xFFFF, %%ecx\n je 4f\n addl $100, %%eax\n 4: addq $48, %%rsp\n popq %%rcx\n popq %%rbp\n movq %%rax, 16(%%rcx)\n"
        : "+a"(at_) : : "rcx", "rdx", "rbx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13",
        "xmm14", "xmm15", "cc", "memory");
#endif
    return in[2];
}
static unsigned __stdcall hold_(void *p) {
    Runner *r = p; begins_(r);
    while (!r->stop) { r->bad += hold_registers(step, 1 << 16); r->rounds += 1 << 16; }
    return 7;
}

// ---- Callbacks of the other side, by functions that this one calls.
static volatile LONG loads[8];
static __declspec(thread) int per_thread = 41;
static int well(void) { void *p = HeapAlloc(GetProcessHeap(), 0, 40); SetLastError(3); int ok = p && HeapSize(GetProcessHeap(), 0, p) == 40 && GetLastError() == 3 && HeapFree(GetProcessHeap(), 0, p) && strlen("four") == 4 && per_thread == 41 && (_controlfp(0, 0) & (_MCW_RC | _MCW_DN)) == (_RC_NEAR | _DN_SAVE); return ok; }
static VOID CALLBACK timer(PTP_CALLBACK_INSTANCE i, void *p, PTP_TIMER t) { (void)i; (void)t; if (!well()) InterlockedIncrement((LONG *)p + 1); InterlockedIncrement(p); }
static VOID CALLBACK job(PTP_CALLBACK_INSTANCE i, void *p, PTP_WORK w) { (void)i; (void)w; if (!well()) InterlockedIncrement((LONG *)p + 1); InterlockedIncrement(p); }
static VOID CALLBACK waited(void *p, BOOLEAN fired) { (void)fired; if (!well()) InterlockedIncrement((LONG *)p + 1); InterlockedIncrement(p); }
static VOID WINAPI gone(void *p) { if (p) InterlockedIncrement(p); }
static DWORD WINAPI begins(void *p) { LONG **q = p; FlsSetValue((DWORD)(ULONG_PTR)q[1], q[0]); per_thread++; return per_thread == 42 ? 42 : 0; }
static int callbacks(const Side *o, int *line) {
    volatile LONG n[2] = { 0, 0 }; int bad = 0;
#define FINE(ok) do { if (!(ok)) { bad++; *line = __LINE__; } } while (0)
    // The thread pool.
    PTP_TIMER t = CreateThreadpoolTimer(o->timer, (void *)n, 0); LARGE_INTEGER due; due.QuadPart = -10000; FILETIME when = { due.LowPart, due.HighPart };
    SetThreadpoolTimer(t, &when, 1, 0);
    for (int i = 0; i < 2000 && n[0] < 10; i++) Sleep(1);
    SetThreadpoolTimer(t, 0, 0, 0); WaitForThreadpoolTimerCallbacks(t, TRUE); CloseThreadpoolTimer(t); FINE(n[0] >= 10 && !n[1]);
    n[0] = 0; PTP_WORK w = CreateThreadpoolWork(o->job, (void *)n, 0); for (int i = 0; i < 500; i++) SubmitThreadpoolWork(w); WaitForThreadpoolWorkCallbacks(w, FALSE); CloseThreadpoolWork(w); FINE(n[0] == 500 && !n[1]);
    n[0] = 0; HANDLE q = 0, e = CreateEventW(0, FALSE, FALSE, 0); FINE(CreateTimerQueueTimer(&q, 0, o->waited, (void *)n, 1, 1, WT_EXECUTEDEFAULT)); for (int i = 0; i < 2000 && n[0] < 5; i++) Sleep(1); DeleteTimerQueueTimer(0, q, INVALID_HANDLE_VALUE); FINE(n[0] >= 5 && !n[1]);
    n[0] = 0; FINE(RegisterWaitForSingleObject(&q, e, o->waited, (void *)n, INFINITE, WT_EXECUTEONLYONCE)); SetEvent(e); for (int i = 0; i < 2000 && !n[0]; i++) Sleep(1); UnregisterWaitEx(q, INVALID_HANDLE_VALUE); CloseHandle(e); FINE(n[0] == 1 && !n[1]);
    // Threads, and what is called at their end. Both sides are told of them.
    LONG began = o->loads[DLL_THREAD_ATTACH], ended = o->loads[DLL_THREAD_DETACH], began2 = o->loads[4 + DLL_THREAD_ATTACH], ended2 = o->loads[4 + DLL_THREAD_DETACH];
    n[0] = 0; DWORD slot = FlsAlloc(o->gone); void *what[2] = { (void *)n, (void *)(ULONG_PTR)slot };
    for (int i = 0; i < 20; i++) { HANDLE h = CreateThread(0, 0, o->begins, what, 0, 0); DWORD code = 0; WaitForSingleObject(h, INFINITE); GetExitCodeThread(h, &code); CloseHandle(h); FINE(code == 42); }
    FlsFree(slot); FINE(n[0] == 20);
    FINE(o->loads[4 + DLL_THREAD_ATTACH] - began2 >= 20 && o->loads[4 + DLL_THREAD_DETACH] - ended2 >= 20);
    if (o->loads[DLL_PROCESS_ATTACH]) FINE(o->loads[DLL_THREAD_ATTACH] - began >= 20 && o->loads[DLL_THREAD_DETACH] - ended >= 20);
    // One of the runtime's that calls back for each of many.
    int all = 0, again = 0; FINE(EnumSystemLocalesEx(o->locale, LOCALE_ALL, (LPARAM)&all, 0)); FINE(EnumSystemLocalesEx(locale, LOCALE_ALL, (LPARAM)&again, 0)); FINE(all > 50 && all == again);
    // A sort whose comparisons sort.
    int v[64], calls = 0; for (int i = 0; i < 64; i++) v[i] = i * 37 % 64; qsort_s(v, 64, 4, o->compare_with, &calls); for (int i = 0; i < 64; i++) FINE(v[i] == i);
    return bad;
}
static void loaded(int from, DWORD why) {
    // The loader still holds its lock.
    if (why == DLL_PROCESS_ATTACH) { void *p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 100); DWORD s = TlsAlloc(); CRITICAL_SECTION c; InitializeCriticalSection(&c); EnterCriticalSection(&c); LeaveCriticalSection(&c); DeleteCriticalSection(&c); if (!p || s == TLS_OUT_OF_INDEXES || !HeapFree(GetProcessHeap(), 0, p) || !TlsFree(s)) return; }
    InterlockedIncrement(&loads[from + why]);
}
static void NTAPI on_tls(void *h, DWORD why, void *more) { (void)h; (void)more; loaded(4, why); }
__attribute__((section(".CRT$XLD"), used)) static PIMAGE_TLS_CALLBACK tls_callback = on_tls;
#ifdef LIBRARY
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *more) { (void)h; (void)more; loaded(0, why); if (why == DLL_PROCESS_ATTACH) { process_now = GetCurrentProcessId(); hook_slot = TlsAlloc(); hook_event = CreateEventW(0, TRUE, TRUE, 0); } return TRUE; }
__declspec(dllexport) const Side *side(void) { return &mine; }
#else
void start(const Side *o) { other = o; process_now = GetCurrentProcessId(); hook_slot = TlsAlloc(); hook_event = CreateEventW(0, TRUE, TRUE, 0); }
#endif

// ---- The way numbers are rounded, and what becomes of tiny ones, is the thread's own and nobody's else.
static NOINLINE double third(void) { volatile double x = 1, y = 3, z = 10; return x / y + -(x / z); }
static NOINLINE double tiny(void) { volatile double x = 2.2250738585072014e-308, y = 0.5; return x * y; }
static struct { const Side *other; ULONG64 third, tiny; int wrong, calls; } state;
static int __cdecl compare_state(const void *x, const void *y) { state.calls++; if (bits(third()) != state.third || bits(state.other->third()) != state.third || bits(tiny()) != state.tiny) state.wrong++; return compare(x, y); }
static DWORD WINAPI fresh(void *p) { (void)p; return (_controlfp(0, 0) & (_MCW_RC | _MCW_DN)) == (_RC_NEAR | _DN_SAVE) && bits(tiny()) == 0x8000000000000; }
static int rounding(const Side *o, int *line) {
    static const unsigned ways[] = { _RC_NEAR, _RC_UP, _RC_DOWN, _RC_CHOP }; int bad = 0; ULONG64 seen_[4];
    unsigned old = _controlfp(0, 0);
    for (int w = 0; w < 8; w++) {
        unsigned way = ways[w & 3] | (w & 4 ? _DN_FLUSH : _DN_SAVE);
        unsigned now = _controlfp(way, _MCW_RC | _MCW_DN); FINE((now & (_MCW_RC | _MCW_DN)) == way);
        state.other = o; state.third = bits(third()); state.tiny = w & 4 ? 0 : 0x8000000000000; state.wrong = state.calls = 0;
        if (w < 4) seen_[w] = state.third; else FINE(seen_[w & 3] == state.third);
        for (int round_ = 0; round_ < 3; round_++) {
            FINE(bits(o->third()) == state.third && bits(o->tiny()) == state.tiny && bits(tiny()) == state.tiny);
            for (int i = 0; i < HOOKED; i++) { FINE(call(i) == 1); FINE(o->call(i) == 1); FINE(bits(third()) == state.third && bits(tiny()) == state.tiny && (_controlfp(0, 0) & (_MCW_RC | _MCW_DN)) == way); }
        }
        // These ask for no rounding, or for their own.
        double part; volatile double x = 2.5, y = -2.5;
        FINE(floor(x) == 2 && floor(y) == -3 && ceil(x) == 3 && ceil(y) == -2 && trunc(x) == 2 && trunc(y) == -2 && round(x) == 3 && round(y) == -3 && modf(y, &part) == -0.5 && part == -2 && fabs(y) == 2.5);
        volatile double two = 2; ULONG64 root = bits(sqrt(two)); FINE(root == ((w & 3) == 0 || (w & 3) == 1 ? 0x3FF6A09E667F3BCD : 0x3FF6A09E667F3BCC));
        int v[20]; for (int i = 0; i < 20; i++) v[i] = i * 7 % 20;
        qsort(v, 20, 4, compare_state); FINE(v[0] == 0 && v[19] == 19 && state.calls && !state.wrong);
        HANDLE t = CreateThread(0, 0, fresh, 0, 0, 0); DWORD code = 0; WaitForSingleObject(t, INFINITE); GetExitCodeThread(t, &code); CloseHandle(t); FINE(code == 1);
        Sleep(0); FINE(bits(third()) == state.third && bits(tiny()) == state.tiny);
    }
    FINE(seen_[1] != seen_[2]);
    _controlfp(old, _MCW_RC | _MCW_DN);
    // The marks that a sum leaves, over a call.
    _clearfp(); volatile double nothing = 0, x = 1, y; y = x / nothing; (void)y; o->call(H_THREAD); o->call(H_LENGTH); FINE(_statusfp() & _SW_ZERODIVIDE); _clearfp(); FINE(!(_statusfp() & _SW_ZERODIVIDE));
    return bad;
}

const Side mine = {
    .ec = EC, .answers = answers, .addresses = addresses, .names = names, .work = work, .one = one, .call = call, .call_at = call_at, .replaced = replaced, .watch = watch,
    .guard = guard, .inner = inner, .vectored = vectored, .look = look, .leave = leave, .thrown = throws_through, .run = run, .hold = hold_, .apc = apc, .elsewhere = elsewhere,
    .callbacks = callbacks, .compare = compare, .compare_with = compare_with, .pass = pass, .compare_out = compare_out, .compare_with_out = compare_with_out, .once_out = once_out,
    .locale = locale, .locale_out = locale_out, .timer = timer, .job = job, .waited = waited, .gone = gone, .begins = begins, .walk = walk, .loads = loads, .rounding = rounding, .third = third, .tiny = tiny,
};
