// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The runtime's lock when a thread finds it taken, or when one that waits wants it now.
//
// Most calls hold the lock for some ten nanoseconds, and to bring its line of the cache, and those of what it guards, from one processor to
// another takes ten times as long. So many threads together do as much as one only if one of them makes many calls in a row while the others
// leave the lock's line alone; and that only if they don't wait for long. How it is here:
//
// - Who finds the lock taken looks again for some microseconds, less and less often, and takes it when it is free. That is best while the
//   lock is taken less than all the time.
// - If it is taken again and again by who has it, the thread queues instead. The queue is one of CLH's kind (Craig; Landin and Hagersten): each
//   waits at the place of the one before it, on a line of its own. All sleep but the first two.
// - The first looks at the lock now and then and lets the others go on with it until its turn comes: after TURN, or sooner if it didn't have to be
//   woken. Then it says so in `wanted`, and who comes from then on queues behind it. If nobody takes the lock any more, the first does at once.
// - The first wakes the second a little before its turn ends, so that the lock never waits for a thread to wake up.
// - A thread that seldom comes asks for the lock out of turn, once in REST, in `asked`: who has it lets that one have it in between, and goes on.
// - If the holder keeps the lock for long, or the Mac took the processor from it, the first sleeps in the Mac's own lock. That lends the holder
//   its priority. A place in the queue has such locks too, held by its owner, so that all behind lend theirs to the first, and by it to the holder.
//
// On iOS it is another way, see the end of this file. `mast_lock_word` is for the locks of heaps.

#include <errno.h>
#include <mach/mach_time.h>
#include <os/lock.h>
#include <os/os_sync_wait_on_address.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include "host/lock.h"

// How often a thread looks at a heap's lock before it sleeps: most calls hold it for less time than sleeping and waking takes.
enum { LOOKS = 128 };
// OS_UNFAIR_LOCK_FLAG_ADAPTIVE_SPIN, whose name the headers keep from an app for iOS 17.
enum { SPIN = 0x40000 };
static void sleep_on(os_unfair_lock *l, uint32_t how);

#if defined(__x86_64__)
#define PAUSE() __builtin_ia32_pause()
#else
#define PAUSE() __asm__ volatile("isb")
#endif

#if !defined(MAST_IOS)
#if defined(__x86_64__)
static uint64_t clock_now(void) { return mach_absolute_time(); }
static uint64_t second(void) { mach_timebase_info_data_t t; mach_timebase_info(&t); return 1000000000ull * t.denom / t.numer; }
#else
// The processor's counter is finer than the Mac's clock, which has steps of 42 ns.
static uint64_t clock_now(void) { uint64_t count; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(count)); return count; }
static uint64_t second(void) { uint64_t rate; __asm__("mrs %0, cntfrq_el0" : "=r"(rate)); return rate; }
#endif

// Times in nanoseconds, and from `units` on in ticks of that clock.
static int64_t
    TURN = 50000,       // how long others go on while the first of those who wait had to be woken for it, which costs them time too
    SHORT_TURN = 5000,  // the same if it didn't sleep
    COMING = 15000,     // how long before the end of a turn the next is woken
    LOOKING = 4000,     // for how long a thread looks before it queues
    OFTEN = 120,        // the longest time between two such looks,
    SELDOM = 500,       // and between two of the first one in the queue
    BUSY = 200,         // a lock that is taken more often than this belongs to one thread for its turn
    REST = 50000,       // how often a thread may ask for the lock out of turn,
    ASKING = 10000,     // for how long it does,
    YIELD = 1000,       // and for how long others wait for it to come
    LONG = 1500,        // a holder that has it for longer may keep it for long: the next is woken already
    STUCK = 20000,      // from here on the first sleeps
    LATE = 200000,      // and nobody goes before one that has slept so long
    NEAR = 2000,        // for how long a thread in the queue looks before it sleeps,
    READY = 30000;      // and the second, once it was woken
__attribute__((constructor)) static void units(void) {
    int64_t *all[] = { &TURN, &SHORT_TURN, &COMING, &LOOKING, &OFTEN, &SELDOM, &BUSY, &REST, &ASKING, &YIELD, &LONG, &STUCK, &LATE, &NEAR, &READY };
    double tick = second() / 1e9;
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) *all[i] = (int64_t)(*all[i] * tick) + 1;
}

