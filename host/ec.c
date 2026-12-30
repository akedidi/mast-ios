// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// host/ec.c: how a program goes from x86-64 code to ARM64EC code and back, what stops the latter, and its pages, see ec.s.
//
// The host runs x86-64 programs without the right to run memory that nobody signed, and only memory that was mapped for a translator
// can be run. So a page of ARM64EC code becomes one of those once its bytes are what they will be, and an ordinary one again before it is
// changed.

#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <pthread/introspection.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

#include "host/arm.h"
#include "host/ec.h"
#include "host/state.h"
#include "build/quick.h"

#define F(t, at) (*(uint64_t *)((t) + (at)))
#define ALTERNATE 0x10000
// `blr x16`, by which a thunk calls x86-64 code. In front of a function is where its thunk is, whose lowest bit says so.
#define CALLED_FROM_THUNK 0xD63F0200

extern void mast_show_time(uint64_t page);   // host/tape.c
extern uint64_t mast_span_quick(uint64_t thread, uint64_t at, uint64_t size, uint64_t need);
extern int mast_arm_replace(uint64_t at, uint64_t size);
extern uint32_t *mast_arm_unfit(uint32_t *w, uint32_t *p, uint32_t *end, uint32_t *instead);
extern char mast_ec_enters[], mast_ec_filled[], mast_ec_entered[], mast_ec_helpers[], mast_ec_looks[], mast_ec_looked[], mast_ec_plain[],
    mast_ec_again[], mast_ec_left[], mast_ec_end[], mast_ec_short_enters[], mast_ec_short_entered[];
extern char mast_ec_thunk_begins[], mast_ec_thunk_returns[], mast_ec_thunk_ends[];
extern char mast_ec_check[], mast_ec_return[], mast_ec_information[];
extern uint64_t mast_counter_rate(void);
extern __thread uint64_t bridge_current;       // host/bridge.c
// What ECQ of ec-quick.h made: the functions, and a record of each.
extern char mast_ec_slow[], mast_ec_slow_ends[], mast_ec_finish[];
extern char quick_begins[] __asm("section$start$__TEXT$__mast_ecq"), quick_ends[] __asm("section$end$__TEXT$__mast_ecq");
typedef struct { const char *name; char *function; } Quick;
extern const Quick quicks[] __asm("section$start$__DATA$__mast_ecq"), quicks_end[] __asm("section$end$__DATA$__mast_ecq");

// A bit for each page of 4 KB that has ARM64EC code, 1 for those of the lowest addresses.
uint8_t *mast_ec_map;
// Where the program's memory has the thunk for functions that have none.
uint64_t mast_ec_thunk;
// The exports with ARM64 versions, see mast_ec_check, and by how many bits the counter of rdtsc is ahead of the Mac's.
// `first` is what the export begins with, and `begins` the same but for one that nobody may call directly now, see mast_ec_breaks.
typedef struct { uint64_t export, begins, function, first; } Export;
#define EXPORTS (1u << EC_QUICK_BITS)
#define EXPORTS_BEHIND 512
Export *mast_ec_quick;
// The table of the program's pages, with what each may, and of those that have translated code.
uint64_t mast_ec_pages;
uint32_t mast_ec_ahead;
static pthread_key_t key;

static int is_ec(uint64_t at) { return at >> 47 == 0 && mast_ec_map[at >> 15] >> (at >> 12 & 7) & 1; }

// The Mac's code calls the program's functions by their own addresses. Those of x86-64 are no code to the processor, so each such call is
// a fault, and Mast makes a call of the program's of it, with the function's types and with objects that the program knows, see on_fault in
// bridge.c. ARM64EC code would just run. But the Mac says for each thread whether it runs memory of a translator's or writes to it, and all
// ARM64EC code is in such: while a thread runs the Mac's code it is the latter, and these calls are faults too.
int mast_ec_here;
static __thread int side_now;
static pthread_introspection_hook_t hook_before;
int mast_ec_side(int side) {
    int was = side_now;
    side_now = side;
    pthread_jit_write_protect_np(side != EC_OUTSIDE);
    return was;
}
int mast_ec_at(uint64_t at) { return mast_ec_here && is_ec(at); }
int mast_ec_bound(void) { return side_now == EC_OUTSIDE; }
// Threads that the Mac's code makes run nothing else. Those of the program come from host/threads.s, which says so.
static void thread_event(unsigned event, pthread_t thread, void *at, size_t size) {
    if (event == PTHREAD_INTROSPECTION_THREAD_START) mast_ec_side(EC_OUTSIDE);
    if (hook_before) hook_before(event, thread, at, size);
}
void mast_ec_begin(void) { mast_ec_back(EC_INSIDE); }

static void done_with(void *stack) {
    stack_t off = { .ss_flags = SS_DISABLE };
    sigaltstack(&off, NULL);
    void *page = ((void **)stack)[1];
    if (page) munmap(page, 4096);
    munmap(stack, ALTERNATE + 4096);
}
static uint64_t mine(void) { uint64_t *p = pthread_getspecific(key); return p ? *p : 0; }

// Once in each thread, as in arm.c: a stack for signals, since the program's may be at its end.
void mast_ec_ready(uint64_t t) {
    uint64_t *p = mmap(NULL, ALTERNATE + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) abort();
    *p = t;
    pthread_setspecific(key, p);
    stack_t s = { .ss_sp = (char *)p + 4096, .ss_size = ALTERNATE };
    sigaltstack(&s, NULL);
    F(F(t, 0x308), EC_TEB_THREAD) = t;
    bridge_current = t;
    mast_ec_pages = F(t, CPU_PAGES);
    F(t, E_READY) = 1;
}

// How real numbers are rounded and what they ran into, which x86-64 has in MXCSR and ARM64 in two registers: the ways to round up and
// down have each other's numbers, and the denormal operand, between the first two marks there, is the last here. What stops the
// program at a mark stays off, as Windows has it.
static uint64_t control_of(uint64_t mxcsr) { return (mxcsr >> 13 & 1) << 23 | (mxcsr >> 14 & 1) << 22 | (mxcsr >> 15 & 1) << 24; }
static uint64_t marks_of(uint64_t mxcsr) { return (mxcsr & 1) | (mxcsr >> 1 & 1) << 7 | (mxcsr >> 2 & 15) << 1; }
void mast_ec_took(uint64_t t) {
    // It was sent out again before it ran an instruction apart.
    if (F(t, E_BACK)) { F(t, RIP) = F(t, E_ONE) = F(t, E_BACK) - 4; F(t, E_BACK) = 0; }
    uint64_t mxcsr = F(t, CPU_MXCSR), control = F(t, E_FPCR), marks = F(t, E_FPSR);
    F(t, E_HAS) = marks & EC_MARKS;
    if ((control & 0x1C00000) != control_of(mxcsr)) mxcsr = (mxcsr & ~0xE000ull) | (control >> 23 & 1) << 13 | (control >> 22 & 1) << 14 | (control >> 24 & 1) << 15;
    F(t, CPU_MXCSR) = (mxcsr & ~63ull) | (marks & 1) | (marks >> 7 & 1) << 1 | (marks >> 1 & 15) << 2;
}

