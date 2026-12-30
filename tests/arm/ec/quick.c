// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What has to stay true of the small functions of Windows that programs call all the time, whichever way they are made quick: that ARM64EC
// code and x86-64 code get the same answers of them, see the same locks and heaps, get a hook that a program sets, and that exceptions,
// stopped threads, callbacks and the way of rounding go through them. quick.exe and quickly.dll are of two kinds of code, and run.sh
// compares what both pairs say. Names of parts to run are the arguments; `names` lists the functions.
#include "quick.h"

__declspec(dllimport) const Side *side(void);
void start(const Side *other);
static const Side *sides[2];
static const char *volatile part = "the start";
static double seconds;
static DWORD WINAPI watchdog(void *p) { (void)p; Sleep(100000); printf("stuck in %s\n", part); fflush(stdout); ExitProcess(99); }

// ---- Hooks, as overlays and add-ons set them.
static void *targets[HOOKED];
static const struct { const char *dll, *name; } hooked[HOOKED] = {
    [H_PROCESS] = { "kernel32", "GetCurrentProcessId" }, [H_THREAD] = { "kernel32", "GetCurrentThreadId" }, [H_COUNTER] = { "kernel32", "QueryPerformanceCounter" }, [H_TICKS] = { "kernel32", "GetTickCount64" },
    [H_SLOT] = { "kernel32", "TlsGetValue" }, [H_ERROR] = { "kernel32", "SetLastError" }, [H_ALLOCATE] = { "kernel32", "HeapAlloc" }, [H_FREE] = { "kernel32", "HeapFree" }, [H_ENTER] = { "kernel32", "EnterCriticalSection" },
    [H_LEAVE] = { "kernel32", "LeaveCriticalSection" }, [H_EXCLUSIVE] = { "kernel32", "AcquireSRWLockExclusive" }, [H_SHARED] = { "kernel32", "AcquireSRWLockShared" }, [H_WAIT] = { "kernel32", "WaitForSingleObject" },
    [H_SET] = { "kernel32", "SetEvent" }, [H_LENGTH] = { "ucrtbase", "strlen" }, [H_UPPER] = { "ucrtbase", "toupper" }, [H_COPY] = { "ucrtbase", "memcpy" }, [H_COMPARE] = { "ucrtbase", "memcmp" }, [H_FLOOR] = { "ucrtbase", "floor" },
    [H_FIRST] = { "ucrtbase", "strchr" }, [H_WIDE] = { "ucrtbase", "wcslen" } };