// What `wanted` says: who comes may take the lock; it is the first one's turn; or that one sleeps, see `since`.
enum { NOTHING, MY_TURN, ASLEEP };
// Where a thread waits in the queue, and what the next one waits for. Its owner holds both locks from before anybody sees it.
struct mast_place {
    os_unfair_lock awake, first;    // free once the next one shall look and not sleep, and once it is the first
    uint32_t passed;                // the next one is the first
    uint32_t sleeps;                // the next one sleeps, or is about to: 1 on `awake`, 2 on `first`
    uint32_t woken;                 // the owner's own: `awake` is free
} __attribute__((aligned(128)));
// The place that this thread has for the next time. It gets the one of who was before it, as its own may still be looked at.
static pthread_key_t spare;
__attribute__((constructor)) static void places(void) { pthread_key_create(&spare, free); }

static int is_held(struct mast_lock *l) { return __atomic_load_n((uint32_t *)&l->lock, __ATOMIC_RELAXED) != 0; }
static uint32_t taken(struct mast_lock *l) { return __atomic_load_n(&l->taken, __ATOMIC_RELAXED); }
static void took(struct mast_lock *l) { __atomic_store_n(&l->taken, l->taken + 1, __ATOMIC_RELAXED); }
static int take(struct mast_lock *l) {
    if (is_held(l) || !os_unfair_lock_trylock(&l->lock)) return 0;
    took(l);
    return 1;
}
static void pause_for(int64_t ticks) {
    uint64_t from = clock_now();
    do PAUSE(); while ((int64_t)(clock_now() - from) < ticks);
}

static void wake_next(struct mast_place *mine) {
    if (mine->woken || !__atomic_load_n(&mine->sleeps, __ATOMIC_RELAXED)) return;
    mine->woken = 1;
    os_unfair_lock_unlock(&mine->awake);
}
// Nothing of the place is touched after the last line: it is the next one's then.
void mast_lock_pass(uint64_t place) {
    struct mast_place *mine = (struct mast_place *)place;
    int woken = mine->woken;
    __atomic_store_n(&mine->passed, 1, __ATOMIC_SEQ_CST);
    if (!woken) os_unfair_lock_unlock(&mine->awake);
    os_unfair_lock_unlock(&mine->first);
}

// Waits until this thread is the first in the queue. Whether it slept.
static int wait_for(struct mast_place *before) {
    int slept = 0;
    uint64_t from = clock_now();
    while (!__atomic_load_n(&before->passed, __ATOMIC_ACQUIRE)) {
        for (int i = 0; i < 4; i++) PAUSE();
        if ((int64_t)(clock_now() - from) < (slept ? READY : NEAR)) continue;
        __atomic_store_n(&before->sleeps, slept + 1, __ATOMIC_SEQ_CST);
        // Either this sees that it is the first, or who passes that on sees that this sleeps.
        if (slept || __atomic_load_n(&before->passed, __ATOMIC_SEQ_CST)) break;
        sleep_on(&before->awake, 0);
        os_unfair_lock_unlock(&before->awake);
        slept = 1;
        from = clock_now();
    }
    // Also if it is already: who was before is done with the place only when both are free.
    sleep_on(&before->awake, 0);
    os_unfair_lock_unlock(&before->awake);
    sleep_on(&before->first, 0);
    os_unfair_lock_unlock(&before->first);
    return slept;
}

static void sleep_for(struct mast_lock *l) {
    sleep_on(&l->lock, 0);
    took(l);
}
// The first in the queue takes the lock.
static void be_first(struct mast_lock *l, struct mast_place *mine, int slept) {
    uint64_t start = clock_now(), changed = start, now;
    int64_t turn = slept ? TURN : SHORT_TURN, wait = SELDOM / 8;
    uint32_t count = taken(l);
    int was_free = 0;
    do {
        pause_for(wait);
        int held = is_held(l);
        uint32_t c = taken(l);
        now = clock_now();
        // Free at two looks, and not taken between them.
        if (!held && was_free && c == count && take(l)) return;
        was_free = !held;
        if (c != count || !held) changed = now;
        else if ((int64_t)(now - changed) > LONG) {
            wake_next(mine);
            if ((int64_t)(now - changed) > STUCK) {
                __atomic_store_n(&l->since, start, __ATOMIC_RELAXED);
                __atomic_store_n(&l->wanted, ASLEEP, __ATOMIC_RELEASE);
                sleep_for(l);
                return;
            }
        }
        count = c;
        if (wait < SELDOM) wait *= 2;
        if ((int64_t)(now - start) > turn - COMING) wake_next(mine);
    } while ((int64_t)(now - start) < turn);
    // Only a thread that runs says this, so the lock isn't free for long.
    __atomic_store_n(&l->wanted, MY_TURN, __ATOMIC_RELAXED);
    for (start = now; !take(l);) {
        pause_for(OFTEN / 8);
        if ((int64_t)(clock_now() - start) > STUCK) { sleep_for(l); return; }
    }
}

