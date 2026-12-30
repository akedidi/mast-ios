// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The functions of ec-quick.h for threads, the time, locks and events: what each does is in signatures/guest.s, in the same order,
// and in runtime/src/sync.rt and cell.rt.
//
// The same words are read and written by x86-64 code at the same time, whose translation keeps x86's order: every atomic instruction is
// one with acquire and release, or has a `dmb`, and all others are ordered but for a store and a later load. Here:
// - Who takes something, a lock or a signal, does so by casal. Its acquire keeps everything after it behind it, and it reads what the release
//   of the one before wrote, by either kind of code, so all that was done under the lock is seen.
// - Who lets go does so by casal too. Its release keeps everything before it in front of it. As x86's, the pair also keeps
//   a load after it behind a store before it, by Arm's "barrier-ordered-before", which some programs count on; casa and casl take as long.
// - A casal that finds something else stores nothing and orders less. Then the function tries again, goes the slow way or says that it
//   didn't get the lock, which promises nothing.
// - Who only looks, and is content, loads with acquire: what was written before that word is seen.

#include "host/state.h"
#include "host/ec.h"
#include "host/ec-quick.h"

#define TEB_THREAD_ID 0x48
#define TEB_PROCESS_ID 0x40
#define TEB_PEB 0x60
#define TEB_LAST_ERROR 0x68
#define TEB_SLOTS 0x1480
#define TEB_MORE_SLOTS 0x1780
// What Mast has in the PEB, see process::OWN_IN_PEB.
#define PEB_HEAP 0x30
#define PEB_CLOCK 0xF00
#define PEB_CELLS 0xF08
#define PEB_CELL_LIMIT 0xF10
#define PEB_WAITERS 0x4000
// The last rdtsc of the thread's, and how much more each is, see `stamp` in cpu/src/integer.rt.
#define THREAD_STAMP 0x218
#define STAMP_STEP 16

.section __TEXT,__mast_ecq,regular,pure_instructions
.p2align 5
// The slow way: the export, by the thunk that the caller brought, or by Mast's, as in mast_ec_check. A thread that is to stop does so before
// its first instruction, where all is the program's: see `to_thunk` in ec.c.
.globl _mast_ec_slow
_mast_ec_slow:
    adr x16, _mast_ec_finish
    cmp x30, x16
    b.eq 2f
    lsr x17, x10, #47
    cbnz x17, 1f
    adrp x16, _mast_ec_map@PAGE
    ldr x16, [x16, _mast_ec_map@PAGEOFF]
    lsr x17, x10, #15
    ldrb w17, [x16, x17]
    ubfx x16, x10, #12, #3
    lsr w17, w17, w16
    tbz w17, #0, 1f
    mov x11, x10
    br x11
1:  adrp x11, _mast_ec_thunk@PAGE
    ldr x11, [x11, _mast_ec_thunk@PAGEOFF]
    br x11
2:  udf #0x4D47
.globl _mast_ec_slow_ends
_mast_ec_slow_ends:
// Where a function returns to if the thread is to stop, see mast_ec_signal.
.globl _mast_ec_finish
_mast_ec_finish:
    udf #0x4D46