static void write_code(void *at, const unsigned char *from, int n, int how) {
    DWORD old;
    if (how) { SIZE_T done; WriteProcessMemory(GetCurrentProcess(), at, from, n, &done); }
    else { VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old); for (int i = 0; i < n; i++) ((volatile unsigned char *)at)[i] = from[i]; VirtualProtect(at, n, old, &old); }
    FlushInstructionCache(GetCurrentProcess(), at, n);
}
// A page near the function, with a jump to anywhere: what a hook of five bytes needs.
static unsigned char *near_page(void *at) {
    SYSTEM_INFO i; GetSystemInfo(&i);
    for (ULONG_PTR d = 0x100000; d < 0x70000000; d += 0x100000) for (int s = 0; s < 2; s++) {
        void *p = VirtualAlloc((void *)(((ULONG_PTR)at + (s ? d : -d)) & ~0xFFFFull), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return 0;
}
static void jump_to(unsigned char *code, void *to) { static const unsigned char begin[] = { 0xFF, 0x25, 0, 0, 0, 0 }; for (int i = 0; i < 6; i++) code[i] = begin[i]; for (int i = 0; i < 8; i++) code[6 + i] = (unsigned char)((ULONG_PTR)to >> 8 * i); }
// jmp [rip]; mov rax, to; jmp rax; and jmp near.
static int make_hook(unsigned char *code, void *at, void *to, int kind) {
    if (kind == 0) { jump_to(code, to); return 14; }
    if (kind == 1) { code[0] = 0x48; code[1] = 0xB8; for (int i = 0; i < 8; i++) code[2 + i] = (unsigned char)((ULONG_PTR)to >> 8 * i); code[10] = 0xFF; code[11] = 0xE0; return 12; }
    static unsigned char *relay; static int used;
    LONG64 d = relay ? (LONG64)(relay - (unsigned char *)at) : 0;
    if (!relay || d > 0x7FFF0000 || d < -0x7FFF0000 || used > 200) { relay = near_page(at); used = 0; if (!relay) return 0; }
    unsigned char *r = relay + 16 * used++;
    jump_to(r, to); FlushInstructionCache(GetCurrentProcess(), r, 14);
    int distance = (int)(r - ((unsigned char *)at + 5)); code[0] = 0xE9; for (int i = 0; i < 4; i++) code[1 + i] = (unsigned char)(distance >> 8 * i);
    return 5;
}
static int said(int which, LONG64 want) {
    // By the import and by its address, from both kinds of code.
    LONG64 r[4] = { sides[0]->call(which), sides[1]->call(which), sides[0]->call_at(which, targets[which]), sides[1]->call_at(which, targets[which]) };
    int bad = 0; for (int i = 0; i < 4; i++) if (r[i] != want) bad |= 1 << i;
    return bad;
}
static void hook_all(const char *when, int warm) {
    for (int w = 0; w < HOOKED; w++) for (int to = 0; to < 2; to++) for (int kind = 0; kind < 3; kind++) {
        unsigned char code[16], was[16]; void *at = targets[w]; int bad[3] = { 0 };
        if (warm) for (int i = 0; i < (kind + to ? 2000 : w % 4 ? 30000 : 500000); i++) if (sides[0]->call(w) != 1 || sides[1]->call(w) != 1) bad[0] = 16;
        for (int i = 0; i < 16; i++) was[i] = ((unsigned char *)at)[i];
        int n = make_hook(code, at, sides[to]->replaced[w], kind);
        CHECK("a page near a function", n);
        if (!n) return;
        for (int again = 0; again < 2; again++) {
            write_code(at, code, n, again); bad[1] |= said(w, 2);
            write_code(at, was, n, again); bad[2] |= said(w, 1);
        }
        for (int i = 0; i < 3; i++) if (bad[i]) { printf("%s, %s of the %s, kind %d: the callers in %#x %s\n", hooked[w].name, when, to ? "library" : "program", kind, bad[i], i == 1 ? "missed the hook" : "got no right answer without it"); failures++; }
    }
}
// The import table of a module, in which the entry of this function becomes `to`. Its old value is given.
static void *import(HMODULE m, const char *name, void *to) {
    char *base = (char *)m; IMAGE_NT_HEADERS *h = (void *)(base + ((IMAGE_DOS_HEADER *)m)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (void *)(base + h->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    void *was = 0;
    for (; d->Name; d++) {
        ULONG64 *names = (void *)(base + d->OriginalFirstThunk); void **slots = (void *)(base + d->FirstThunk);
        for (; *names; names++, slots++) if (!(*names >> 63) && !strcmp(((IMAGE_IMPORT_BY_NAME *)(base + *names))->Name, name)) {
            DWORD old; VirtualProtect(slots, 8, PAGE_READWRITE, &old); was = *slots; *slots = to; VirtualProtect(slots, 8, old, &old);
        }
    }
    return was;
}
static void imports(void) {
    HMODULE modules[2] = { GetModuleHandleA(0), GetModuleHandleA("quickly.dll") };
    static const int some[] = { H_PROCESS, H_COUNTER, H_SLOT, H_LENGTH, H_FLOOR, H_EXCLUSIVE };
    for (int k = 0; k < 6; k++) for (int m = 0; m < 2; m++) for (int to = 0; to < 2; to++) {
        int w = some[k]; void *was = import(modules[m], hooked[w].name, sides[to]->replaced[w]);
        LONG64 r = 0, others = 0;
        if (was) { r = sides[m]->call(w); others = sides[!m]->call(w); import(modules[m], hooked[w].name, was); }
        if (r != 2 || others != 1 || sides[m]->call(w) != 1) { printf("%s in the import table of the %s: %lld, the other module %lld\n", hooked[w].name, m ? "library" : "program", r, others); failures++; }
    }
}
static Runner runners[8];
static void begin(Runner *r, unsigned (__stdcall *f)(void *), int which) { memset(r, 0, sizeof *r); r->which = which; r->thread = (HANDLE)_beginthreadex(0, 0, f, r, 0, 0); }
static void hook_running(void) {
    static const int some[] = { H_PROCESS, H_TICKS, H_LENGTH, H_FLOOR };
    for (int k = 0; k < 4; k++) {
        int w = some[k]; unsigned char code[16], was[16]; void *at = targets[w];
        for (int i = 0; i < 16; i++) was[i] = ((unsigned char *)at)[i];
        for (int i = 0; i < 4; i++) { begin(&runners[i], sides[i & 1]->watch, w); runners[i].ready = 1; }
        for (int i = 0; i < 4; i++) while (!runners[i].jobs) Sleep(0);
        for (int n = 0; n < 40; n++) {
            // The program that sets a hook stops the others, none of them in the bytes that it changes.
            for (int i = 0; i < 4; i++) for (;;) {
                SuspendThread(runners[i].thread); CONTEXT c = { 0 }; c.ContextFlags = CONTEXT_CONTROL; GetThreadContext(runners[i].thread, &c);
                if (c.Rip < (ULONG_PTR)at || c.Rip >= (ULONG_PTR)at + 16) break;
                ResumeThread(runners[i].thread); Sleep(0);
            }
            int size = make_hook(code, at, sides[n >> 1 & 1]->replaced[w], n / 4 % 3);
            write_code(at, n & 1 ? was : code, n & 1 ? 14 : size, 0);
            for (int i = 0; i < 4; i++) runners[i].ready = n & 1 ? 1 : 2;
            for (int i = 0; i < 4; i++) ResumeThread(runners[i].thread);
            LONG64 from[4]; for (int i = 0; i < 4; i++) from[i] = runners[i].rounds;
            for (int i = 0; i < 4; i++) for (int t = 0; t < 2000 && runners[i].rounds < from[i] + 200; t++) Sleep(n & 3 ? 0 : 1);
        }
        for (int i = 0; i < 4; i++) { runners[i].stop = 1; WaitForSingleObject(runners[i].thread, INFINITE); CloseHandle(runners[i].thread); SAME("calls that a hook came to while they went on", runners[i].bad, 0); CHECK("threads that went on", runners[i].rounds > 1000); }
        SAME("the function without its hook", said(w, 1), 0);
    }
}
static void hooks_first(void) { hook_all("before many calls", 0); imports(); }
static void hooks_later(void) { hook_all("after many calls", 1); imports(); hook_running(); }

// ---- The same answers.
static const char *const other_names[][2] = { { "RtlAllocateHeap", "HeapAlloc" }, { "RtlFreeHeap", "HeapFree" }, { "RtlReAllocateHeap", "HeapReAlloc" }, { "RtlSizeHeap", "HeapSize" } };
static void answers(void) {
    static Answers first, now; static void *given[MOST]; int ways = 0, count = 0;
    static const char *const dlls[] = { "kernel32.dll", "kernelbase.dll", "ntdll.dll", "ucrtbase.dll", "msvcrt.dll", "msvcr100.dll", "msvcr120.dll", "vcruntime140.dll" };
    const char *const *names = sides[0]->names; while (names[count]) count++;
    for (int s = 0; s < 2; s++) for (int way = -2; way < 8; way++) {
        const char *say = way == -2 ? "called by its import" : way == -1 ? "by the other side's pointer" : dlls[way];
        memset(given, 0, sizeof given);
        if (way == -1) { sides[!s]->answers(given, &now, 0, ""); memcpy(given, sides[!s]->addresses, sizeof given); }
        if (way >= 0) {
            HMODULE m = LoadLibraryA(dlls[way]); CHECK(dlls[way], m);
            for (int i = 0; i < count; i++) {
                const char *n = names[i];
                // What malloc of one C runtime gave belongs to that one.
                if (way != 3 && (!strcmp(n, "malloc") || !strcmp(n, "free") || !strcmp(n, "realloc"))) continue;
                given[i] = (void *)GetProcAddress(m, n);
                for (int k = 0; k < 4 && !given[i]; k++) if (!strcmp(n, other_names[k][0])) given[i] = (void *)GetProcAddress(m, other_names[k][1]);
                if (!given[i] && !strncmp(n, "Rtl", 3) && strcmp(n, "RtlGetLastWin32Error") && strcmp(n, "RtlSetLastWin32Error") && !strstr(n, "Address") && !strstr(n, "RunOnce")) given[i] = (void *)GetProcAddress(m, n + 3);
            }
        }
        sides[s]->answers(way == -2 ? 0 : given, &now, 1, say);
        if (now.bad) { printf("%d wrong answers to the %s, %s\n", now.bad, s ? "library" : "program", say); failures++; }
        if (!s && way == -2) first = now;
        for (int i = 0; i < count; i++) if (now.asked[i]) {
            ways++;
            // Without a runtime around it there is no errno to ask for, and no handler for what isn't right.
            if (now.asked[i] == first.asked[i] && now.hash[i] != first.hash[i]) { printf("%s answers the %s otherwise, %s\n", names[i], s ? "library" : "program", say); failures++; }
        }
    }
    ULONG64 all = 0; for (int i = 0; i < count; i++) all = (all ^ first.hash[i]) * 0x100000001B3ull;
    printf("%d functions, asked in %d ways: %016llx\n", count, ways, all);
}

// ---- The same objects.
static void shared(void) {
    static const char *const what[] = { "a section", "a slim lock", "a queue with a section", "a queue with a slim lock", "an event", "a semaphore", "a mutex", "things done once", "blocks of a heap", "blocks of the C runtime", "an address", "events back and forth", "slots, errors and blocks of a thread" };
    static char room[2][256] __attribute__((aligned(16))); static Shared s;
    for (int odd = 0; odd < 2; odd++) for (int job = 0; job < JOBS; job++) {
        // Once more with locks that lie across 16 bytes, which x86-64 code may do.
        if (odd && job > BUFFER_SLIM) break;
        memset(&s, 0, sizeof s); s.job = job; s.turns = job == PINGPONG || job == EVENT || job == SEMAPHORE || job == MUTEX ? 1200 : job == HEAP || job == C_HEAP ? 12000 : 4000;
        s.section = (void *)(room[0] + (odd ? 6 : 0)); s.lock = (void *)(room[1] + (odd ? 12 : 0)); s.lock->Ptr = 0; InitializeCriticalSection(s.section);
        s.go = CreateEventW(0, TRUE, FALSE, 0); s.event = CreateEventW(0, FALSE, TRUE, 0); s.semaphore = CreateSemaphoreW(0, 2, 2, 0); s.mutex = CreateMutexW(0, FALSE, 0); s.heap = HeapCreate(0, 0, 0);
        for (int i = 0; i < 4; i++) s.sets[i] = CreateEventW(0, FALSE, FALSE, 0);
        if (job == SLOTS) for (int i = 0; i < 90; i++) s.slot[i] = TlsAlloc();
        Worker w[THREADS]; HANDLE t[THREADS];
        for (int i = 0; i < THREADS; i++) { w[i] = (Worker){ &s, sides[!(i & 1)], i, 0 }; t[i] = (HANDLE)_beginthreadex(0, 0, sides[i & 1]->work, &w[i], 0, 0); }
        SetEvent(s.go);
        if (WaitForMultipleObjects(THREADS, t, TRUE, 40000) != WAIT_OBJECT_0) { printf("%s: threads are stuck, %ld wrong from line %ld on\n", what[job], s.wrong, s.line); fflush(stdout); ExitProcess(98); }
        for (int i = 0; i < THREADS; i++) CloseHandle(t[i]);
        LONG64 turns = (LONG64)s.turns * THREADS;
        if (s.wrong) { printf("%s%s: %ld wrong, the first in side.c:%ld\n", what[job], odd ? ", across 16 bytes" : "", s.wrong, s.line); failures++; }
        if (job == SECTION || job == EVENT || job == MUTEX || job == ADDRESS) { SAME(what[job], s.plain, turns); SAME(what[job], s.twin, turns); }
        if (job == SLIM) { LONG64 n = 0; for (int me = 0; me < THREADS; me++) for (int i = 0; i < s.turns; i++) n += (i + me) % 3 == 0; SAME(what[job], s.plain, n); SAME(what[job], s.twin, n); }
        if (job == SEMAPHORE) SAME(what[job], s.plain, turns);
        if (job == BUFFER || job == BUFFER_SLIM) { SAME(what[job], s.plain, turns / 4); SAME(what[job], s.queue, 0); SAME(what[job], s.produced, turns / 8); SAME(what[job], s.consumed, turns / 8); }
        if (job == ONCE) for (int i = 0; i < ONCES; i++) SAME(what[job], s.began[i], 1);
        if (job == PINGPONG) { SAME(what[job], s.plain, s.turns / 2); SAME(what[job], s.twin, s.turns / 2); }
        if (job == HEAP) CHECK("the heap after it", HeapValidate(s.heap, 0, 0));
        if (job == C_HEAP) CHECK("the C runtime's heap after it", HeapValidate(GetProcessHeap(), 0, 0));
        SAME(what[job], s.section->LockCount, -1); SAME(what[job], s.lock->Ptr, 0); SAME(what[job], s.inside, 0);
        if (job == SLOTS) for (int i = 0; i < 90; i++) TlsFree(s.slot[i]);
        if (job == C_HEAP) for (int i = 0; i < 64; i++) free(s.blocks[i]);
        DeleteCriticalSection(s.section); HeapDestroy(s.heap); CloseHandle(s.go); CloseHandle(s.event); CloseHandle(s.semaphore); CloseHandle(s.mutex); for (int i = 0; i < 4; i++) CloseHandle(s.sets[i]);
    }
}

// ---- Exceptions.
static const char *const fault_names[] = { "strlen", "wcslen", "strcmp", "memchr", "memcpy from", "memcpy to", "memset", "strcpy", "EnterCriticalSection", "TryEnterCriticalSection", "AcquireSRWLockExclusive", "AcquireSRWLockShared",
    "QueryPerformanceCounter", "modf", "InitOnceExecuteOnce", "qsort", "bsearch" };
static void fault(int which, void *bad, int outer, int in, int first, int kind) {
    Seen s = { 0 }; const Side *a = sides[outer], *b = sides[in];
    ULONG_PTR low, high; GetCurrentThreadStackLimits(&low, &high);
    void *h = AddVectoredExceptionHandler(1, sides[first]->vectored); sides[first]->look(&s, 0);
    int r = a->guard(b, which, bad, &s);
    sides[first]->look(0, 0); RemoveVectoredExceptionHandler(h);
    int ok = r == -(which * 7 + 1) && s.vectored == 1 && s.filtered == 2 && s.finished == 3 && s.code == STATUS_ACCESS_VIOLATION && s.count == 2 && !s.flags && s.thread == GetCurrentThreadId();
    // Those who report a crash say the module that it was in.
    void *base = 0; RtlPcToFileHeader((void *)s.rip, &base);
    int where = s.at >= (ULONG_PTR)bad && s.at < (ULONG_PTR)bad + 64, place = base && s.rip == s.address && s.rsp > low && s.rsp < high;
    if (!ok || !where || !place || !s.found || !s.walked || (kind >= 0 && s.kind != (ULONG64)kind)) {
        printf("%s with a pointer to %p, by the %s for the %s: result %d, code %#lx, steps %d %d %d, kind %llu at %#llx, Rip %#llx (in a module %d, ExceptionAddress %#llx), Rsp %#llx of %#llx to %#llx, in a trace %d, in a walk %d\n", fault_names[which], bad,
            in ? "library" : "program", outer ? "library" : "program", r, s.code, s.vectored, s.filtered, s.finished, s.kind, s.at, s.rip, base != 0, s.address, s.rsp, (ULONG64)low, (ULONG64)high, s.found, s.walked);
        failures++;
    }
}
static void faults(void) {
    unsigned char *pages = VirtualAlloc(0, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); DWORD old; int count = 0;
    VirtualProtect(pages + 0x4000, 0x1000, PAGE_NOACCESS, &old); VirtualProtect(pages + 0x8000, 0x1000, PAGE_READONLY, &old);
    for (int w = 0; w < FAULTS; w++) for (int k = 0; k < 8; k++) {
        int locks = w >= F_ENTER && w <= F_SHARED, writes = w == F_WRITE || w == F_FILL || w == F_STRCPY || w == F_COUNTER || w == F_MODF;
        fault(w, (void *)0x20, k & 1, k >> 1 & 1, k >> 2, locks ? -1 : writes); fault(w, pages + 0x4000, k & 1, k >> 1 & 1, k >> 2, locks ? -1 : writes); count += 2;
        if (writes || w == F_EXCLUSIVE) { fault(w, pages + 0x8000, k & 1, k >> 1 & 1, k >> 2, 1); count++; }
    }
    // A handler that makes the memory be there, and the function goes on, as with programs that watch what is written.
    for (int w = 0; w < FAULTS; w++) for (int k = 0; k < 4; k++) for (int read_only = 0; read_only < 2; read_only++) {
        unsigned char *page = pages + 0xC000; Seen s = { 0 }; void *mend = page; const Side *a = sides[k & 1], *b = sides[k >> 1];
        VirtualProtect(page, 0x1000, PAGE_READWRITE, &old); memset(page, 0, 0x1000); if (w == F_ENTER || w == F_TRY) InitializeCriticalSection((void *)page);
        int want = b->inner(w, page, &s);
        memset(page, 0, 0x1000); if (w == F_ENTER || w == F_TRY) InitializeCriticalSection((void *)page);
        memset(&s, 0, sizeof s); void *h = AddVectoredExceptionHandler(1, a->vectored);
        VirtualProtect(page, 0x1000, read_only ? PAGE_READONLY : PAGE_NOACCESS, &old);
        a->look(&s, &mend); int got = b->inner(w, page, &s); a->look(0, 0); RemoveVectoredExceptionHandler(h);
        VirtualProtect(page, 0x1000, PAGE_READWRITE, &old);
        int good = got == want && (s.vectored == 1 || read_only);
        if (w == F_ENTER || w == F_TRY) good &= ((CRITICAL_SECTION *)page)->RecursionCount == 1;
        if (w == F_EXCLUSIVE || w == F_SHARED) good &= *(ULONG64 *)page != 0;
        if (w == F_WRITE || w == F_STRCPY) good &= !memcmp(page, "some text", 10);
        if (w == F_COUNTER) good &= *(ULONG64 *)page != 0;
        if (w == F_MODF) good &= *(double *)page == 2;
        if (!good) { printf("%s that goes on after a handler of the %s: %d and not %d, handled %d\n", fault_names[w], k & 1 ? "library" : "program", got, want, s.vectored); failures++; }
        count++;
    }
    VirtualFree(pages, 0, MEM_RELEASE);
    for (int from = 0; from < 6; from++) for (int how = 0; how < 2; how++) for (int k = 0; k < 4; k++) {
        static const char *const what[] = { "qsort", "bsearch", "qsort_s", "bsearch_s", "InitOnceExecuteOnce", "EnumSystemLocalesEx" };
        int r = sides[k & 1]->leave(sides[k >> 1], how, from); count++;
        if (r != 40 * 100 + 40) { printf("%s out of a callback of %s, %s by the %s: %d and not 4040\n", how ? "longjmp" : "an exception", what[from], k & 1 ? "of the library" : "of the program", k >> 1 ? "library" : "program", r); failures++; }
    }
    for (int from = 0; from < 3; from++) for (int k = 0; k < 2; k++) SAME("C++ exceptions out of a callback", sides[k]->thrown(from), 20);
    printf("%d faults and ways out\n", count);
}

// ---- Threads that are stopped anywhere.
static void stops(void) {
    // Six that do all, with calls to them queued, and two whose registers are known.
    unsigned (__stdcall *const what[8])(void *) = { sides[0]->run, sides[1]->run, sides[0]->run, sides[1]->run, sides[0]->run, sides[1]->run, sides[0]->hold, sides[1]->hold };
    LONG queued[8] = { 0 }; int lost = 0, outside = 0, no_module = 0, stops_ = 0, unknown = 0; ULONG64 example[2] = { 0 };
    for (int i = 0; i < 8; i++) begin(&runners[i], what[i], i == 4 || i == 5);
    for (int i = 0; i < 8; i++) while (!runners[i].ready) Sleep(0);
    LONG64 from[8]; for (int i = 0; i < 8; i++) from[i] = runners[i].rounds;
    ULONGLONG until = GetTickCount64() + (ULONGLONG)(seconds * 1000);
    // QUICK_NO_SET: for a build whose SetThreadContext is known to go wrong.
    unsigned v = 99; int sets = !getenv("QUICK_NO_SET");
    while (GetTickCount64() < until) {
        v ^= v << 13; v ^= v >> 17; v ^= v << 5;
        int i = v & 7; Runner *r = &runners[i];
        if (i < 4 && (v & 0x300) == 0 && QueueUserAPC(sides[v >> 12 & 1]->apc, r->thread, (ULONG_PTR)r)) queued[i]++;
        SAME("SuspendThread", SuspendThread(r->thread), 0);
        CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL;
        CHECK("GetThreadContext", GetThreadContext(r->thread, &c));
        stops_++;
        void *base = 0;
        if (c.Rsp <= r->low || c.Rsp >= r->high) outside++;
        // In a helper that the loader gives ARM64EC code it is in none.
        if (!RtlPcToFileHeader((void *)c.Rip, &base) || !base) no_module++;
        // The two that hold registers have no way of theirs to be unwound.
        if (i < 6 && !sides[0]->walk(&c, (void *)what[i])) {
            ULONG64 b = 0; PRUNTIME_FUNCTION e = RtlLookupFunctionEntry(c.Rip, &b, 0), g = RtlLookupFunctionEntry((ULONG64)what[i], &b, 0);
            if (e != g) { lost++; example[0] = c.Rip; }
        }
        if (i == 6 + sides[1]->ec && c.R12 != HELD) { unknown++; example[1] = c.Rip; }
        if (sets && v & 0x400) CHECK("SetThreadContext", SetThreadContext(r->thread, &c));
        if ((v & 0xF000) == 0) Sleep(1);
        SAME("ResumeThread", ResumeThread(r->thread), 1);
        if (v & 0x800) SwitchToThread();
    }
    for (int i = 0; i < 8; i++) runners[i].stop = 1;
    for (int i = 0; i < 8; i++) {
        DWORD code = 0; WaitForSingleObject(runners[i].thread, INFINITE); GetExitCodeThread(runners[i].thread, &code); CloseHandle(runners[i].thread);
        SAME("the end of a thread that was stopped", code, 7); SAME("the threads' own counts", runners[i].bad, 0); if (runners[i].bad) printf("the first in side.c:%ld\n", runners[i].done);
        CHECK("that it went on", runners[i].rounds > from[i] + 1000); if (i < 4) SAME("calls that were queued", runners[i].jobs, queued[i]);
    }
    CHECK("enough stops", stops_ > 1000 * seconds);
    SAME("stack pointers outside of the stack", outside, 0);
    fprintf(stderr, "%d stops, %d of them where no module is\n", stops_, no_module);
    if (lost) printf("%d of %d walks from where a thread was stopped don't get to its function, from %#llx for one\n", lost, stops_, example[0]);
    // Between two rounds of a million calls they are others.
    if (unknown > 5) printf("%d of %d times x19 wasn't in R12, at %#llx for one\n", unknown, stops_, example[1]);
    failures += (lost != 0) + (unknown > 5);
    // Threads that end in the middle of it: by TerminateThread, and by another place to go on at.
    for (int i = 0; i < 40; i++) {
        Runner *r = &runners[0]; const Side *s = sides[i & 1], *t = sides[i >> 1 & 1]; DWORD code = 0;
        begin(r, s->run, 1); while (!r->ready) Sleep(0);
        for (int n = 0; n < i * 50; n++) YieldProcessor();
        if (i & 4) CHECK("TerminateThread", TerminateThread(r->thread, 99));
        else {
            CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_FULL;
            SuspendThread(r->thread); CHECK("GetThreadContext", GetThreadContext(r->thread, &c));
            c.Rip = (ULONG_PTR)t->elsewhere; c.Rsp = ((c.Rsp - 256) & ~15ull) - (t->ec ? 0 : 8);
            CHECK("SetThreadContext", SetThreadContext(r->thread, &c)); ResumeThread(r->thread);
        }
        SAME("a thread that ends in the middle", WaitForSingleObject(r->thread, 10000), 0); GetExitCodeThread(r->thread, &code); CloseHandle(r->thread);
        SAME("its exit code", code, i & 4 ? 99 : 78);
    }
    SAME("what is left of the functions", said(H_THREAD, 1) | said(H_ALLOCATE, 1) | said(H_ENTER, 1), 0);
}

static void callbacks(void) {
    for (int k = 0; k < 4; k++) { int line = 0; SAME("callbacks", sides[k & 1]->callbacks(sides[k >> 1], &line), 0); if (line) printf("the last in side.c:%d, by the %s of the %s\n", line, k & 1 ? "library" : "program", k >> 1 ? "library" : "program"); }
    SAME("DllMain", sides[1]->loads[DLL_PROCESS_ATTACH], 1); SAME("callbacks of the library's threads", sides[1]->loads[4 + DLL_PROCESS_ATTACH], 1); SAME("those of the program's", sides[0]->loads[4 + DLL_PROCESS_ATTACH], 1);
}
static void rounding(void) {
    for (int k = 0; k < 4; k++) { int line = 0; SAME("the way of rounding", sides[k & 1]->rounding(sides[k >> 1], &line), 0); if (line) printf("the last in side.c:%d, by the %s with the %s\n", line, k & 1 ? "library" : "program", k >> 1 ? "library" : "program"); }
}

// ---- x86-64 code that a program writes over some that ran, without FlushInstructionCache, and breakpoints in the debug registers. The functions are
// called by their addresses, so that the compiler doesn't do their work itself.
static int written(int how, unsigned char *at) {
    static const unsigned char two[8] = { 0xB8, 2, 0, 0, 0, 0xC3, 0, 0 }; static unsigned char many[0x3000];
    HMODULE crt = GetModuleHandleA("ucrtbase.dll"), nt = GetModuleHandleA("ntdll.dll");
    static const char *const names[] = { "memcpy", "memmove", "memcpy_s", "strcpy", "strncpy", "memset", "RtlFillMemory", "RtlZeroMemory", "memcpy" };
    void *f = (void *)GetProcAddress(how == 6 || how == 7 ? nt : crt, names[how]);
    if (how < 2) ((void *(*)(void *, const void *, size_t))f)(at, two, 6);
    else if (how == 2) ((int (*)(void *, size_t, const void *, size_t))f)(at, 6, two, 6);
    // Only the number's lowest byte: a text ends at a zero.
    else if (how == 3) ((char *(*)(char *, const char *))f)((char *)at + 1, "\2");
    else if (how == 4) ((char *(*)(char *, const char *, size_t))f)((char *)at + 1, "\2", 4);
    else if (how == 5) ((void *(*)(void *, int, size_t))f)(at + 1, 0, 4);
    else if (how == 6) ((void (*)(void *, size_t, int))f)(at + 1, 4, 0);
    else if (how == 7) ((void (*)(void *, size_t))f)(at + 1, 4);
    // Among many bytes, where the code is on the middle page.
    else { unsigned char *begins = at - 0x1800; for (int i = 0; i < 6; i++) many[0x1800 + i] = two[i]; ((void *(*)(void *, const void *, size_t))f)(begins, many, sizeof many); }
    return how >= 5 && how <= 7 ? 0 : 2;
}
static volatile LONG broke, may_copy;
static LONG CALLBACK breaks(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    broke++; e->ContextRecord->Dr7 = 0; e->ContextRecord->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static DWORD WINAPI copies(void *f) { char from[16] = "a", to[16]; while (!may_copy) Sleep(1); ((void *(*)(void *, const void *, size_t))f)(to, from, 16); return 0; }
static void code(void) {
    for (int how = 0; how < 9; how++) {
        unsigned char *page = VirtualAlloc(0, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE), *at = page + 0x1800;
        static const unsigned char one[6] = { 0xB8, 1, 0, 0, 0, 0xC3 }; for (int i = 0; i < 6; i++) ((volatile unsigned char *)at)[i] = one[i];
        SAME("code that ran", ((int (*)(void))at)(), 1);
        int wanted = written(how, at), is = ((int (*)(void))at)(); if (is != wanted) printf("the way %d of writing over code\n", how);
        SAME("code that was written over it", is, wanted);
        VirtualFree(page, 0, MEM_RELEASE);
    }
    void *copy = (void *)GetProcAddress(GetModuleHandleA("ucrtbase.dll"), "memcpy"), *handler = AddVectoredExceptionHandler(1, breaks);
    HANDLE thread = CreateThread(0, 0, copies, copy, 0, 0); Sleep(20); SuspendThread(thread);
    CONTEXT c = { .ContextFlags = CONTEXT_DEBUG_REGISTERS }; c.Dr0 = (DWORD64)copy; c.Dr7 = 1; SetThreadContext(thread, &c); ResumeThread(thread); may_copy = 1;
    WaitForSingleObject(thread, 10000); CloseHandle(thread); RemoveVectoredExceptionHandler(handler);
    SAME("a breakpoint of the debug registers", broke, 1);
}

int main(int argc, char **argv) {
    static const struct { const char *name; void (*run)(void); } parts[] = { { "hooks", hooks_first }, { "answers", answers }, { "shared", shared }, { "faults", faults }, { "stops", stops }, { "callbacks", callbacks }, { "rounding", rounding }, { "code", code }, { "hooked", hooks_later } };
    setvbuf(stdout, 0, _IONBF, 0);
    sides[0] = &mine; sides[1] = side(); start(sides[1]);
    if (argc > 1 && !strcmp(argv[1], "names")) { for (int i = 0; mine.names[i]; i++) puts(mine.names[i]); return 0; }
    char how[16]; seconds = GetEnvironmentVariableA("QUICK_SECONDS", how, sizeof how) ? atof(how) : 3;
    CloseHandle(CreateThread(0, 0, watchdog, 0, 0, 0));
    for (int i = 0; i < HOOKED; i++) targets[i] = (void *)GetProcAddress(GetModuleHandleA(hooked[i].dll), hooked[i].name);
    for (int i = 0; i < 9; i++) {
        int wanted = argc < 2; for (int k = 1; k < argc; k++) wanted |= !strcmp(argv[k], parts[i].name);
        if (!wanted) continue;
        int before = failures; ULONGLONG t = GetTickCount64(); part = parts[i].name; parts[i].run();
        fprintf(stderr, "%s took %llu ms\n", part, GetTickCount64() - t);
        printf("%s: %d wrong\n", part, failures - before);
    }
    printf("quick: %d wrong\n", failures);
    return failures != 0;
}
