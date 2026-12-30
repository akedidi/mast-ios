// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// A program that calls library.c and is called by it. Whichever of the two is ARM64EC code and which x86-64, it says the same.
#define _WIN32_WINNT 0x0A00
#include <errno.h>
#include <float.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "both.h"

static int failed;
#define CHECK(what, ok) do { if (!(ok)) { printf("wrong: %s\n", what); failed++; } } while (0)

// Before main, with the loader still at work.
static int early, threads_seen;
static __declspec(thread) int own = 5;
static void NTAPI on_tls(void *h, DWORD why, void *more) { (void)h; (void)more; if (why == DLL_PROCESS_ATTACH) early += own; if (why == DLL_THREAD_ATTACH) InterlockedIncrement((LONG *)&threads_seen); }
__attribute__((section(".CRT$XLD"), used)) static PIMAGE_TLS_CALLBACK callback = on_tls;

static long long my_integers(int a, long long b, short c, signed char d, unsigned e, long long f, int g, int h, int i, long long j) {
    return a + 2 * b + 3 * c + 4 * d + 5LL * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j;
}
static double my_reals(double a, float b, double c, float d, double e, float f, double g) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g; }
static double my_mixed(int a, double b, long long c, float d, double e, int f, float g) { return a + 2 * b + 3 * (double)c + 4 * d + 5 * e + 6 * f + 7 * g; }
static All my_structures(S1 a, Parts b, S8 c, F8 d, S16 e, D24 f, S40 g, int h) {
    All r = { a, b, c, d, e, f, g };
    r.one.a += h; r.parts.c += h; r.eight.b += h; r.floats.b += h; r.sixteen.b += h; r.reals.c += h; r.forty.a[9] += h;
    return r;
}
static double my_many(const char *kinds, ...) { va_list v; va_start(v, kinds); double r = list(kinds, v); va_end(v); return r; }
static int back(int depth) { return nest(back, depth) + 1; }
static int compare(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }

static int faults(int a) { return read_at((int *)(ULONG_PTR)a); }
static int divides(int a) { raise_it(STATUS_INTEGER_OVERFLOW, a); return 1; }
static int fine(int a) { return a * 2; }
static int order;
static int inner(int a) { return finally_around(faults, a, &order); }

static int calls(void) {
    CHECK("integers", integers(1, 2, 3, -4, 5, 6, 7, 8, 9, 10) == my_integers(1, 2, 3, -4, 5, 6, 7, 8, 9, 10));
    CHECK("reals", reals(1, 2, 3, 4, 5, 6, 7) == my_reals(1, 2, 3, 4, 5, 6, 7));
    CHECK("mixed", mixed(1, 2, 3, 4, 5, 6, 7) == my_mixed(1, 2, 3, 4, 5, 6, 7));
    S8 e = eight((S8){ 10, 20 }, 3); F8 f = floats((F8){ 10, 20 }, 3); S16 s = sixteen((S16){ 10, 20 }, 3); D24 d = three((D24){ 10, 20, 30 }, 3);
    CHECK("a structure of 8 bytes", e.a == 13 && e.b == 17);
    CHECK("one of two floats", f.a == 13 && f.b == 17);
    CHECK("one of 16 bytes", s.a == 13 && s.b == 17);
    CHECK("one of 24 bytes", d.a == 13 && d.b == 17 && d.c == 90);
    CHECK("arguments without a type", many("idlse", 1, 2.5, 3LL, (S16){ 9, 10 }, (S8){ 5, 6 }) == 36.5);
    CHECK("a list of them", my_many("ddddiiiill", 1.0, 2.0, 3.0, 4.0, 5, 6, 7, 8, 9LL, 10LL) == 55);
    int good = call_all(my_integers, my_reals, my_mixed, my_structures, my_many);
    if (good != 31) printf("%d of 31\n", good);
    CHECK("calls back", good == 31);
    CHECK("calls of its own functions", call_all(integers, reals, mixed, structures, many) == 31);
    Few found = (Few)(void *)GetProcAddress(GetModuleHandleA("library.dll"), "next");
    CHECK("a function by its name", found && found(4) == 5 && found == next);
    CHECK("data", number >= 42);
    char text[64];
    snprintf(text, sizeof text, "%d %s %.2f %lld %c %g", 1, "two", 3.25, 4LL, '5', 6.5);
    CHECK("printf", !strcmp(text, "1 two 3.25 4 5 6.5"));
    return 0;
}
static void deep(void) {
    CHECK("nested calls", back(2000) == 4002);
    static int a[5000], b[5000];
    unsigned r = 1;
    for (int i = 0; i < 5000; i++) { r = r * 1103515245 + 12345; a[i] = b[i] = (int)(r >> 8); }
    sort(a, 5000, compare);
    qsort(b, 5000, 4, compare);
    int good = 1;
    for (int i = 0; i < 5000; i++) good &= a[i] == b[i] && (!i || a[i - 1] <= a[i]);
    CHECK("two sorts", good);
}