// Whether a thread that isn't in the queue may take the lock.
static int may(struct mast_lock *l, uint64_t now) {
    uint32_t wanted = __atomic_load_n(&l->wanted, __ATOMIC_ACQUIRE);
    return !wanted || (wanted == ASLEEP && (int64_t)(now - __atomic_load_n(&l->since, __ATOMIC_RELAXED)) < LATE);
}
static int is_asked(struct mast_lock *l) { return __atomic_load_n(&l->asked, __ATOMIC_RELAXED) != 0; }
// Whether it got the lock out of turn. If it is the first one's turn meanwhile, that one goes before.
static int ask(struct mast_lock *l, uint64_t from) {
    int got = 0;
    __atomic_add_fetch(&l->asked, 1, __ATOMIC_RELAXED);
    for (uint64_t now = from; !(got = may(l, now) && take(l)) && (int64_t)(now - from) < ASKING; now = clock_now()) pause_for(OFTEN / 8);
    __atomic_sub_fetch(&l->asked, 1, __ATOMIC_RELAXED);
    return got;
}
// Whether it got the lock without the queue.
static int look(struct mast_lock *l) {
    static __thread uint64_t asks;
    uint64_t from = clock_now(), now = from;
    if (!may(l, now)) return 0;
    while (is_asked(l) && (int64_t)(clock_now() - from) < YIELD) pause_for(OFTEN / 8);
    // Often the holder only has to end what it does.
    for (int i = 0; i < 4; i++) {
        if (may(l, now) && take(l)) return 1;
        pause_for(OFTEN / 8);
    }
    now = clock_now();
    if ((int64_t)(now - asks) > REST) {
        int got = ask(l, now);
        asks = clock_now();
        if (got) return 1;
    }
    int64_t wait = OFTEN / 8;
    uint64_t last = from = clock_now();
    uint32_t count = taken(l);
    for (now = from; (int64_t)(now - from) < LOOKING && may(l, now); now = clock_now()) {
        uint32_t c = taken(l);
        if (c - count > 1 && (int64_t)(now - last) < BUSY * (int64_t)(c - count)) return 0;
        if (take(l)) return 1;
        count = c;
        last = now;
        pause_for(wait);
        if (wait < OFTEN) wait *= 2;
    }
    return 0;
}

void mast_lock_wait(struct mast_lock *l) {
    if (look(l)) return;
    int before = errno;
    struct mast_place *mine = pthread_getspecific(spare);
    if (mine) pthread_setspecific(spare, NULL);
    else if (!(mine = aligned_alloc(_Alignof(struct mast_place), sizeof *mine))) { sleep_for(l); errno = before; return; }
    *mine = (struct mast_place){ OS_UNFAIR_LOCK_INIT, OS_UNFAIR_LOCK_INIT, 0, 0, 0 };
    os_unfair_lock_lock(&mine->awake);
    os_unfair_lock_lock(&mine->first);
    struct mast_place *ahead = __atomic_exchange_n(&l->last, mine, __ATOMIC_ACQ_REL);
    be_first(l, mine, ahead ? wait_for(ahead) : 0);
    if (__atomic_load_n(&l->wanted, __ATOMIC_RELAXED)) __atomic_store_n(&l->wanted, NOTHING, __ATOMIC_RELAXED);
    // To wake a thread takes longer than most calls, so it is done without the lock.
    uint32_t sleeps = __atomic_load_n(&mine->sleeps, __ATOMIC_SEQ_CST);
    if (sleeps > mine->woken) mast_wake_next((uint64_t)mine);
    else mast_lock_pass((uint64_t)mine);
    pthread_setspecific(spare, ahead);
    errno = before;
}
#endif

// A lock that is held for a moment only, as a heap's: one word of memory. 1 if another thread had it. To sleep takes far longer than the
// others need, and so do all their looks at it, so each look is later than the one before.
uint64_t mast_lock_word(uint64_t at) {
    os_unfair_lock *l = (os_unfair_lock *)at;
    if (os_unfair_lock_trylock(l)) return 0;
    for (int i = 0, wait = 4; i < LOOKS; i++) {
        for (int k = 0; k < wait; k++) PAUSE();
        if (wait < 64) wait += wait / 2;
        if (!*(volatile uint32_t *)l && os_unfair_lock_trylock(l)) return 1;
    }
    sleep_on(l, SPIN);
    return 1;
}