// Mast's functions that ARM64EC code calls without a crossing, see ec-quick.h.

static int in_quick(uint64_t pc) { return pc >= (uint64_t)quick_begins && pc < (uint64_t)quick_ends; }
static int by_name(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

// Two words of a thread's at the same place don't compile: a case may stand here only once. 0x11D0 is the runtime's E_BEGINS.
__attribute__((unused)) static void each_has_its_own_place(int at) {
    switch (at) {
    case E_HOST: case E_RUNS: case E_READY: case E_WHAT: case E_RETURN: case E_FPCR: case E_FPSR: case E_LAST: case E_LAST + 8: case E_LAST + 16:
    case 0x11D0: case E_ONE: case E_BACK: case E_LATER: case E_HAS: return;
    }
}

// The addresses of any thread's breakpoints in debug registers, which only translated code stops at.
static uint64_t breaks[15], breaks_count;
static pthread_mutex_t breaks_lock = PTHREAD_MUTEX_INITIALIZER;
// What a function with one goes the slow way by: none begins with this, as the first byte is no instruction in 64-bit code.
#define BROKEN 0x0606060606060606ull
static uint64_t begins_now(uint64_t export, uint64_t first) {
    // No such function is longer than this. That the next one may have to go the slow way too does no harm.
    for (uint64_t i = 0; i < breaks_count; i++) if (breaks[i] - export < 1024) return BROKEN;
    return first;
}
// The list of them is another one now.
uint64_t mast_ec_breaks(const uint64_t *list, uint64_t count) {
    if (!mast_ec_quick) return 0;
    pthread_mutex_lock(&breaks_lock);
    breaks_count = count < 15 ? count : 15;
    memcpy(breaks, list, breaks_count * 8);
    for (Export *e = mast_ec_quick; e < mast_ec_quick + EXPORTS + EXPORTS_BEHIND; e++)
        if (e->export) __atomic_store_n(&e->begins, begins_now(e->export, e->first), __ATOMIC_RELAXED);
    pthread_mutex_unlock(&breaks_lock);
    return 1;
}

// One of Mast's own DLLs is in the process, which stays: its exports with an ARM64 version go into the table. What they begin with is from the
// signature table and not from memory, where a hook may be already.
uint64_t mast_ec_library(uint64_t base) {
    const uint8_t *b = (const uint8_t *)base;
    uint32_t place = *(uint32_t *)(b + *(uint32_t *)(b + 60) + 24 + 112), size = *(uint32_t *)(b + *(uint32_t *)(b + 60) + 24 + 116);
    if (!place || !mast_ec_quick) return 0;
    const uint32_t *exports = (const uint32_t *)(b + place);
    uint32_t count = exports[6];
    const uint32_t *functions = (const uint32_t *)(b + exports[7]), *names = (const uint32_t *)(b + exports[8]);
    const uint16_t *numbers = (const uint16_t *)(b + exports[9]);
    uint64_t found = 0;
    pthread_mutex_lock(&breaks_lock);
    for (const Quick *q = quicks; q < quicks_end; q++) {
        uint32_t low = 0, high = count;
        while (low < high) { uint32_t i = (low + high) / 2; if (strcmp((const char *)b + names[i], q->name) < 0) low = i + 1; else high = i; }
        if (low == count || strcmp((const char *)b + names[low], q->name)) continue;
        uint32_t at = functions[numbers[low]];
        // It is another DLL's, which comes here itself.
        if (at >= place && at < place + size) continue;
        uint64_t export = base + at;
        const Begins *begins = bsearch(&q->name, quick_begin, sizeof quick_begin / sizeof *quick_begin, sizeof *quick_begin, by_name);
        Export *e = mast_ec_quick + ((export ^ export >> EC_QUICK_BITS) >> 5 & (EXPORTS - 1));
        while (e->export && e->export != export) e++;
        // The last place stays empty, where every search ends.
        if (e->export || e + 1 >= mast_ec_quick + EXPORTS + EXPORTS_BEHIND) continue;
        e->first = begins ? begins->first : QUICK_NONE;
        e->begins = begins_now(export, e->first);
        e->function = (uint64_t)q->function;
        __atomic_store_n(&e->export, export, __ATOMIC_RELEASE);
        found++;
    }
    pthread_mutex_unlock(&breaks_lock);
    return found;
}

// The thread is in one of these functions, or on the slow way, and nothing has happened yet: it stands at the first instruction of the
// caller's thunk instead, as if the caller had called that right away.
static void to_thunk(ucontext_t *u) {
    uint64_t thunk = u->uc_mcontext->__ss.__x[10];
    if (!is_ec(thunk)) thunk = mast_ec_thunk;
    u->uc_mcontext->__ss.__x[11] = u->uc_mcontext->__ss.__pc = thunk;
}

static uint64_t refused(uint64_t t, uint64_t at, uint64_t kind) {
    F(t, CPU_FAULT_AT) = at;
    F(t, CPU_FAULT_KIND) = kind;
    return STOP_ACCESS;
}

// A call of one of Mast's functions needs no translation: this does what the stub's few instructions do, up to its system call.
// 0 if RIP is at none.
static int called(uint64_t t) {
    uint64_t rip = F(t, RIP), r10 = F(t, R10);
    if ((rip & 0xFFF) > 0xFE0 || !mast_span_quick(t, rip, 32, 1)) return 0;
    const uint8_t *p = (const uint8_t *)rip;
    if (!memcmp(p, "\x4C\x8B\xD1", 3)) { r10 = F(t, RCX); p += 3; }
    else if (!memcmp(p, "\x49\x89\xC2", 3)) { r10 = F(t, RAX); p += 3; }
    if (!memcmp(p, "\x66\x0F\x1F\x44\x00\x00", 6)) p += 6;
    if (*p != 0xB8) return 0;
    uint32_t number;
    memcpy(&number, p + 1, 4);
    p += 5;
    if (p[0] != 0x0F || p[1] != 0x05) return 0;
    F(t, RAX) = number;
    F(t, R10) = r10;
    F(t, RIP) = F(t, RCX) = (uint64_t)p + 2;
    F(t, 0x58) = F(t, CPU_FLAGS);
    return 1;
}
// And back: RIP is at the stub's `ret`, and that leads to ARM64EC code.
static void returned(uint64_t t) {
    uint64_t rip = F(t, RIP), rsp = F(t, RSP);
    if (!mast_span_quick(t, rip, 1, 1) || *(uint8_t *)rip != 0xC3 || (rsp & 0xFFF) > 0xFF8 || !mast_span_quick(t, rsp, 8, 1)) return;
    uint64_t to = *(uint64_t *)rsp;
    if (!is_ec(to)) return;
    F(t, RIP) = to;
    F(t, RSP) = rsp + 8;
}

// x86-64 code came to ARM64EC code. If it returned to a thunk, all is as that expects it. Else it called a function, and the thunk
// that belongs to it sees to the arguments and the registers: it gets the return address in x30, the stack pointer as it is
// without that in x4 and rounded down in sp, and the function in x9. 0, EC_CROSSED for a return, or what stops the thread.
static uint64_t enter(uint64_t t) {
    uint64_t rip = F(t, RIP), rsp = F(t, RSP);
    if (F(t, THREAD_ARM_HOW) == EC_PART) {
        // The runtime made its frame. It returns as ARM64 code does, see `meaning`.
        F(t, X87_AT(0)) = *(uint64_t *)rsp;
        F(t, RSP) = rsp + 8;
        F(t, THREAD_ARM_HOW) = EC_READY;
        return 0;
    }
    if (rip & 3 || !mast_span_quick(t, rip - 4, 4, 1)) return STOP_ILLEGAL;
    uint32_t before = ((uint32_t *)rip)[-1];
    if (before == CALLED_FROM_THUNK) { F(t, THREAD_ARM_HOW) = EC_READY; return EC_CROSSED; }
    else {
        uint64_t thunk = rip + (int64_t)(int32_t)(before & ~3u);
        if (thunk == rip || !is_ec(thunk)) return STOP_ILLEGAL;
        if ((rsp & 0xFFF) > 0xFF8 || !mast_span_quick(t, rsp, 8, 1)) return refused(t, rsp, 0);
        F(t, X87_AT(0)) = *(uint64_t *)rsp;
        F(t, X87_AT(3)) = rip;
        F(t, R10) = rsp + 8;
        F(t, RSP) = (rsp + 8) & ~15ull;
        F(t, RIP) = thunk;
    }
    F(t, THREAD_ARM_HOW) = EC_READY;
    return 0;
}

// The instruction at RIP runs in a page of the thread's own, with a stop behind it, see E_ONE.
static void one_apart(uint64_t t) {
    uint32_t **p = pthread_getspecific(key), *page = p[1];
    uint64_t rip = F(t, RIP);
    if (!mast_span_quick(t, rip, 4, 1)) return;
    if (!page) {
        page = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
        if (page == MAP_FAILED) return;
        p[1] = page;
    }
    uint32_t one = *(uint32_t *)rip;
    pthread_jit_write_protect_np(0);
    page[0] = one;
    page[1] = 0xD43E0000;
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(page, 8);
    F(t, E_BACK) = rip + 4;
    F(t, RIP) = (uint64_t)page;
}
// The thread stopped there. 1 if that is because the instruction is done.
static int back_from_apart(uint64_t t) {
    uint64_t back = F(t, E_BACK), page = ((uint64_t *)pthread_getspecific(key))[1];
    if (!back) return 0;
    F(t, E_BACK) = 0;
    int over = F(t, RIP) == page + 4;
    F(t, RIP) = over ? back : back - 4;
    return over;
}

// Runs translated code until the program stops, and gives what stopped it, or 0 when ARM64EC code is to go on at RIP. EC_CROSSED
// says so too, and that a call of its own came back there.
uint64_t mast_ec_next(uint64_t t) {
    for (;;) {
        uint64_t how = 0;
        if (F(t, THREAD_ARM_HOW) == EC_CALLS) {
            uint64_t rsp = F(t, RSP) - 8;
            if (!mast_span_quick(t, rsp, 8, 2)) return refused(t, rsp, 1);
            *(uint64_t *)rsp = F(t, E_RETURN);
            F(t, RSP) = rsp;
            F(t, THREAD_ARM_HOW) = EC_BOUNDARY;
            if (called(t)) return STOP_SYSCALL;
        }
        uint64_t rip = F(t, RIP);
        // A function of Mast's that a page had to be made ready for goes on where it was.
        int helper = F(t, THREAD_ARM_HOW) == EC_WHOLE && in_quick(rip);
        if (!is_ec(rip) && !helper) {
            F(t, THREAD_ARM_HOW) = EC_BOUNDARY;
            returned(t);
            if (is_ec(F(t, RIP))) continue;
            if (called(t)) return STOP_SYSCALL;
            // What FPSR has is in MXCSR since the thread left ARM64EC code, if that is where it comes from.
            F(t, CPU_MARKED) = F(t, E_HAS) == marks_of(F(t, CPU_MXCSR)) ? F(t, CPU_MXCSR) | 1ull << 32 : 0;
            F(t, E_HAS) = (uint64_t)EC_UNSURE;
            uint64_t stop = x86_run((uint64_t *)t, F(t, THREAD_GATE));
            if (stop != STOP_ACCESS || F(t, CPU_FAULT_KIND) != 8 || F(t, CPU_FAULT_AT) != F(t, RIP) || !is_ec(F(t, RIP))) return stop;
            continue;
        }
        if (F(t, THREAD_ARM_HOW) == EC_BOUNDARY || F(t, THREAD_ARM_HOW) == EC_PART) {
            how = enter(t);
            if (how && how != EC_CROSSED) return how;
        }
        if (F(t, THREAD_SAFEPOINT)) return STOP_SAFEPOINT;
        F(t, E_FPCR) = control_of(F(t, CPU_MXCSR));
        F(t, E_FPSR) = marks_of(F(t, CPU_MXCSR));
        if (F(t, E_ONE)) { if (F(t, E_ONE) == rip) one_apart(t); F(t, E_ONE) = 0; }
        return how;
    }
}

// Calls that need nobody's lock.

// A row of the table of Mast's functions, as tools/signatures.py writes it. FREE says that the function needs no lock, and what is below it
// what it is: 1 mathematics with double and 2 with float, 3 SwitchToThread, and more than that a function of a heap's, see `Lpure` in dispatch.s.
typedef struct { uint64_t thunk, function, name, what; } Row;
#define FREE (1ull << 62)
#define EXPORT_BIT 0x80000000u
#define NATIVE_BIT 0x40000000u
extern const Row mast_exports[];
extern const uint64_t mast_export_limit;
extern uint32_t mast_tape;
extern uint64_t mast_native_free(uint64_t thread, uint32_t number);
// The number of the function that native code has at an address, and where its stub's system call returns to. 0 if that isn't known yet.
extern uint64_t mast_native_at(uint64_t function, uint32_t *number);
extern uint32_t mast_native_short(uint32_t number);
extern uint64_t mast_heap(uint64_t thread, uint32_t what);
extern uint64_t mast_ec_real(uint64_t thread, uint64_t function);
extern void mast_yield(void);

// The function of Mast's or of a bridge's that a call from ARM64EC code goes to, if its stub is there as Mast made it: a program that put
// something else there gets that, as it is not what is looked for. It gives where the stub goes on behind its system call, or 0.
static uint64_t stub_at(uint64_t t, uint64_t at, uint32_t *number) {
    if (!mast_span_quick(t, at, 32, 1)) return mast_native_at(at, number);
    const uint8_t *p = (const uint8_t *)at;
    if (memcmp(p, "\x4C\x8B\xD1", 3)) return 0;
    // An export: a nop of six bytes, mov eax, number; syscall; ret.
    if (!memcmp(p + 3, "\x66\x0F\x1F\x44\x00\x00\xB8", 7)) { memcpy(number, p + 10, 4); return memcmp(p + 14, "\x0F\x05\xC3", 3) ? 0 : at + 16; }
    if (p[3] != 0xB8) return 0;
    memcpy(number, p + 4, 4);
    // A bridge's function has only the latter two.
    if (!memcmp(p + 8, "\x0F\x05\xC3", 3)) return at + 10;
    // A service: test byte ptr [7FFE0308h], 1; jne to another way in; syscall; ret.
    return !memcmp(p + 8, "\xF6\x04\x25\x08\x03\xFE\x7F\x01\x75\x03\x0F\x05\xC3", 13) && !(*(const volatile uint8_t *)0x7FFE0308 & 1) ? at + 20 : 0;
}

static int runs_again(uint64_t t) {
    // Whoever stops a thread asks first and looks at IN_GUEST after that, and this is the other way round, as in Lfree of dispatch.s.
    __atomic_store_n((uint64_t *)(t + THREAD_IN_GUEST), 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return !__atomic_load_n((uint64_t *)(t + THREAD_SAFEPOINT), __ATOMIC_RELAXED);
}

// ARM64EC code called what is at RIP, and all of its registers are in the records. If that is a function that needs no lock, it is called here,
// as `Lfree` in dispatch.s does for translated code, and with the same answers to who stops the thread or looks at its registers meanwhile:
// they are those that x86-64 code has at the stub's system call. It gives EC_CROSSED once the program's code can go on,
// 0 if mast_ec_next is to see to it, or a stop.
typedef struct { uint64_t function, back; uint32_t number, how; uint64_t none; } Short;
Short mast_ec_shorts[1 << EC_SHORT_BITS];
static pthread_mutex_t shorts_lock = PTHREAD_MUTEX_INITIALIZER;
// From now on this function takes the short way. A place that has one keeps it, so what goes with an address never changes.
static void shorten(uint64_t t, uint64_t function, uint64_t back, uint32_t number) {
    Short *s = &mast_ec_shorts[(function >> 2 ^ function >> 14) & ((1 << EC_SHORT_BITS) - 1)];
    if (__atomic_load_n(&s->function, __ATOMIC_RELAXED)) return;
    uint32_t how = mast_native_short(number);
    // A stub is in the program's memory, which may write something else there.
    if (!how || mast_span_quick(t, function, 4, 1)) return;
    pthread_mutex_lock(&shorts_lock);
    if (!s->function) { s->back = back; s->number = number; s->how = how; __atomic_store_n(&s->function, function, __ATOMIC_RELEASE); }
    pthread_mutex_unlock(&shorts_lock);
}
uint64_t mast_ec_crosses(uint64_t t) {
    mast_ec_took(t);
    uint64_t function = F(t, RIP);
    uint64_t rsp = F(t, RSP) - 8, to = F(t, E_RETURN);
    uint32_t number;
    uint64_t rip = stub_at(t, F(t, RIP), &number);
    if (!rip) return 0;
    // A run whose function was left by a jump is over, a trace has each call, and with a tape other rules hold: the long way does all of that.
    const uint64_t *run = (const uint64_t *)F(t, THREAD_FRAME);
    if (rsp > run[1] + 8 || F(F(t, THREAD_PROCESS), PROCESS_TRACE) || mast_tape) return 0;
    if (!mast_span_quick(t, rsp, 8, 2)) return 0;
    const Row *row = NULL;
    if (number & EXPORT_BIT) {
        uint32_t n = number & ~EXPORT_BIT;
        if (n < mast_export_limit) row = &mast_exports[n];
        if (n && !(row && row->what & FREE)) row = NULL;
    }
    *(uint64_t *)rsp = to;
    F(t, RAX) = number;
    F(t, R10) = F(t, RCX);
    F(t, RCX) = F(t, RIP) = rip;
    F(t, 0x58) = F(t, CPU_FLAGS);
    F(t, RSP) = rsp;
    F(t, THREAD_ARM_HOW) = EC_BOUNDARY;
    if (number >> 30 != 1 && !row) return STOP_SYSCALL;
    F(t, THREAD_EXPORT) = number;
    // Of a bridge's function nobody knows how long it takes. The others take a moment, and who wants the registers waits for the result.
    __atomic_store_n((uint64_t *)(t + THREAD_IN_GUEST), row ? 2 : 0, __ATOMIC_RELEASE);
    if (!row) {
        if (mast_native_free(t, number & ~NATIVE_BIT)) return STOP_SYSCALL;
        shorten(t, function, rip, number);
    }
    else {
        uint32_t what = (uint32_t)row->what;
        if (what < 3) {
            // A result that isn't finite may be an error, which the program hears of with the lock.
            uint64_t v = mast_ec_real(t, row->function);
            if (what == 1 ? (v >> 52 & 0x7FF) == 0x7FF : (v >> 23 & 0xFF) == 0xFF) return STOP_SYSCALL;
            F(t, XMM0) = v;
            F(t, XMM0 + 8) = 0;
        } else if (what == 3) { mast_yield(); F(t, RAX) = 1; }
        else {
            uint64_t v = mast_heap(t, what);
            if (v == 2) return STOP_SYSCALL;
            F(t, RAX) = v;
        }
    }
    // The function's own marks may be in FPSR beside the program's.
    F(t, E_HAS) = (uint64_t)EC_UNSURE;
    if (!runs_again(t)) return STOP_SAFEPOINT;
    // The stub's `ret`, if nobody gave the thread another place, and that to the thunk that called. All else is for mast_ec_next.
    if (F(t, RIP) != rip || F(t, RSP) != rsp || F(t, THREAD_ARM_HOW) != EC_BOUNDARY || *(uint64_t *)rsp != to || F(t, E_ONE)) return 0;
    if (to & 3 || !is_ec(to) || !mast_span_quick(t, to - 4, 4, 1) || ((uint32_t *)to)[-1] != CALLED_FROM_THUNK) return 0;
    F(t, RIP) = to;
    F(t, RSP) = rsp + 8;
    F(t, THREAD_ARM_HOW) = EC_READY;
    F(t, E_FPCR) = control_of(F(t, CPU_MXCSR));
    F(t, E_FPSR) = marks_of(F(t, CPU_MXCSR));
    return EC_CROSSED;
}

// The registers of ARM64 in the order of `mm0` to `mm7`, see ec.s.
static const uint8_t apart[8] = { 30, 6, 7, 9, 10, 11, 12, 15 };
// And where the others are.
static const uint16_t place[31] = { RCX, RDX, 0x40, 0x48, R10, 0x58, 0, 0, RAX, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x60, 0x68, 0x70, 0x78, 0, 0, 0x30, 0x38, 0x18, 0, 0, 0 };
// x0 is at 8 and x8 at 0, and so 0 is no place for any other.
static int has_place(int i) { return i == 8 || place[i]; }

static void fill(uint64_t t, ucontext_t *u) {
    for (int i = 0; i < 29; i++) if (has_place(i)) u->uc_mcontext->__ss.__x[i] = F(t, place[i]);
    uint64_t high[2] = { 0, 0 };
    for (int i = 0; i < 8; i++) {
        if (i) u->uc_mcontext->__ss.__x[apart[i]] = F(t, X87_AT(i));
        high[i / 4] |= (F(t, X87_AT(i) + 8) & 0xFFFF) << 16 * (i & 3);
    }
    u->uc_mcontext->__ss.__x[16] = high[0];
    u->uc_mcontext->__ss.__x[17] = high[1];
    u->uc_mcontext->__ss.__fp = F(t, 0x28);
    u->uc_mcontext->__ss.__lr = F(t, X87_AT(0));
    u->uc_mcontext->__ss.__sp = F(t, RSP);
    u->uc_mcontext->__ss.__pc = F(t, RIP);
    uint64_t f = F(t, CPU_FLAGS);
    u->uc_mcontext->__ss.__cpsr = (u->uc_mcontext->__ss.__cpsr & 0x0FFFFFFF) | (uint32_t)((f >> 7 & 1) << 31 | (f >> 6 & 1) << 30 | (f & 1) << 29 | (f >> 11 & 1) << 28);
    for (int i = 0; i < 16; i++) u->uc_mcontext->__ns.__v[i] = ((__uint128_t *)&F(t, XMM0))[i];
    u->uc_mcontext->__ns.__fpcr = (uint32_t)F(t, E_FPCR);
    u->uc_mcontext->__ns.__fpsr = (uint32_t)F(t, E_FPSR);
}
static void take(uint64_t t, ucontext_t *u) {
    for (int i = 0; i < 29; i++) if (has_place(i)) F(t, place[i]) = u->uc_mcontext->__ss.__x[i];
    // The first of them is mm0 wherever x87's stack was.
    F(t, 0x208) &= ~0x3800ull;
    for (int i = 0; i < 8; i++) {
        F(t, X87_AT(i)) = i ? u->uc_mcontext->__ss.__x[apart[i]] : u->uc_mcontext->__ss.__lr;
        F(t, X87_AT(i) + 8) = u->uc_mcontext->__ss.__x[16 + i / 4] >> 16 * (i & 3) & 0xFFFF;
    }
    F(t, 0x28) = u->uc_mcontext->__ss.__fp;
    F(t, RSP) = u->uc_mcontext->__ss.__sp;
    F(t, RIP) = u->uc_mcontext->__ss.__pc;
    uint64_t f = u->uc_mcontext->__ss.__cpsr;
    F(t, CPU_FLAGS) = (F(t, CPU_FLAGS) & ~0x8C1ull) | (f >> 31 & 1) << 7 | (f >> 30 & 1) << 6 | (f >> 29 & 1) | (f >> 28 & 1) << 11;
    for (int i = 0; i < 16; i++) ((__uint128_t *)&F(t, XMM0))[i] = u->uc_mcontext->__ns.__v[i];
    F(t, E_FPCR) = u->uc_mcontext->__ns.__fpcr;
    F(t, E_FPSR) = u->uc_mcontext->__ns.__fpsr;
    F(t, THREAD_ARM_HOW) = EC_WHOLE;
}

// What the program is told of an instruction that the processor refused. With 0 it goes on.
static uint64_t meaning(uint64_t t, ucontext_t *u, int number) {
    uint32_t esr = u->uc_mcontext->__es.__esr;
    F(t, E_WHAT) = esr;
    switch (esr >> 26) {
    case 0x20:
        if (is_ec(F(t, RIP))) return refused(t, F(t, RIP), 8);
        // It went to x86-64 code without a thunk, as a part that Mast called does when it returns. What it gives is in x0.
        F(t, RAX) = F(t, RCX);
        F(t, THREAD_ARM_HOW) = EC_BOUNDARY;
        return 0;
    case 0x24: return refused(t, u->uc_mcontext->__es.__far, esr >> 6 & 1);
    case 0x22: case 0x26: return STOP_MISALIGNED;
    case 0x2C: return STOP_FLOAT;
    case 0x32: return STOP_SINGLE_STEP;
    case 0x3C: return STOP_ARM_BREAK;
    }
    if (number == SIGSEGV || number == SIGBUS) return refused(t, u->uc_mcontext->__es.__far, 0);
    return STOP_ILLEGAL;
}

// Translated code, the interpreter and the runtime look at the table of pages before they use the program's memory. Another thread may change
// what a page allows right after that. In a process with ARM64EC code the Mac refuses the access then, where in others it is just made. Neither is
// wrong: it came first, and what the page allows counts for the next one. But a block looks once for several accesses, so the program can't be
// told of this one with the registers that x86 has there. So it is made here, in another view of the memory, and nobody else can use the page
// meanwhile. These are the instructions that cpu/src/emit.rt has for memory, and those that the Mac's memcpy and memset have.
typedef struct { uint8_t b[16]; } __attribute__((aligned(1))) Any16;
typedef struct { uint16_t v; } __attribute__((packed)) Any2;
typedef struct { uint32_t v; } __attribute__((packed)) Any4;
typedef struct { uint64_t v; } __attribute__((packed)) Any8;
static uint64_t get(uint64_t at, unsigned size) {
    switch (size) {
    case 0: return *(volatile uint8_t *)at;
    case 1: return ((volatile Any2 *)at)->v;
    case 2: return ((volatile Any4 *)at)->v;
    }
    return ((volatile Any8 *)at)->v;
}
static void put(uint64_t at, unsigned size, uint64_t value) {
    switch (size) {
    case 0: *(volatile uint8_t *)at = (uint8_t)value; return;
    case 1: ((volatile Any2 *)at)->v = (uint16_t)value; return;
    case 2: ((volatile Any4 *)at)->v = (uint32_t)value; return;
    }
    ((volatile Any8 *)at)->v = value;
}
// casal: what was there. The other atomic instructions are made of it.
static uint64_t swap_if(uint64_t at, unsigned size, uint64_t old, uint64_t new) {
    switch (size) {
    case 0: __asm__ volatile("casalb %w0, %w1, [%2]" : "+r"(old) : "r"(new), "r"(at) : "memory"); break;
    case 1: __asm__ volatile("casalh %w0, %w1, [%2]" : "+r"(old) : "r"(new), "r"(at) : "memory"); break;
    case 2: __asm__ volatile("casal %w0, %w1, [%2]" : "+r"(old) : "r"(new), "r"(at) : "memory"); break;
    default: __asm__ volatile("casal %0, %1, [%2]" : "+r"(old) : "r"(new), "r"(at) : "memory");
    }
    return old;
}
enum { COMMITTED = 32 };       // COMMITTED_PAGE in runtime/src/vm.rt
// What went back to the Mac last. An access that came before that is made too: what it writes is lost with the memory, and it reads zeros.
// Any other to memory that isn't there never looked at the table, and is a fault as ever.
enum { GONE = 1024 };
static struct { _Atomic uint64_t at, end; } gone[GONE];
static _Atomic uint32_t gone_next;
uint64_t mast_ec_gone(uint64_t at, uint64_t size) {
    unsigned i = atomic_fetch_add(&gone_next, 1) % GONE;
    atomic_store(&gone[i].end, 0);
    atomic_store(&gone[i].at, at);
    atomic_store(&gone[i].end, at + size);
    return 0;
}
static int went(uint64_t page) {
    for (unsigned i = 0; i < GONE; i++) if (atomic_load(&gone[i].end) > page && atomic_load(&gone[i].at) <= page) return 1;
    return 0;
}
static int raced(ucontext_t *u) {
    uint32_t esr = u->uc_mcontext->__es.__esr;
    uint64_t far = u->uc_mcontext->__es.__far, pc = u->uc_mcontext->__ss.__pc;
    // Only a refused access to data, and not one of the Mac's code that a bridge called: that never looked at the table.
    if (esr >> 26 != 0x24 || side_now == EC_OUTSIDE || far >> 47 || !mast_ec_pages) return 0;
    uint32_t w = *(uint32_t *)pc, n = w >> 5 & 31, d = w & 31, m = w >> 16 & 31, e = w >> 10 & 31;
    uint64_t *x = u->uc_mcontext->__ss.__x, base = n == 31 ? u->uc_mcontext->__ss.__sp : x[n], at = base, after = base;
    __uint128_t *v = u->uc_mcontext->__ns.__v;
    unsigned size = w >> 30, what = w >> 22 & 3, bytes;
    enum { ONE, PAIR, ATOMIC, SWAP, SWAPS, ORDERED, ZERO, LANES } kind;
    int real = w >> 26 & 1;
    if ((w & 0x3A000000) == 0x38000000) {
        kind = ONE;
        if (real && what > 1) { if (size) return 0; size = 4; }
        if (w >> 24 & 1) at += (uint64_t)(w >> 10 & 0xFFF) << size;
        else if (!(w >> 21 & 1)) {
            int64_t by = (int64_t)((uint64_t)(w >> 12 & 0x1FF) << 55) >> 55;
            unsigned how = w >> 10 & 3;
            if (how == 2) return 0;
            if (how != 1) at += (uint64_t)by;
            if (how) after = base + (uint64_t)by;
        } else if ((w >> 10 & 3) == 2) {
            uint64_t by = m == 31 ? 0 : x[m];
            switch (w >> 13 & 7) { case 2: by = (uint32_t)by; break; case 3: case 7: break; case 6: by = (uint64_t)(int32_t)by; break; default: return 0; }
            at += by << (w >> 12 & 1 ? size : 0);
        } else {
            // ldadd, ldclr, ldeor, ldset and swp; the others aren't made by anybody here.
            unsigned op = w >> 12 & 15;
            if (real || w >> 10 & 3 || (op > 3 && op != 8)) return 0;
            kind = ATOMIC;
        }
        // A hint of what comes next is no access.
        if (kind == ONE && !real && size == 3 && what > 1) return 0;
        bytes = 1u << size;
    } else if ((w & 0x3A000000) == 0x28000000) {
        kind = PAIR;
        if (real ? size == 3 : size & 1) return 0;
        size = real ? size + 2 : size ? 3 : 2;
        int64_t by = (int64_t)((uint64_t)(w >> 15 & 127) << 57) >> 57 << size;
        unsigned how = w >> 23 & 3;
        if (how != 1) at += (uint64_t)by;
        if (how & 1) after = base + (uint64_t)by;
        bytes = 2u << size;
    } else if ((w & 0x3FA07C00) == 0x08A07C00) { kind = SWAP; bytes = 1u << size; }
    else if ((w & 0xBFA07C00) == 0x08207C00) { kind = SWAPS; size = size & 1 ? 3 : 2; bytes = 2u << size; if (d & 1 || m & 1 || size != 3) return 0; }
    else if ((w & 0x3FBFFC00) == 0x089FFC00) { kind = ORDERED; bytes = 1u << size; }
    else if ((w & 0xFFFFFFE0) == 0xD50B7420) { kind = ZERO; at = (d == 31 ? 0 : x[d]) & ~63ull; bytes = 64; after = base; n = 32; }
    else if ((w & 0xBFFFF000) == 0x0D40C000) { kind = LANES; size = w >> 10 & 3; bytes = 1u << size; }
    else return 0;
    // It has to be this access, and each of its pages has to be there still, or to have been until just now.
    if (far < at || far >= at + bytes || at >> 47) return 0;
    uint64_t from = at & ~0xFFFull, length = ((at + bytes - 1) & ~0xFFFull) - from + 4096;
    int lost = 0;
    for (uint64_t p = from; p < from + length; p += 4096) {
        const uint8_t *part = ((const uint8_t *const *)mast_ec_pages)[p >> 32];
        uint8_t is = part ? part[p >> 12 & 0xFFFFF] : 0;
        if (is & PAGE_CLOCKS || (!(is & COMMITTED) && !went(p))) return 0;
        lost |= !(is & COMMITTED);
    }
    mach_vm_address_t view = 0;
    vm_prot_t now, most;
    if (!lost) { if (mach_vm_remap(mach_task_self(), &view, length, 0, VM_FLAGS_ANYWHERE, mach_task_self(), from, FALSE, &now, &most, VM_INHERIT_NONE)) return 0; }
    else {
        // Zeros where a page is gone, and the others over them.
        if (mach_vm_allocate(mach_task_self(), &view, length, VM_FLAGS_ANYWHERE)) return 0;
        for (uint64_t p = from; p < from + length; p += 4096) {
            const uint8_t *part = ((const uint8_t *const *)mast_ec_pages)[p >> 32];
            mach_vm_address_t to = view + (p - from);
            if (part && part[p >> 12 & 0xFFFFF] & COMMITTED) mach_vm_remap(mach_task_self(), &to, 4096, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(), p, FALSE, &now, &most, VM_INHERIT_NONE);
        }
    }
    // Where a page can't be read either, an atomic instruction is refused as one that reads.
    int writes = esr >> 6 & 1 || kind == ATOMIC || kind == SWAP || kind == SWAPS, done = !mach_vm_protect(mach_task_self(), view, length, FALSE, VM_PROT_READ | (writes ? VM_PROT_WRITE : 0));
    if (done) {
        at = view + (at - from);
        uint64_t given = d == 31 ? 0 : x[d], got = 0;
        switch (kind) {
        case ONE:
            if (real) {
                if (!(what & 1)) { if (size == 4) *(volatile Any16 *)at = *(Any16 *)&v[d]; else put(at, size, (uint64_t)v[d]); }
                else if (size == 4) { __uint128_t all; memcpy(&all, (void *)at, 16); v[d] = all; }
                else v[d] = get(at, size);
            } else if (!what) put(at, size, given);
            else {
                got = get(at, size);
                if (what > 1 && size < 3) { unsigned by = 64 - (8u << size); got = (uint64_t)((int64_t)(got << by) >> by); if (what == 3) got = (uint32_t)got; }
                if (d != 31) x[d] = got;
            }
            break;
        case PAIR:
            for (unsigned i = 0; i < 2; i++) {
                uint32_t r = i ? e : d;
                uint64_t place = at + (i << size);
                if (w >> 22 & 1) {
                    if (real) { __uint128_t all = 0; memcpy(&all, (void *)place, 1u << size); v[r] = all; }
                    // ldpsw has 1 in its upper two bits, which was refused above.
                    else if (r != 31) x[r] = get(place, size);
                } else if (real) memcpy((void *)place, &v[r], 1u << size);
                else put(place, size, r == 31 ? 0 : x[r]);
            }
            break;
        case ATOMIC: {
            uint64_t by = m == 31 ? 0 : x[m], mask = size == 3 ? ~0ull : (1ull << (8u << size)) - 1, seen = get(at, size);
            for (;;) {
                uint64_t new;
                switch (w >> 12 & 15) { case 0: new = seen + by; break; case 1: new = seen & ~by; break; case 2: new = seen ^ by; break; case 3: new = seen | by; break; default: new = by; }
                got = swap_if(at, size, seen, new & mask) & mask;
                if (got == seen) break;
                seen = got;
            }
            if (d != 31) x[d] = got;
            break;
        }
        case SWAP: got = swap_if(at, size, m == 31 ? 0 : x[m], given); if (m != 31) x[m] = got; break;
        case SWAPS: {
            register uint64_t a __asm("x0") = x[m], b __asm("x1") = x[m + 1], c __asm("x2") = x[d], f __asm("x3") = d + 1 == 31 ? 0 : x[d + 1];
            __asm__ volatile("caspal x0, x1, x2, x3, [%4]" : "+r"(a), "+r"(b) : "r"(c), "r"(f), "r"(at) : "memory");
            x[m] = a;
            if (m + 1 != 31) x[m + 1] = b;
            break;
        }
        case ORDERED:
            if (w >> 22 & 1) { got = get(at, size); __asm__ volatile("dmb ish" ::: "memory"); if (d != 31) x[d] = got; }
            else { __asm__ volatile("dmb ish" ::: "memory"); put(at, size, given); __asm__ volatile("dmb ish" ::: "memory"); }
            break;
        case ZERO: memset((void *)at, 0, 64); break;
        case LANES: {
            uint64_t one = get(at, size);
            for (unsigned i = 8u << size; i < 64; i *= 2) one |= one << i;
            v[d] = w >> 30 & 1 ? (__uint128_t)one << 64 | one : one;
            break;
        }
        }
        // Where it moves its address on. No instruction here loads the register that it does that to.
        if (after != base) { if (n == 31) u->uc_mcontext->__ss.__sp = after; else x[n] = after; }
        u->uc_mcontext->__ss.__pc = pc + 4;
    }
    mach_vm_deallocate(mach_task_self(), view, length);
    return done;
}

int mast_ec_signal(int number, siginfo_t *info, void *context) {
    if (!key) return 0;
    ucontext_t *u = context;
    uint64_t t = mine(), pc = u->uc_mcontext->__ss.__pc;
    if (!t || !F(t, E_RUNS)) {
        // Native code called an ARM64EC function, which has no TEB there: the thunk's call is for mast_ec_from_native.
        if (number != SIGEMT && in_quick(pc) && u->uc_mcontext->__ss.__x[9]) { to_thunk(u); return 1; }
        return number == SIGEMT || ((number == SIGSEGV || number == SIGBUS) && raced(u));
    }
    if (pc >= (uint64_t)mast_ec_enters && pc < (uint64_t)mast_ec_entered) {
        if (number == SIGEMT) u->uc_mcontext->__ss.__pc = (uint64_t)mast_ec_again;
        else if (number == SIGILL && pc == (uint64_t)mast_ec_filled) fill(t, u);
        else return 0;
        return 1;
    }
    if (pc >= (uint64_t)mast_ec_short_enters && pc < (uint64_t)mast_ec_short_entered) {
        if (number == SIGEMT) u->uc_mcontext->__ss.__pc = (uint64_t)mast_ec_short_entered;
        return number == SIGEMT;
    }
    // A fault that came together with SIGEMT, which sent the thread out first: the instruction runs again.
    if (pc == (uint64_t)mast_ec_left) return 1;
    // On the way out it stops anyhow.
    if (pc >= (uint64_t)mast_ec_again && pc < (uint64_t)mast_ec_end) return number == SIGEMT;
    // No memory where a function was to be: that is for whoever calls it.
    if (number != SIGEMT && pc >= (uint64_t)mast_ec_looks && pc < (uint64_t)mast_ec_looked) { u->uc_mcontext->__ss.__pc = (uint64_t)mast_ec_plain; return 1; }
    int quick = in_quick(pc), stops = number == SIGEMT;
    if (quick || (pc >= (uint64_t)mast_ec_helpers && pc < (uint64_t)mast_ec_again)) {
        int slow = pc >= (uint64_t)mast_ec_slow && pc < (uint64_t)mast_ec_slow_ends, done = pc == (uint64_t)mast_ec_finish;
        // It goes on to its end and stops there: what a debugger, a profiler or a collector of garbage sees is the program's own code.
        // All of these are leaves, so the way to do that is to have them return somewhere else.
        if (stops && !slow && !done) {
            if (!F(t, E_LATER)) { F(t, E_LATER) = u->uc_mcontext->__ss.__lr; u->uc_mcontext->__ss.__lr = (uint64_t)mast_ec_finish; }
            return 1;
        }
        if (F(t, E_LATER)) { u->uc_mcontext->__ss.__lr = F(t, E_LATER); F(t, E_LATER) = 0; stops = 1; }
        if (done) u->uc_mcontext->__ss.__pc = u->uc_mcontext->__ss.__lr;
        // A refused access: the export meets it again. Not if something was done already, which x9 says.
        else if (quick && (slow || u->uc_mcontext->__ss.__x[9])) { to_thunk(u); if (!stops) return 1; }
        else stops = 0;
    }
    take(t, u);
    int over = back_from_apart(t);
    u->uc_mcontext->__ss.__x[0] = stops ? STOP_SAFEPOINT : over ? 0 : meaning(t, u, number);
    u->uc_mcontext->__ss.__x[19] = t;
    u->uc_mcontext->__ss.__sp = F(t, E_HOST);
    u->uc_mcontext->__ss.__pc = (uint64_t)mast_ec_left;
    u->uc_mcontext->__ns.__fpcr = 0;
    return 1;
}

static struct sigaction before[NSIG];
static void on_signal(int number, siginfo_t *info, void *context) {
    if (x86_fault(context) || mast_ec_signal(number, info, context)) return;
    struct sigaction *b = &before[number];
    if (b->sa_flags & SA_SIGINFO && b->sa_sigaction) b->sa_sigaction(number, info, context);
    else signal(number, SIG_DFL);
}

// Before the process has any ARM64EC code, and after the runtime filled KUSER_SHARED_DATA: the map of its pages, and room behind it for three more of the runtime's. 0 if there is no memory.
uint64_t mast_ec_start(uint64_t maps) {
    void *map = mmap(NULL, maps << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (map == MAP_FAILED) return 0;
    mast_ec_map = map;
    Export *exports = mmap(NULL, (EXPORTS + EXPORTS_BEHIND) * sizeof *exports, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (exports == MAP_FAILED) { munmap(map, maps << 32); return 0; }
    mast_ec_quick = exports;
    uint64_t rate;
    __asm__("mrs %0, cntfrq_el0" : "=r"(rate));
    while (rate << mast_ec_ahead < mast_counter_rate()) mast_ec_ahead++;
    pthread_key_create(&key, done_with);
    struct sigaction act = { .sa_sigaction = on_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART };
    sigfillset(&act.sa_mask);
    int wanted[] = { SIGILL, SIGTRAP, SIGFPE, SIGSEGV, SIGBUS, SIGEMT };
    for (unsigned i = 0; i < sizeof wanted / sizeof *wanted; i++) sigaction(wanted[i], &act, &before[wanted[i]]);
    mast_show_time(0x7FFE0000);
    // In this order: a thread of the program's that starts now looks at the first after the second had its say.
    __atomic_store_n(&mast_ec_here, 1, __ATOMIC_SEQ_CST);
    hook_before = pthread_introspection_hook_install(thread_event);
    return (uint64_t)map;
}
// The helper for one of the pointers in the metadata, in their order there: call, return, check of a call, check of a pointer, reading
// and writing what only x86-64 has, and a jump. Then where the functions of ec-quick.h begin and end, for the runtime.
uint64_t mast_ec_helper(uint64_t which) {
    char *const helpers[] = { mast_ec_call, mast_ec_return, mast_ec_check, mast_ec_check, mast_ec_information, mast_ec_information, mast_ec_call,
        quick_begins, quick_ends };
    return which < sizeof helpers / sizeof *helpers ? (uint64_t)helpers[which] : 0;
}

// Puts that thunk into the program's memory, and gives where a call returns to in it.
uint64_t mast_ec_put_thunk(uint64_t at) {
    size_t size = (size_t)(mast_ec_thunk_ends - mast_ec_thunk_begins);
    memcpy((void *)at, mast_ec_thunk_begins, size);
    *(uint64_t *)(at + size - 8) = (uint64_t)mast_ec_call;
    mast_ec_thunk = at;
    return at + (uint64_t)(mast_ec_thunk_returns - mast_ec_thunk_begins);
}

// Makes whole pages ones that the processor runs, with the bytes that they have, once they were looked through.
uint64_t mast_ec_code(uint64_t at, uint64_t size) {
    uint32_t *copy = malloc(size), instead;
    if (!copy) return 0;
    memcpy(copy, (void *)at, size);
    uint32_t *end = (uint32_t *)((char *)copy + size);
    for (uint32_t *p = copy; (p = mast_arm_unfit(copy, p, end, &instead)); p++) *p = instead;
    // Such memory doesn't go over other memory, and the Mac takes the place that it is asked for if that is free.
    munmap((void *)at, size);
    void *got = mmap((void *)at, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
    int good = got == (void *)at;
    if (!good) {
        if (got != MAP_FAILED) munmap(got, size);
        if (mmap((void *)at, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != (void *)at) abort();
        memcpy((void *)at, copy, size);
    } else {
        pthread_jit_write_protect_np(0);
        memcpy((void *)at, copy, size);
        pthread_jit_write_protect_np(1);
        sys_icache_invalidate((void *)at, size);
    }
    free(copy);
    return (uint64_t)good;
}
// And back: memory that can be written and not run. Another thread may be in the middle of it, and stops at its next instruction there.
uint64_t mast_ec_data(uint64_t at, uint64_t size) { return (uint64_t)mast_arm_replace(at, size); }