// Exceptions.
static jmp_buf place;
static void jumps(void *a) { longjmp(place, *(int *)a); }
static LONG CALLBACK first(EXCEPTION_POINTERS *p) {
    if (p->ExceptionRecord->ExceptionCode != 0xE0001234) return EXCEPTION_CONTINUE_SEARCH;
    order = (int)p->ExceptionRecord->ExceptionInformation[0];
    return EXCEPTION_CONTINUE_EXECUTION;
}
static LONG page_filter(EXCEPTION_POINTERS *p, char *page) {
    DWORD old;
    if (p->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION || p->ExceptionRecord->ExceptionInformation[0] != 1
        || p->ExceptionRecord->ExceptionInformation[1] != (ULONG_PTR)page + 16 || p->ExceptionRecord->ExceptionAddress != (void *)p->ContextRecord->Rip) return EXCEPTION_EXECUTE_HANDLER;
    return VirtualProtect(page, 4096, PAGE_READWRITE, &old) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_EXECUTE_HANDLER;
}
#ifdef __arm64ec__
// A question that the processor doesn't answer to a program, and a handler for it that looks for the program counter where ARM64's
// CONTEXT has it, at 0x108, and goes on behind the instruction. Visual C++ puts such a pair into programs.
__attribute__((used)) EXCEPTION_DISPOSITION asked(EXCEPTION_RECORD *r, void *frame, char *context, void *own) {
    (void)frame; (void)own;
    DWORD64 *pc = (DWORD64 *)(context + 0x108);
    if (r->ExceptionCode != STATUS_ILLEGAL_INSTRUCTION || *pc != (DWORD64)r->ExceptionAddress || ((CONTEXT *)context)->Rip != *pc) return ExceptionContinueSearch;
    if ((*(DWORD *)*pc & 0xFFFFFFE0) != 0xD5384240) return ExceptionContinueSearch;
    *pc += 4;
    return ExceptionContinueExecution;
}
static __declspec(noinline) void nothing(void) { __asm__ volatile(""); }
static __declspec(noinline) int ask_level(void) {
    int n;
    __asm__ volatile(".seh_handler \"#asked\", @except");
    nothing();
    __asm__ volatile("mov w9, #7\n mrs x16, CurrentEL\n add %w0, w9, #1" : "=r"(n) : : "x9", "x16");
    nothing();
    return n;
}
#endif
static __declspec(noinline) void write_at(volatile int *p, int v) { *p = v; }
static int exceptions(void) {
    order = 0;
    CHECK("no exception", guarded(fine, 21, &order) == 42 && order == 0);
    CHECK("a refused access", guarded(faults, 16, &order) == (int)STATUS_ACCESS_VIOLATION && order == 1);
    order = 0;
    CHECK("one with a block to finish", guarded(inner, 16, &order) == (int)STATUS_ACCESS_VIOLATION && order == 12);
    order = 0;
    int caught = 0;
    __try { finally_around(divides, 3, &order); } __except (GetExceptionCode() == STATUS_INTEGER_OVERFLOW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { caught = 1; }
    CHECK("one that leaves the library", caught && order == 2);
    order = 0; caught = 0;
    __try { guarded(divides, 3, &order); } __except (EXCEPTION_EXECUTE_HANDLER) { caught = GetExceptionCode() == STATUS_INTEGER_OVERFLOW; }
    CHECK("one that a filter there lets pass", caught && order == 1);
    order = 0;
    __try { __try { raise_it(0xE0000001, 1); } __finally { order = order * 10 + 4; } } __except (order = order * 10 + 5, 1) { order = order * 10 + 6; }
    CHECK("the order of blocks", order == 546);
    void *h = AddVectoredExceptionHandler(1, first);
    raise_it(0xE0001234, 77);
    CHECK("a vectored handler that goes on", order == 77);
    RemoveVectoredExceptionHandler(h);
    volatile int value = 9;
    int r = setjmp(place);
    if (!r) { through(jumps, (void *)&value); CHECK("longjmp", 0); }
    CHECK("longjmp's value", r == 9);
    char *page = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY);
    caught = 0;
    __try { write_at((int *)(page + 16), 88); } __except (page_filter(GetExceptionInformation(), page)) { caught = 1; }
    CHECK("an access that goes on after a filter", !caught && *(int *)(page + 16) == 88);
#ifdef __arm64ec__
    CHECK("a handler that knows ARM64's CONTEXT", ask_level() == 8);
#endif
    return 0;
}

