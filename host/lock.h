// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The runtime's lock, see host/lock.c. host/threads.s has it, and knows these places.

#pragma once
#include <os/lock.h>
#include <stdint.h>

struct mast_place;
struct mast_lock {
    os_unfair_lock lock;
    uint32_t taken;             // one more each time that it is taken, which only its holder writes: who waits sees how busy it is
    char apart[120];            // the lock's line of the cache is its own
#if defined(MAST_IOS)
    uint32_t unused, turn;      // one more each time that those who wait outside may come in
    uint64_t sleepers;          // 0 in its low 12 bits if nobody sleeps
#else
    uint64_t since;             // when the first of those who wait began, for one that sleeps
    uint16_t wanted;            // what it wants of who comes: 0 nothing
    uint16_t asked;             // how many ask to have it out of turn
    char apart_too[116];
    struct mast_place *last;    // of those who wait, who came last
#endif
};
#if !defined(MAST_IOS)
_Static_assert(__builtin_offsetof(struct mast_lock, taken) == 4 && __builtin_offsetof(struct mast_lock, wanted) == 136 && __builtin_offsetof(struct mast_lock, asked) == 138 && sizeof(struct mast_lock) <= 264, "host/threads.s has them");
#else
_Static_assert(__builtin_offsetof(struct mast_lock, sleepers) == 136, "host/threads.s has it");
#endif
void mast_lock_wait(struct mast_lock *lock);
// The next of those who wait is the first now. `mast_wake_next` in host/share.c does that once this thread lets the lock go.
void mast_lock_pass(uint64_t place);
void mast_wake_next(uint64_t place);
