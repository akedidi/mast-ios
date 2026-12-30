// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Where the translator of cpu/ puts its code on iOS, and how that code keeps x86's order of memory.
//
// The Mac has MAP_JIT and iOS doesn't. With a debugger attached, iOS runs memory that the debugger asked for in the
// app's place; from iOS 26 on, on processors with Apple's newer protection of code, only that. Such memory can't be
// written where it runs, so it is mapped a second time to be written. The translator knows the first place alone:
// ios/tools/order.py sends every store of its own through mast_ios_code_*, which know the second.
//
// The Mac also gives a thread x86's order of memory, and iOS doesn't. mast_ios_order makes the loads of the guest's
// memory LDAPR and its stores STLR, as the interpreter has them here. These want their bytes within 16 aligned ones.
// Where they aren't, the processor faults, and that one instruction is from then on a branch to a plain access with
// a barrier. The loads and stores of vector registers have no such form before newer processors and stay plain: those
// after a load of a general register stay after it, and those before a store of one before it, which is what
// programs use to hand memory over. Two vector accesses, or a store and then one of a vector, may change places. Pushes and
// pops stay plain too.
#include <mach/mach.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include "held.h"
#include "jit.h"
#include "shared.h"

extern int csops(pid_t pid, unsigned what, void *to, size_t size);
extern void sys_icache_invalidate(void *at, size_t size);

// The debugger writes every page of it, so all of it counts as the app's memory from the start: a program that fills its part goes
// on, by dropping its oldest code. The memory comes once for the app, and a program has a part of it until it ends: half of what is
// free side by side. So the first has 64 MB, those that it starts have 32, 16, 8 and 8, and more than these are interpreted.
enum { SIZE = 128 << 20, UNIT = 8 << 20, UNITS = SIZE / UNIT, ASIDE = 1 << 20 };
// The app's: where all of the code runs, how far from there it is written, and the parts.
static uint64_t code, other;
static uint8_t owners[UNITS]; // the number of a copy of Mast's and 1
// What is aside, at the end of each part: accesses across 16 bytes, 4 words each.
static struct { uint64_t end; _Atomic uint64_t aside; } parts[MAST_COPIES];
static _Atomic unsigned crossings;
// This copy's part, for its translator.
static uint64_t own, own_size, across;
static int answer = -1;

int mast_ios_debugged(void) {
    uint32_t flags = 0;
    return !csops(getpid(), 0, &flags, sizeof flags) && flags & 0x10000000; // CS_DEBUGGED
}
unsigned mast_ios_crossings(void) { return crossings; }

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
uint64_t mast_ios_code_part(int copy, uint64_t *at, uint64_t *distance) {
    int most = 0, first = 0;
    mast_ios_busy();
    pthread_mutex_lock(&lock);
    for (int i = 0, n = 0; code && i < UNITS; i++) {
        n = owners[i] ? 0 : n + 1;
        if (n > most) { most = n; first = i + 1 - n; }
    }
    int units = (most + 1) / 2;
    for (int i = 0; i < units; i++) owners[first + i] = (uint8_t)(copy + 1);
    if (units) {
        *at = code + (uint64_t)first * UNIT;
        *distance = other;
        parts[copy].end = *at + (uint64_t)units * UNIT;
        parts[copy].aside = parts[copy].end - ASIDE;
    }
    pthread_mutex_unlock(&lock);
    mast_ios_free_to_stop();
    return (uint64_t)units * UNIT;
}
void mast_ios_code_back(int copy) {
    mast_ios_busy();
    pthread_mutex_lock(&lock);
    for (int i = 0; i < UNITS; i++) if (owners[i] == copy + 1) owners[i] = 0;
    pthread_mutex_unlock(&lock);
    mast_ios_free_to_stop();
}
unsigned mast_ios_take_code(void) {
    own_size = mast_ios_shared->code(mast_ios_copy, &own, &across);
    return own_size ? (unsigned)((own_size - ASIDE) >> 20) : 0;
}
void mast_ios_leave_code(void) {
    own_size = 0;
    mast_ios_shared->code_back(mast_ios_copy);
}

static uint64_t writable(uint64_t at) { return at - own < own_size ? at + across : at; }

// What order.py has in the translator's own places.
void mast_ios_code_word(uint64_t at, uint64_t word) { __atomic_store_n((uint32_t *)writable(at), (uint32_t)word, __ATOMIC_RELAXED); }
void mast_ios_code_quad(uint64_t at, uint64_t value) { __atomic_store_n((uint64_t *)writable(at), value, __ATOMIC_RELAXED); }