ECQ GetCurrentThreadId
    ldr w0, [x18, #TEB_THREAD_ID]
    ret
ECQ GetCurrentProcessId
    ldr w0, [x18, #TEB_PROCESS_ID]
    ret
ECQ GetCurrentProcess
    mov x0, #-1
    ret
ECQ GetCurrentThread
    mov x0, #-2
    ret
ECQ GetProcessHeap
    ldr x0, [x18, #TEB_PEB]
    ldr x0, [x0, #PEB_HEAP]
    ret
ECQ RtlGetCurrentPeb
    ldr x0, [x18, #TEB_PEB]
    ret
.irp name, GetLastError, RtlGetLastWin32Error
ECQ \name
    ldr w0, [x18, #TEB_LAST_ERROR]
    ret
.endr
.irp name, SetLastError, RtlSetLastWin32Error
ECQ \name
    str w0, [x18, #TEB_LAST_ERROR]
    ret
.endr

// x16 = 0x1480 below the place of slot w0. To 9 if the thread has none.
.macro SLOT
    cmp w0, #64
    b.hs 1f
    add x16, x18, w0, uxtw #3
    b 2f
1:  cmp w0, #1088
    b.hs 9f
    ldr x16, [x18, #TEB_MORE_SLOTS]
    cbz x16, 9f
    add x16, x16, w0, uxtw #3
    sub x16, x16, #0x1000
    sub x16, x16, #(TEB_SLOTS + 512 - 0x1000)
2:
.endm
ECQ TlsGetValue
    SLOT
    str wzr, [x18, #TEB_LAST_ERROR]
    ldr x0, [x16, #TEB_SLOTS]
    ret
9:  b _mast_ec_slow
ECQ TlsGetValue2
    SLOT
    ldr x0, [x16, #TEB_SLOTS]
    ret
9:  b _mast_ec_slow
ECQ TlsSetValue
    SLOT
    str x1, [x16, #TEB_SLOTS]
    mov w0, #1
    ret
9:  b _mast_ec_slow

// x16 = units of 100 ns, from the same counter as rdtsc's, and never less than the thread's last rdtsc gave. To 9: where that isn't
// the clock.
.macro CLOCK
    ldr x17, [x18, #TEB_PEB]
    ldr x17, [x17, #PEB_CLOCK]
    cbz x17, 9f
    adrp x15, _mast_ec_ahead@PAGE
    ldr w15, [x15, _mast_ec_ahead@PAGEOFF]
    ldr x12, [x18, #EC_TEB_THREAD]
    ldr x11, [x12, #THREAD_STAMP]
    isb
    mrs x16, cntvct_el0
    lsl x16, x16, x15
    add x11, x11, #STAMP_STEP
    subs x15, x16, x11
    csel x16, x11, x16, mi
    str x16, [x12, #THREAD_STAMP]
    umulh x16, x16, x17
.endm
ECQ QueryPerformanceCounter
    CLOCK
    str x16, [x0]
    mov w0, #1
    ret
9:  b _mast_ec_slow
ECQ QueryInterruptTimePrecise
    CLOCK
    str x16, [x0]
    ret
9:  b _mast_ec_slow
ECQ QueryPerformanceFrequency
    mov w16, #(10000000 & 0xFFFF)
    movk w16, #(10000000 >> 16), lsl #16
    str x16, [x0]
    mov w0, #1
    ret
.irp name, GetTickCount, GetTickCount64
ECQ \name
    CLOCK
    mov w17, #10000
    udiv x0, x16, x17
    .ifc \name, GetTickCount
    mov w0, w0
    .endif
    ret
9:  b _mast_ec_slow
.endr

// A lock's word, for a turn of a loop that waits.
.macro PAUSE
    yield
.endm
ECQ RtlAcquireSRWLockExclusive
    mov w12, #200
    mov w17, #1
1:  mov x16, #0
    casal x16, x17, [x0]
    cbnz x16, 2f
    ret
2:  PAUSE
    subs w12, w12, #1
    b.eq 9f
    ldr x16, [x0]
    cbz x16, 1b
    b 2b
9:  b _mast_ec_slow
ECQ RtlReleaseSRWLockExclusive
    mov w16, #1
    casal x16, xzr, [x0]
    cmp x16, #1
    b.ne 9f
    ret
9:  b _mast_ec_slow
ECQ RtlTryAcquireSRWLockExclusive
    mov x16, #0
    mov w17, #1
    casal x16, x17, [x0]
    cmp x16, #0
    cset w0, eq
    ret
// One more reader: of a free lock, or of one that has readers and no thread that waits.
.irp name, RtlAcquireSRWLockShared, RtlTryAcquireSRWLockShared
ECQ \name
    ldr x16, [x0]
1:  cbz x16, 2f
    cmp x16, #16
    b.lo 9f
    tbnz w16, #1, 9f
2:  add x17, x16, #16
    orr x17, x17, #1
    mov x15, x16
    casal x16, x17, [x0]
    cmp x16, x15
    b.ne 1b
    mov w0, #1
    ret
9:  b _mast_ec_slow
.endr
ECQ RtlReleaseSRWLockShared
    ldr x16, [x0]
1:  tbnz w16, #1, 9f
    cmp x16, #17
    b.lo 9f
    sub x17, x16, #16
    csel x17, xzr, x17, eq
    mov x15, x16
    casal x16, x17, [x0]
    cmp x16, x15
    b.ne 1b
    ret
9:  b _mast_ec_slow

// A CRITICAL_SECTION: at 8 its LockCount, whose bit 0 says that it is free, at 12 how often its owner has it, and at 16 the owner. The
// fields behind the count are written by nobody else while a thread has it. They may be in the next page.
#define COUNT 8
#define DEPTH 12
#define OWNER 16
ECQ RtlEnterCriticalSection
    ldr w12, [x18, #TEB_THREAD_ID]
    ldr x16, [x0, #OWNER]
    cmp x16, x12
    b.eq 5f
    add x15, x0, #COUNT
    mov w11, #200
    // It is read first, as to write takes the memory from the thread that has it and will write next.
2:  ldr w16, [x15]
    tbz w16, #0, 3f
    sub w17, w16, #1
    mov w8, w16
    casal w8, w17, [x15]
    cmp w8, w16
    b.ne 3f
    mov x9, #0
    mov w17, #1
    str x12, [x0, #OWNER]
    str w17, [x0, #DEPTH]
    mov x0, #0
    ret
3:  PAUSE
    subs w11, w11, #1
    b.ne 2b
    b _mast_ec_slow
5:  ldr w16, [x0, #DEPTH]
    add w16, w16, #1
    str w16, [x0, #DEPTH]
    mov x0, #0
    ret
ECQ RtlTryEnterCriticalSection
    ldr w12, [x18, #TEB_THREAD_ID]
    ldr x16, [x0, #OWNER]
    cmp x16, x12
    b.eq 5f
    add x15, x0, #COUNT
    ldr w16, [x15]
2:  tbz w16, #0, 9f
    sub w17, w16, #1
    mov w8, w16
    casal w16, w17, [x15]
    cmp w16, w8
    b.ne 2b
    mov x9, #0
    mov w17, #1
    str x12, [x0, #OWNER]
    str w17, [x0, #DEPTH]
    mov w0, #1
    ret
5:  ldr w16, [x0, #DEPTH]
    add w16, w16, #1
    str w16, [x0, #DEPTH]
    mov w0, #1
    ret
9:  b _mast_ec_slow
ECQ RtlLeaveCriticalSection
    // Whichever thread calls, as sync.rt has it. One that nobody has is the runtime's.
    // The processor refuses an exchange over the edge of 16 bytes, and here that would be too late.
    tst x0, #3
    b.ne 9f
    ldr w16, [x0, #DEPTH]
    subs w16, w16, #1
    b.mi 9f
    b.ne 4f
    add x15, x0, #COUNT
    ldr w12, [x15]
    // Threads wait. Unless one is on its way already, which bit 1 says by being clear, the runtime wakes one.
    cmn w12, #2
    b.eq 1f
    tbnz w12, #1, 9f
1:  ldr w16, [x18, #TEB_THREAD_ID]
    mov x8, x9
    str xzr, [x0, #OWNER]
    mov x9, #0
    str wzr, [x0, #DEPTH]
2:  add w17, w12, #1
    mov w11, w12
    casal w12, w17, [x15]
    cmp w12, w11
    b.ne 3f
    mov x0, #0
    ret
    // Another came meanwhile.
3:  cmn w12, #2
    b.eq 2b
    tbz w12, #1, 2b
    mov w17, #1
    str x16, [x0, #OWNER]
    str w17, [x0, #DEPTH]
    mov x9, x8
    b _mast_ec_slow
4:  str w16, [x0, #DEPTH]
    mov x0, #0
    ret
9:  b _mast_ec_slow

// Nobody waits. With acquire the word is read after what the caller wrote, if that was a release: the unlocking of the lock
// that belongs to it, or a word of its own.
.irp name, RtlWakeConditionVariable, RtlWakeAllConditionVariable
ECQ \name
    ldar x16, [x0]
    cbnz x16, 9f
    ret
9:  b _mast_ec_slow
.endr
// Nobody waits for the address, nor for another with its place, see `waiters_at` in runtime/src/sync.rt. Who waits counts himself first
// and reads the word then, and here the word was written first: only a full barrier keeps both from missing the other.
.irp name, WakeByAddressSingle, WakeByAddressAll, RtlWakeAddressSingle, RtlWakeAddressAll
ECQ \name
    dmb ish
    ldr x17, [x18, #TEB_PEB]
    lsr x16, x0, #2
    eor x16, x16, x0, lsr #12
    and x16, x16, #1023
    add x17, x17, #PEB_WAITERS
    ldr w16, [x17, x16, lsl #2]
    cbnz w16, 9f
    ret
9:  b _mast_ec_slow
.endr

// One that is done already. What was made before it was is seen with it.
.irp name, InitOnceExecuteOnce, RtlRunOnceExecuteOnce
ECQ \name
    ldar x16, [x0]
    and w17, w16, #3
    cmp w17, #2
    b.ne 9f
    cbz x3, 1f
    and x16, x16, #~3
    str x16, [x3]
1:
    .ifc \name, InitOnceExecuteOnce
    mov w0, #1
    .else
    mov w0, #0
    .endif
    ret
9:  b _mast_ec_slow
.endr

// Events, semaphores and mutexes. x11 = the word's place, w12 = the generation, w8 = the kind: 1 an event that stays set, 2 one that
// resets, 3 a semaphore, 4 a mutex. To 9 if the handle x0 has none, as all of a program that is traced.
.macro CELL
    ldr x17, [x18, #TEB_PEB]
    sub x15, x0, #4
    ldr x16, [x17, #PEB_CELL_LIMIT]
    cmp x15, x16
    b.hs 9f
    tst x15, #3
    b.ne 9f
    ldr x11, [x17, #PEB_CELLS]
    add x16, x11, x15, lsl #1
    ldr x12, [x16]
    ands w8, w12, #127
    b.eq 9f
    and w15, w12, #~127
    add x11, x11, x15
    lsr x12, x12, #32
.endm
// x16 = the word, as long as its high half is what the slot said. Else to 9.
.macro WORD
    ldar x16, [x11]
    lsr x17, x16, #32
    cmp w17, w12
    b.ne 9f
.endm
// x17 in the place of x16, or once more from 1.
.macro CHANGE again
    mov x15, x16
    casal x15, x17, [x11]
    cmp x15, x16
    b.ne \again
.endm
ECQ SetEvent
    CELL
    cmp w8, #2
    b.hi 9f
1:  WORD
    orr x17, x16, #1
    CHANGE 1b
    mov w0, #1
    ret
9:  b _mast_ec_slow
ECQ ResetEvent
    CELL
    cmp w8, #2
    b.hi 9f
1:  WORD
    and x17, x16, #~1
    CHANGE 1b
    mov w0, #1
    ret
9:  b _mast_ec_slow
// Not for a program that wants the count from before.
ECQ ReleaseSemaphore
    CELL
    cmp w8, #3
    b.ne 9f
    cbnz x2, 9f
    cmp w1, #0
    b.le 9f
1:  WORD
    add w17, w1, w16
    ldr w15, [x11, #8]
    cmp w17, w15
    b.hi 9f
    bfi x17, x12, #32, #32
    CHANGE 1b
    mov w0, #1
    ret
9:  b _mast_ec_slow
ECQ WaitForSingleObject
    CELL
    cmp w8, #3
    b.hi 5f
    b.eq 1f
    cmp w8, #1
    b.eq 3f
1:  WORD
    cbz w16, 3f
    sub x17, x16, #1
    CHANGE 1b
2:  mov w0, #0
    ret
// The word stays as it is. Programs count on a call like this to keep their reads behind their writes.
3:  dmb ish
    WORD
    cbz w16, 4f
    cmp w8, #1
    b.eq 2b
    b 1b
4:  cbnz w1, 9f
    mov w0, #0x102
    ret
// A mutex. Its word has the thread's number, and from bit 54 on how often more than once the thread has it.
5:  ldr w8, [x18, #TEB_THREAD_ID]
6:  ldar x16, [x11]
    lsr x17, x16, #32
    cbnz w16, 7f
    cmp w17, w12
    b.ne 9f
    orr x17, x16, x8
    CHANGE 6b
    mov w0, #0
    ret
7:  and w17, w17, #~0x3FC00000
    cmp w17, w12
    b.ne 9f
    cmp w16, w8
    b.ne 8f
    mov x17, #0x40000000000000
    add x17, x16, x17
    tbnz x17, #62, 9f
    CHANGE 6b
    mov w0, #0
    ret
8:  cbnz w1, 9f
    dmb ish
    ldr x17, [x11]
    cmp x17, x16
    b.ne 6b
    mov w0, #0x102
    ret
9:  b _mast_ec_slow
ECQ ReleaseMutex
    CELL
    cmp w8, #4
    b.ne 9f
    ldr w8, [x18, #TEB_THREAD_ID]
1:  ldar x16, [x11]
    cmp w16, w8
    b.ne 9f
    lsr x17, x16, #32
    cmp w17, w12
    b.ne 2f
    lsl x17, x17, #32
    CHANGE 1b
    mov w0, #1
    ret
2:  and w17, w17, #~0x3FC00000
    cmp w17, w12
    b.ne 9f
    mov x17, #0x40000000000000
    sub x17, x16, x17
    CHANGE 1b
    mov w0, #1
    ret
9:  b _mast_ec_slow