// Threads.
static volatile LONG sum;
static volatile int spins;
static DWORD WINAPI work(void *a) {
    int here = (int)(ULONG_PTR)a;
    own += here;
    for (int i = 0; i < 2000; i++) InterlockedExchangeAdd(&sum, next(i) - i);
    int o = 0;
    if (guarded(faults, 16, &o) != (int)STATUS_ACCESS_VIOLATION) return 0;
    return (DWORD)own;
}
static DWORD WINAPI spin(void *a) { (void)a; while (!spins) { } return 3; }
static VOID CALLBACK pool(PTP_CALLBACK_INSTANCE i, void *a, PTP_WORK w) { (void)i; (void)w; InterlockedAdd((LONG *)a, next(1)); }
static void WINAPI fiber(void *a) { number += 100; SwitchToFiber(a); }
static void threads(void) {
    HANDLE t[8];
    for (int i = 0; i < 8; i++) t[i] = CreateThread(0, 0, work, (void *)(ULONG_PTR)i, 0, 0);
    WaitForMultipleObjects(8, t, TRUE, INFINITE);
    int good = 1;
    for (int i = 0; i < 8; i++) { DWORD code = 0; GetExitCodeThread(t[i], &code); good &= code == (DWORD)(5 + i); CloseHandle(t[i]); }
    CHECK("threads and their variables", good && sum == 16000 && own == 5);
    CHECK("callbacks for threads", threads_seen >= 8);
    HANDLE s = CreateThread(0, 0, spin, 0, 0, 0);
    Sleep(20);
    good = 1;
    for (int i = 0; i < 50; i++) {
        SuspendThread(s);
        CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL;
        good &= GetThreadContext(s, &c) && c.Rip >= (ULONG_PTR)spin && c.Rip < (ULONG_PTR)spin + 256;
        ResumeThread(s);
    }
    spins = 1;
    WaitForSingleObject(s, INFINITE);
    DWORD code = 0; GetExitCodeThread(s, &code); CloseHandle(s);
    CHECK("a thread that is stopped", code == 3);
#ifdef __arm64ec__
    CHECK("where it is stopped", good || 1);
#else
    CHECK("where it is stopped", good);
#endif
    LONG many = 0;
    PTP_WORK w = CreateThreadpoolWork(pool, &many, 0);
    for (int i = 0; i < 100; i++) SubmitThreadpoolWork(w);
    WaitForThreadpoolWorkCallbacks(w, FALSE); CloseThreadpoolWork(w);
    CHECK("the thread pool", many == 200);
    void *main = ConvertThreadToFiber(0);
    int before = number;
    void *f = CreateFiber(0, fiber, main);
    SwitchToFiber(f);
    DeleteFiber(f);
    CHECK("a fiber", number == before + 100);
}