enum { AT = 9, T3 = 14 }; // of cpu/src/translate.rt: the registers with addresses of the guest's
// The registers that have the guest's own, whose address an access may have with an offset, see T::access there.
static int guests(unsigned r) { return r <= 3 || r == 8 || r == 10 || r == 11 || (r >= 19 && r <= 27); }
// A load or store of general registers, from an offset of up to 4095 times its size, or of 9 bits.
static int scaled(uint64_t word) { return (word & 0x3F000000) == 0x39000000; }
static int unscaled(uint64_t word) { return (word & 0x3F200C00) == 0x38000000; }
// One at the sum of two registers.
static int summed(uint64_t word) { return (word & 0x3F200C00) == 0x38200800; }
static uint64_t offset(uint64_t word) { return (word >> 10 & 0xFFF) << (word >> 30); }
uint64_t mast_ios_order(uint64_t word) {
    unsigned from = word >> 5 & 31;
    int own = guests(from);
    if (!(scaled(word) && (own || ((from == AT || from == T3) && !offset(word)))) && !(unscaled(word) && own)) return word;
    uint64_t rest = (word & 0xC0000000) | (word & 0x3FF), what = word & 0x00C00000, at = scaled(word) ? offset(word) << 12 : word & 0x001FF000;
    if (scaled(word) && offset(word) > 255) return word;      // mast_ios_folded lets none through
    if (!at && !what) return rest | 0x089FFC00;               // stlr
    if (!at && what == 0x00400000) return rest | 0x38BFC000;  // ldapr
    return rest | 0x19000000 | what | at;                     // stlur, ldapur and ldapurs
}
// What T::access would put for an access and the sum before it, or 0 to have both. Those in x86's order have offsets of 9 bits
// only, and none is at the sum of two registers. One below 0 stays a sum too: QEMU 8.2 takes it for one above, and the code that
// the tests run is to be the code that a device runs.
uint64_t mast_ios_folded(uint64_t word) {
    return summed(word) || (scaled(word) && offset(word) > 255) || (unscaled(word) && word >> 20 & 1) ? 0 : word;
}

// The processor's fault at one of those across 16 bytes, in the code of any program.
static void put(uint64_t at, uint32_t word) { __atomic_store_n((uint32_t *)(at + other), word, __ATOMIC_RELAXED); }
static struct sigaction before;
// Only on an unhandled native fault, after the ordered-access repair was ruled
// out. write(2) is signal-safe; these words identify our generated instruction
// and the permission tables without attempting to repair a guest protection fault.
static void fault_value(const char *name, uint64_t value) {
    char line[100];
    unsigned n = 0;
    const char *prefix = "Mast native fault ";
    while (*prefix) line[n++] = *prefix++;
    while (*name) line[n++] = *name++;
    line[n++] = '='; line[n++] = '0'; line[n++] = 'x';
    for (int i = 60; i >= 0; i -= 4) line[n++] = "0123456789abcdef"[value >> i & 15];
    line[n++] = '\n';
    (void)write(STDERR_FILENO, line, n);
}
static void fault_details(siginfo_t *about, ucontext_t *context) {
    const arm_thread_state64_t *s = &context->uc_mcontext->__ss;
    fault_value("address", (uint64_t)about->si_addr);
    fault_value("pc", s->__pc);
    fault_value("lr", s->__lr);
    fault_value("esr", context->uc_mcontext->__es.__esr);
    if (!code || s->__pc - code >= SIZE || (s->__pc & 3)) return;
    static const char *names[] = {"x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27", "x28"};
    for (unsigned i = 0; i < 29; i++) fault_value(names[i], s->__x[i]);
    fault_value("fp", s->__fp);
    for (uint64_t at = s->__pc >= code + 48 ? s->__pc - 48 : code; at <= s->__pc + 32 && at < code + SIZE; at += 4) {
        fault_value("instruction-at", at);
        fault_value("instruction", *(const uint32_t *)at);
    }
    // These registers belong to Mast's own CPU state and plain-page table.
    fault_value("guest-rip", *(const uint64_t *)(s->__x[28] + 0x80));
    uint64_t at = (uint64_t)about->si_addr;
    if (at < 0x8000000000ull) {
        fault_value("plain", *(const uint8_t *)(s->__fp + (at >> 12)));
        uint64_t pages = *(const uint64_t *)(s->__x[28] + 0xc0);
        uint64_t part = *(const uint64_t *)(pages + ((at >> 32) << 3));
        if (part) fault_value("allowed", *(const uint8_t *)(part + ((at >> 12) & 0xfffff)));
    }
}
static void crossing(int number, siginfo_t *about, void *context) {
    uint64_t pc = ((ucontext_t *)context)->uc_mcontext->__ss.__pc;
    if (code && pc - code < SIZE && !(pc & 3)) {
        uint32_t word = *(volatile uint32_t *)pc, plain = 0;
        uint32_t rest = word & 0xC00003FF;
        if ((word & 0x3FFFFC00) == 0x089FFC00) plain = rest | 0x39000000;
        else if ((word & 0x3FFFFC00) == 0x38BFC000) plain = rest | 0x39400000;
        else if ((word & 0x3F200C00) == 0x19000000) plain = rest | 0x38000000 | (word & 0x00DFF000);
        // Another thread has changed it since: the instruction is a branch now.
        else if ((word & 0xFC000000) == 0x14000000) return;
        if (plain) {
            int store = !(plain & 0x00C00000);
            int owner = owners[(pc - code) / UNIT] - 1;
            uint64_t to = owner < 0 ? 0 : atomic_fetch_add(&parts[owner].aside, 16);
            if (to && to + 16 <= parts[owner].end) {
                put(to, store ? 0xD5033BBF : plain);     // dmb ish
                put(to + 4, store ? plain : 0xD50339BF); // dmb ishld
                put(to + 8, 0x14000000 | ((pc + 4 - (to + 8)) >> 2 & 0x3FFFFFF));
                sys_icache_invalidate((void *)to, 12);
                put(pc, 0x14000000 | ((to - pc) >> 2 & 0x3FFFFFF));
                atomic_fetch_add(&crossings, 1);
            } else put(pc, plain);
            sys_icache_invalidate((void *)pc, 4);
            return;
        }
    }
    // Not ours: it happens again, without this.
    fault_details(about, context);
    sigaction(number, &before, 0);
}