static void sleep_on(os_unfair_lock *l, uint32_t how) {
#if defined(MAST_IOS)
    // It came with iOS 18, and is a weak symbol for an app that runs on 17.4 too.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"
    if (&os_unfair_lock_lock_with_flags) os_unfair_lock_lock_with_flags(l, how);
    else os_unfair_lock_lock(l);
#pragma clang diagnostic pop
#else
    os_unfair_lock_lock_with_flags(l, how);
#endif
}

#if defined(MAST_IOS)
// The end of a program stops its threads wherever they wait there, see ios/threads.c, and one that is gone from a queue would hold up all behind
// it. So on iOS nobody has a place: those who sleep are counted, with the time the first of them began. Once that is LATE ago, who comes new
// waits until all of them had the lock.

// Times are in 1024 ticks of the clock, about 43 microseconds on Apple silicon.
static uint32_t late, given_up;
// `sleepers`: how many in the low 12 bits, which round of them in the next 20, and since when in the high 32.
static uint32_t count_of(uint64_t s) { return s & 0xFFF; }
static uint32_t round_of(uint64_t s) { return s >> 12 & 0xFFFFF; }
static uint64_t made(uint32_t since, uint32_t round, uint32_t count) { return (uint64_t)since << 32 | (uint64_t)(round & 0xFFFFF) << 12 | count; }
static uint32_t now(void) { return (uint32_t)(mach_absolute_time() >> 10); }

__attribute__((constructor)) static void units(void) {
    mach_timebase_info_data_t t;
    mach_timebase_info(&t);
    uint64_t ticks = 1000000ull * t.denom / t.numer; // a millisecond
    late = (uint32_t)(ticks >> 10) + 1;
    given_up = (uint32_t)(ticks * 20 >> 10) + 1;
}

static void open_again(struct mast_lock *l) {
    __atomic_add_fetch(&l->turn, 1, __ATOMIC_SEQ_CST);
    os_sync_wake_by_address_all(&l->turn, 4, OS_SYNC_WAKE_BY_ADDRESS_NONE);
}

// Waits until those who sleep too long already had the lock. A sleeper may never get it, as its thread can be stopped or ended
// there, so nobody waits longer than for `given_up`: then another round begins without it.
static void let_them_first(struct mast_lock *l) {
    int before = errno;
    for (;;) {
        uint32_t turn = __atomic_load_n(&l->turn, __ATOMIC_SEQ_CST);
        uint64_t s = __atomic_load_n(&l->sleepers, __ATOMIC_SEQ_CST);
        if (!count_of(s)) break;
        uint32_t age = now() - (uint32_t)(s >> 32);
        if (age < late) break;
        if (age >= given_up) {
            if (__atomic_compare_exchange_n(&l->sleepers, &s, made(0, round_of(s) + 1, 0), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) open_again(l);
            continue;
        }
        os_sync_wait_on_address_with_timeout(&l->turn, turn, 4, OS_SYNC_WAIT_ON_ADDRESS_NONE, OS_CLOCK_MACH_ABSOLUTE_TIME, (uint64_t)(given_up - age) << 10);
    }
    errno = before;
}

static void sleep_for(struct mast_lock *l, uint32_t how);
void mast_lock_wait(struct mast_lock *l) {
    let_them_first(l);
    if (!*(volatile uint32_t *)&l->lock) {
        if (!os_unfair_lock_trylock(&l->lock)) sleep_for(l, 0);
        return;
    }
    for (int i = 0; i < LOOKS; i++) {
        if (!*(volatile uint32_t *)&l->lock && os_unfair_lock_trylock(&l->lock)) return;
        PAUSE();
    }
    sleep_for(l, SPIN);
}

static void sleep_for(struct mast_lock *l, uint32_t how) {
    uint64_t s = __atomic_load_n(&l->sleepers, __ATOMIC_RELAXED), mine;
    do mine = count_of(s) ? s + 1 : made(now(), round_of(s), 1);
    while (!__atomic_compare_exchange_n(&l->sleepers, &s, mine, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED));
    sleep_on(&l->lock, how);
    s = __atomic_load_n(&l->sleepers, __ATOMIC_RELAXED);
    do if (round_of(s) != round_of(mine) || !count_of(s)) return;
    while (!__atomic_compare_exchange_n(&l->sleepers, &s, count_of(s) == 1 ? made(0, round_of(s) + 1, 0) : s - 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED));
    // The last of a round: who waits outside comes in. If nobody came to wait, this costs no system call that matters.
    if (count_of(s) == 1 && now() - (uint32_t)(s >> 32) >= late) open_again(l);
}
void mast_lock_pass(uint64_t place) { (void)place; }
#endif