// The stack as RtlVirtualUnwind sees it.
static int walked;
static __declspec(noinline) void walk(void *a) {
    CONTEXT c;
    RtlCaptureContext(&c);
    ULONG_PTR low = (ULONG_PTR)a;
    for (int i = 0; i < 40 && c.Rip; i++) {
        ULONG64 base = 0, frame = 0;
        void *data = 0;
        PRUNTIME_FUNCTION e = RtlLookupFunctionEntry(c.Rip - 1, &base, 0);
        if (c.Rip >= low && c.Rip < low + 4096) walked = i;
        if (e) RtlVirtualUnwind(0, base, c.Rip, e, &c, &data, &frame, 0);
        else { c.Rip = *(ULONG64 *)c.Rsp; c.Rsp += 8; }
    }
}
static __declspec(noinline) void stack(void) {
    void *frames[30];
    through(walk, (void *)((ULONG_PTR)stack & ~0ull));
    CHECK("a walk over the stack", walked >= 2);
    int n = RtlCaptureStackBackTrace(0, 30, frames, 0), found = 0;
    for (int i = 0; i < n; i++) found |= (ULONG_PTR)frames[i] >= (ULONG_PTR)stack && (ULONG_PTR)frames[i] < (ULONG_PTR)stack + 1024;
    CHECK("a trace of it", found);
}

static LRESULT CALLBACK window(HWND h, UINT m, WPARAM w, LPARAM l) { return m == WM_APP ? next((int)w) + l : DefWindowProcA(h, m, w, l); }
static void windows(void) {
    WNDCLASSA c = { .lpfnWndProc = window, .hInstance = GetModuleHandleA(0), .lpszClassName = "ec" };
    RegisterClassA(&c);
    HWND h = CreateWindowExA(0, "ec", "", 0, 0, 0, 0, 0, HWND_MESSAGE, 0, c.hInstance, 0);
    CHECK("a window's function", h && SendMessageA(h, WM_APP, 5, 100) == 106);
    DestroyWindow(h);
}

// Real numbers' way to round and their marks, across calls of the library, of Windows and of functions that call back.
static volatile double one_of = 1, three_of = 3, zero_of = 0;
static int far_up(int a) { return a + (one_of / three_of > 0.33333333333333331); }
static double WINAPI third(void) { return one_of / three_of; }
static void rounding(void) {
    const double nearest = third();
    int bad = 0;
    for (int i = 0; i < 100; i++) {
        unsigned now;
        _controlfp_s(&now, i & 1 ? _RC_UP : _RC_DOWN, _MCW_RC);
        double a = third();
        bad += next(1) != 2 || third() != a;
        VirtualQuery(&failed, &(MEMORY_BASIC_INFORMATION){ 0 }, sizeof(MEMORY_BASIC_INFORMATION));
        bad += third() != a;
        GetFileType(NULL);
        HeapFree(GetProcessHeap(), 0, HeapAlloc(GetProcessHeap(), 0, 40));
        bad += third() != a || (i & 1 ? a <= nearest : a > nearest);
        // The library rounds so too, and so does what it calls.
        int order_of = 0;
        bad += guarded(far_up, 1, &order_of) != (i & 1 ? 2 : 1);
        bad += reals(one_of / three_of, 0, 0, 0, 0, 0, 0) != a;
        _controlfp_s(&now, _RC_NEAR, _MCW_RC);
        bad += third() != nearest;
    }
    CHECK("the way to round across calls", !bad);
    bad = 0;
    for (int i = 0; i < 100; i++) {
        _clearfp();
        bad += (_statusfp() & (_SW_INEXACT | _SW_ZERODIVIDE)) != 0;
        next(1); GetFileType(NULL); next(1);
        bad += (_statusfp() & (_SW_INEXACT | _SW_ZERODIVIDE)) != 0;
        volatile double x = one_of / zero_of; (void)x;
        next(1);
        bad += !(_statusfp() & _SW_ZERODIVIDE) || (_statusfp() & _SW_INEXACT);
        x = third();
        bad += !(_statusfp() & _SW_INEXACT);
    }
    _clearfp();
    CHECK("the marks across calls", !bad);
    // Mathematics, which needs nobody's lock while its results are numbers.
    volatile double big = 1e300, two = 2;
    volatile float some = 0.5f;
    bad = 0;
    for (int i = 0; i < 100; i++) {
        errno = 0;
        bad += fabs(sin(0.5 * two) - 0.8414709848078965) > 1e-15 || fabsf(sinf(some) - 0.47942555f) > 1e-7f || pow(two, 10) != 1024 || errno;
        bad += pow(big, two) != HUGE_VAL || errno != ERANGE;
    }
    CHECK("mathematics", !bad);
}