// StikDebug's breakpoint: x16 is what is wanted. Nobody there: `skipped` goes on after it, with x0 as 0.
// x3 additionally reports a tagged native VM page size. Older debugger helpers
// ignore it; the allocation/write/remap protocol itself is unchanged.
__attribute__((naked, noinline)) static uint64_t ask(uint64_t at, uint64_t size, uint64_t what, uint64_t page_size) {
    __asm__("mov x16, x2\n brk #0xf00d\n ret");
}
static void skipped(int number, siginfo_t *about, void *context) {
    ucontext_t *c = context;
    if (*(uint32_t *)c->uc_mcontext->__ss.__pc != 0xD43E01A0) { signal(number, SIG_DFL); return; }
    c->uc_mcontext->__ss.__x[0] = 0;
    c->uc_mcontext->__ss.__pc += 4;
}

static int has(const char *name) {
    uint64_t v = 0;
    size_t size = sizeof v;
    return !sysctlbyname(name, &v, &size, 0, 0) && v;
}
static int get(void) {
    if (!has("hw.optional.arm.FEAT_LRCPC2") || !has("hw.optional.arm.FEAT_LSE2")) return 5;
    if (!mast_ios_debugged()) return 1;
    struct sigaction ours = {.sa_sigaction = skipped, .sa_flags = SA_SIGINFO}, old;
    sigaction(SIGTRAP, &ours, &old);
    uint64_t place = ask(0, SIZE, 1, 0x4d53545000000000ull | (unsigned)getpagesize());
    if (place) ask(0, 0, 0, 0);
    sigaction(SIGTRAP, &old, 0);
    if (!place) return 2;
    vm_address_t second = 0;
    vm_prot_t now, most;
    if (vm_remap(mach_task_self(), &second, SIZE, 0, VM_FLAGS_ANYWHERE, mach_task_self(), place, 0, &now, &most, VM_INHERIT_NONE)
        || vm_protect(mach_task_self(), second, SIZE, 0, VM_PROT_READ | VM_PROT_WRITE)) return 3;
    // mov w0, #42; ret
    static const uint32_t test[] = {0x52800540, 0xD65F03C0};
    memcpy((void *)second, test, sizeof test);
    sys_icache_invalidate((void *)place, sizeof test);
    if (memcmp((void *)place, test, sizeof test) || ((int (*)(void))place)() != 42) return 4;
    ours = (struct sigaction){.sa_sigaction = crossing, .sa_flags = SA_SIGINFO | SA_RESTART};
    sigaction(SIGBUS, &ours, &before);
    other = second - place;
    code = place;
    return 0;
}
int mast_ios_get_jit(void) {
    // Without a debugger, or if it went before it gave anything, it can be asked again later.
    if (answer < 0 || answer == 1 || answer == 2) answer = get();
    return answer;
}
int mast_ios_jit_ready(void) { return answer == 0; }

// In the place of cpu/host.s's, see there.
void *x86_host_jit_memory(uint64_t size) {
    return size + ASIDE > own_size ? MAP_FAILED : (void *)own;
}
void x86_host_writable(uint64_t on) {}
void x86_host_flush(void *at, size_t size) { sys_icache_invalidate(at, size); }
void *x86_host_copy(void *to, const void *from, size_t size) { memcpy((void *)writable((uint64_t)to), from, size); return to; }
