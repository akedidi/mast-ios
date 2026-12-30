// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// Many threads that call functions of Windows at once: together they do about as much as one does, each gets its turn, and none is lost when
// others are suspended, ended or started meanwhile, or when the process ends. `turns SECONDS` goes on with the second half for so long.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST = 14 };
static volatile LONG stop;
static char file[MAX_PATH];
static struct one { volatile LONG64 calls; double longest; HANDLE thread; int kind; char apart[128]; } all[MOST];
static double now(void) {
    LARGE_INTEGER a, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    return a.QuadPart * 1e3 / f.QuadPart;
}

// Code that is written again and again: what was translated of it goes.
static int written(int n) {
    static __thread unsigned char *code;
    if (!code) code = VirtualAlloc(0, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#if defined(__aarch64__) && !defined(__arm64ec__) // an ARM64EC program's new code is x86-64's
    ((DWORD *)code)[0] = 0x52800000 | (n & 0xFFFF) << 5;    // mov w0, n
    ((DWORD *)code)[1] = 0xD65F03C0;                        // ret
#else
    code[0] = 0xB8;                                         // mov eax, n
    *(int *)(code + 1) = n & 0xFFFF;
    code[5] = 0xC3;
#endif
    FlushInstructionCache(GetCurrentProcess(), code, 16);
    return ((int (*)(void))code)() == (n & 0xFFFF);
}
static volatile LONG wrong;
enum { ASKS, NAMES, PROTECTS, OPENS, SIGNALS, WRITES_CODE, ALLOCATES, KINDS };
static void call(int kind, int n) {
    static __thread char *mine;
    static __thread HANDLE event;
    MEMORY_BASIC_INFORMATION m;
    char b[16];
    DWORD old;
    void *p;
    switch (kind) {
    case ASKS: if (!VirtualQuery(file, &m, sizeof m) || m.State != MEM_COMMIT) InterlockedIncrement(&wrong); break;
    case NAMES: if (GetEnvironmentVariableA("NOT_THERE", b, sizeof b) || GetLastError() != ERROR_ENVVAR_NOT_FOUND) InterlockedIncrement(&wrong); break;
    case PROTECTS:
        if (!mine) mine = VirtualAlloc(0, 1 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!VirtualProtect(mine, 1 << 20, n & 1 ? PAGE_READWRITE : PAGE_READONLY, &old)) InterlockedIncrement(&wrong);
        break;
    case OPENS: CloseHandle(CreateFileA(file, GENERIC_READ, 7, 0, OPEN_EXISTING, 0, 0)); break;
    case SIGNALS:
        if (!event) event = CreateEventA(0, 0, 0, 0);
        SetEvent(event);
        if (WaitForSingleObject(event, 1000)) InterlockedIncrement(&wrong);
        break;
    case WRITES_CODE: if (!written(n)) InterlockedIncrement(&wrong); break;
    case ALLOCATES:
        p = VirtualAlloc(0, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!p) { InterlockedIncrement(&wrong); break; }
        *(volatile char *)p = 1;
        VirtualFree(p, 0, MEM_RELEASE);
        break;
    }
}
static DWORD WINAPI calls(void *p) {
    struct one *o = p;
    double before = now();
    for (int n = 0; !stop; n++) {
        call(o->kind, n);
        double t = now();
        if (t - before > o->longest) o->longest = t - before;
        before = t;
        o->calls++;
    }
    return 0;
}
static void start(int i, int kind) {
    all[i].calls = 0;
    all[i].longest = 0;
    all[i].kind = kind;
    all[i].thread = CreateThread(0, 0, calls, &all[i], 0, 0);
}
// How many calls threads of the first kind make in a millisecond beside one of the second.
static double rate(int threads, int kind, int beside, int ms, double *longest) {
    double sum = 0, from;
    int n = threads + (beside >= 0);
    stop = 0;
    for (int i = 0; i < n; i++) start(i, i < threads ? kind : beside);
    from = now();
    Sleep(ms);
    stop = 1;
    for (int i = 0; i < n; i++) {
        WaitForSingleObject(all[i].thread, INFINITE);
        CloseHandle(all[i].thread);
        if (i < threads) sum += all[i].calls;
        if (longest && all[i].longest > *longest) *longest = all[i].longest;
    }
    return sum / (now() - from);
}
static double middle(double *a, int n) {
    for (int i = 0; i < n; i++) for (int k = i + 1; k < n; k++) if (a[k] < a[i]) { double t = a[i]; a[i] = a[k]; a[k] = t; }
    return a[n / 2];
}
// The Mac may be busy with something else, so the middle of some rounds counts, and it may try three times.
static int together(void) {
    double alone[9], eight[9], beside[9], a = 0, e = 0, b = 0;
    for (int tries = 0; tries < 3; tries++) {
        for (int i = 0; i < 9; i++) {
            alone[i] = rate(1, ASKS, -1, 40, 0);
            eight[i] = rate(8, ASKS, -1, 40, 0);
            beside[i] = rate(2, ASKS, OPENS, 40, 0);
        }
        a = middle(alone, 9), e = middle(eight, 9), b = middle(beside, 9);
        if (e > a * .35 && b > a * .06) return 0;
    }
    printf("  FAILED: one thread makes %.0f calls in a millisecond, eight together %.0f, and two beside one that opens files %.0f\n", a, e, b);
    return 1;
}
// Now and then the Mac itself gives a thread no processor for so long.
static int turns(void) {
    int bad = 0;
    double worst = 0;
    for (int round = 0; round < 10; round++) {
        double longest = 0;
        rate(MOST - 1, round % 5, round & 1 ? OPENS : PROTECTS, 120, &longest);
        if (longest > 50) bad++;
        if (longest > worst) worst = longest;
    }
    if (bad > 4) printf("  FAILED: of %d threads that call without a pause one waited for up to %.0f ms, in %d of 10 rounds over 50\n", MOST, worst, bad);
    return bad > 4;
}

static double left(HANDLE process, DWORD *code) {
    double from = now();
    *code = WaitForSingleObject(process, 20000);
    if (!*code) GetExitCodeProcess(process, code);
    return now() - from;
}
// Threads are suspended, ended and started while all of them want the lock, and processes end in the middle of it.
static int stirred(double ms) {
    char self[MAX_PATH], line[MAX_PATH + 16];
    int stuck = 0, moved = 0, ended = 0, processes = 0;
    GetModuleFileNameA(0, self, MAX_PATH);
    sprintf(line, "\"%s\" ends", self);
    srand(1);
    stop = 0;
    for (int i = 0; i < MOST; i++) start(i, i % KINDS);
    for (double from = now(), end = from + ms; now() < end && !stuck;) {
        int i = rand() % MOST, k = (i + 1 + rand() % (MOST - 1)) % MOST;
        HANDLE t = all[i].thread;
        CONTEXT c = { .ContextFlags = CONTEXT_CONTROL };
        // One that only begins has the loader's lock, and would take it along.
        for (double since = now(); (all[i].calls < 2 || all[k].calls < 2) && now() - since < 5000;) Sleep(0);
        SuspendThread(t);
        // It is held once this is known.
        if (!GetThreadContext(t, &c)) moved++;
        LONG64 was = all[i].calls, other = all[k].calls;
        double since = now();
        while (all[k].calls == other && now() - since < 5000) Sleep(0);
        if (all[k].calls == other) { printf("  FAILED: a thread stood still while another was suspended\n"); stuck = 1; }
        if (all[i].calls != was) moved++;
        ResumeThread(t);
        if (rand() % 4 == 0) {
            int kind = all[i].kind;
            TerminateThread(t, 7);
            if (WaitForSingleObject(t, 5000)) { printf("  FAILED: a thread doesn't end\n"); stuck = 1; }
            CloseHandle(t);
            start(i, kind);
            ended++;
        }
        if (rand() % 64 == 0) {
            STARTUPINFOA s = { sizeof s };
            PROCESS_INFORMATION p;
            DWORD code;
            if (CreateProcessA(0, line, 0, 0, 0, 0, 0, 0, &s, &p)) {
                double took = left(p.hProcess, &code);
                if (code != 33) { printf("  FAILED: a process whose threads call all the time ended with %lu after %.0f ms\n", code, took); stuck = 1; }
                CloseHandle(p.hProcess);
                CloseHandle(p.hThread);
                processes++;
            } else stuck = 1;
        }
    }
    stop = 1;
    for (int i = 0; i < MOST; i++) if (WaitForSingleObject(all[i].thread, 10000)) { printf("  FAILED: thread %d of kind %d is stuck\n", i, all[i].kind); stuck = 1; }
    if (moved) printf("  FAILED: %d times a suspended thread went on\n", moved);
    if (!ended || !processes) printf("  %d threads and %d processes ended\n", ended, processes);
    return stuck || moved;
}

int main(int argc, char **argv) {
    GetTempPathA(MAX_PATH - 8, file);
    strcat(file, "turns");
    if (argc > 1 && !strcmp(argv[1], "ends")) {
        for (int i = 0; i < MOST; i++) start(i, i % KINDS);
        Sleep(30);
        ExitProcess(33);
    }
    CloseHandle(CreateFileA(file, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
    int bad = 0;
    if (argc < 2) bad = together() + turns();
    bad += stirred(argc < 2 ? 4000 : atof(argv[1]) * 1e3);
    if (wrong) printf("  FAILED: %ld calls had a wrong answer\n", wrong);
    bad += wrong != 0;
    DeleteFileA(file);
    printf("  many threads at once: %d of 4 failed\n", bad);
    return bad != 0;
}