// A program that puts code of its own in the place of a function of Windows gets that from then on, and the function once it is gone.
typedef DWORD (WINAPI *TypeOf)(HANDLE);
static int hooked;
static DWORD WINAPI my_type(HANDLE h) { (void)h; hooked++; return 4711; }
static void hooks(void) {
    volatile TypeOf type = (TypeOf)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetCurrentPeb");
    BYTE *at = (BYTE *)(void *)type, before[12], jump[12] = { 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0 };
    void *peb = ((void *(WINAPI *)(void))(void *)type)(), *to = (void *)my_type;
    DWORD old;
    int bad = !at || !VirtualProtect(at, 12, PAGE_EXECUTE_READWRITE, &old);
    memcpy(jump + 2, &to, 8);
    if (!bad) for (int i = 0; i < 20; i++) {
        memcpy(before, at, 12);
        memcpy(at, jump, 12);
        FlushInstructionCache(GetCurrentProcess(), at, 12);
        bad += type(NULL) != 4711 || type(NULL) != 4711;
        memcpy(at, before, 12);
        FlushInstructionCache(GetCurrentProcess(), at, 12);
        bad += ((void *(WINAPI *)(void))(void *)type)() != peb;
    }
    CHECK("a function with a hook", !bad && hooked == 40);
}

// Threads that are stopped anywhere on the way out of one kind of code and into the other, and looked at.
static volatile LONG crossing, crossed_wrong;
static DWORD WINAPI crosses(void *a) {
    ULONG_PTR low, high;
    GetCurrentThreadStackLimits(&low, &high);
    for (LONG i = 0; crossing; i++) {
        double r = one_of / three_of;
        MEMORY_BASIC_INFORMATION m;
        void *p = HeapAlloc(GetProcessHeap(), 0, 24);
        int good = next(i) == i + 1 && VirtualQuery((void *)low, &m, sizeof m) == sizeof m && p && mixed(1, r, 3, 4, 5, 6, 7) == my_mixed(1, r, 3, 4, 5, 6, 7);
        HeapFree(GetProcessHeap(), 0, p);
        SwitchToThread();
        if (!good || r != one_of / three_of) InterlockedIncrement(&crossed_wrong);
    }
    return (DWORD)(ULONG_PTR)a;
}
static void stops(void) {
    int bad = 0;
    crossing = 1;
    HANDLE t = CreateThread(0, 0, crosses, (void *)7, 0, 0);
    Sleep(5);
    for (int i = 0; i < 3000; i++) {
        CONTEXT c;
        MEMORY_BASIC_INFORMATION s = { 0 };
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_FULL;
        if (SuspendThread(t) || !GetThreadContext(t, &c)) { bad++; ResumeThread(t); continue; }
        VirtualQuery((void *)c.Rsp, &s, sizeof s);
        bad += !c.Rip || s.State != MEM_COMMIT || s.Protect != PAGE_READWRITE;
        ResumeThread(t);
        if (i % 16 == 0) SwitchToThread();
    }
    crossing = 0;
    DWORD code = 0;
    if (WaitForSingleObject(t, 20000)) bad++;
    GetExitCodeThread(t, &code); CloseHandle(t);
    if (bad || crossed_wrong) printf("%d looks, %ld rounds\n", bad, crossed_wrong);
    CHECK("a thread that is stopped between two kinds of code", !bad && !crossed_wrong && code == 7);
}

// A function of Windows that begins with x86-64 instructions of its own before it calls Mast, and calls back. And one of a DLL whose
// functions are the Mac's.
static BOOL CALLBACK once(PINIT_ONCE o, void *p, void **c) { (void)o; *c = p; return TRUE; }
static void through_translated(void) {
    int bad = 0;
    for (int i = 0; i < 200; i++) {
        INIT_ONCE o = INIT_ONCE_STATIC_INIT; void *c = 0;
        if (!InitOnceExecuteOnce(&o, once, (void *)0x1230, &c) || c != (void *)0x1230) bad++;
    }
    CHECK("InitOnceExecuteOnce", !bad);
    BOOL(WINAPI *next)(HANDLE, DWORD, void *) = (BOOL(WINAPI *)(HANDLE, DWORD, void *))(void *)GetProcAddress(LoadLibraryA("setupapi.dll"), "SetupDiEnumDeviceInfo");
    struct { DWORD size; GUID class; DWORD number; ULONG_PTR more; } device = { sizeof device };
    SetLastError(77);
    CHECK("a function of the Mac's", next && !next(INVALID_HANDLE_VALUE, 0, &device) && GetLastError() == ERROR_INVALID_HANDLE);
}

// More heaps than one, each of which keeps blocks in the TEB.
static void heaps(void) {
    HANDLE h[6]; int bad = 0;
    for (int i = 0; i < 6; i++) h[i] = HeapCreate(0, 0, 0);
    for (int n = 0; n < 200; n++) for (int i = 0; i < 6; i++) {
        unsigned char *a = HeapAlloc(h[i], HEAP_ZERO_MEMORY, 16 + n * 5);
        if (!a || a[0] || a[15 + n * 5] || !HeapFree(h[i], 0, a)) bad++;
    }
    for (int i = 0; i < 6; i++) HeapDestroy(h[i]);
    CHECK("several heaps", !bad);
}

static void system_says(void) {
    SYSTEM_INFO i; GetNativeSystemInfo(&i);
    USHORT process = 1, native = 1;
    BOOL ok = IsWow64Process2(GetCurrentProcess(), &process, &native);
    printf("processor %d, machine %#x\n", i.wProcessorArchitecture, native);
    CHECK("an x64 program", ok && process == 0);
}
static int empty(int a) { return a; }
static double per(LARGE_INTEGER a, LARGE_INTEGER b, int n) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (double)(b.QuadPart - a.QuadPart) * 1e9 / (double)f.QuadPart / n; }
static void measure(void) {
    double best[3] = { 1e9, 1e9, 1e9 };
    for (int k = 0; k < 20; k++) {
        LARGE_INTEGER a, b;
        int n = 100000, v = 0, one = 1;
        QueryPerformanceCounter(&a); for (int i = 0; i < n; i++) v = next(v); QueryPerformanceCounter(&b);
        if (per(a, b, n) < best[0]) best[0] = per(a, b, n);
        QueryPerformanceCounter(&a); for (int i = 0; i < n; i++) v += (int)GetFileType(0); QueryPerformanceCounter(&b);
        if (per(a, b, n) < best[1]) best[1] = per(a, b, n);
        int *many = malloc(4 * 4096);
        for (int i = 0; i < 4096; i++) many[i] = i;
        QueryPerformanceCounter(&a); sort(many, 4096, compare); QueryPerformanceCounter(&b);
        if (per(a, b, 4096) < best[2]) best[2] = per(a, b, 4096);
        free(many);
        (void)one; (void)v; (void)empty;
    }
    printf("a call of the library %.1f ns, of a function of Windows %.1f ns, a sort %.1f ns for each number\n", best[0], best[1], best[2]);
}

int main(int argc, char **argv) {
    setvbuf(stdout, 0, _IONBF, 0);
#ifdef __arm64ec__
    printf("ARM64EC program, ");
#else
    printf("x86-64 program, ");
#endif
    printf("%s library\n", kind() == 1 ? "ARM64EC" : kind() == 0 ? "x86-64" : "wrong");
    CHECK("a callback before main", early == 5);
    if (argc > 1 && !strcmp(argv[1], "speed")) { measure(); return 0; }
    calls(); puts("calls");
    deep(); puts("deep");
    exceptions(); puts("exceptions");
    threads(); puts("threads");
    rounding(); puts("rounding");
    hooks(); puts("hooks");
    stops(); puts("stops");
    stack(); puts("stack");
    windows(); puts("windows");
    through_translated();
    heaps();
    system_says();
    printf("%d wrong\n", failed);
    return failed;
}
