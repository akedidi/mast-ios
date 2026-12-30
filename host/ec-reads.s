// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The functions of ec-quick.h for what programs read all the time and other threads change rarely: fiber-local values, `errno`, facts of the
// process, the time of day, variables of the environment, and text in other code pages. signatures/guest.s has them for x86-64 code, in the
// same order, and runtime/src/reads.rt says what the words are that they read. A word that is 0 sends the call the slow way.
//
// The arguments that a function has stay in their registers for the slow way. Those of x3 to x7 that it hasn't are free too.

#include "host/state.h"
#include "host/ec.h"
#include "host/ec-quick.h"

#define TEB_PEB 0x60
#define TEB_LAST_ERROR 0x68
#define PEB_DEBUGGED 0x02
#define PEB_IMAGE 0x10
#define PEB_PARAMETERS 0x20
#define PEB_PROCESSORS 0xB8
#define PARAMETERS_BLOCK 0x80
// See runtime/src/reads.rt. READS to FEATURES are in the PEB, the others in the TEB.
#define PEB_CLOCK 0xF00
#define PEB_READS 0xF18
#define PEB_TURN 0xF20
#define PEB_COOKIE 0xF40
#define PEB_FEATURES 0xF48
#define TEB_FLS 0x1880
#define TEB_READING 0x1888
#define TEB_ERRNO 0x1890
// The last rdtsc of the thread's.
#define THREAD_STAMP 0x218

// x16 = the place of the fiber's value w0. To 9 if there is none.
.macro VALUE_AT
    sub w16, w0, #1
    cmp w16, #4079
    b.hs 9f
    ldr x16, [x18, #TEB_FLS]
    cbz x16, 9f
    add x16, x16, w0, uxtw #3
.endm
ECQ FlsGetValue
    VALUE_AT
    str wzr, [x18, #TEB_LAST_ERROR]
    ldr x0, [x16]
    ret
9:  b _mast_ec_slow
ECQ FlsGetValue2
    VALUE_AT
    ldr x0, [x16]
    ret
9:  b _mast_ec_slow
// A value that isn't null says that the index is somebody's: whoever gives it back sets it to null.
ECQ FlsSetValue
    VALUE_AT
    ldr x17, [x16]
    cbz x17, 9f
    str x1, [x16]
    mov w0, #1
    ret
9:  b _mast_ec_slow
ECQ _errno
    ldr x16, [x18, #TEB_ERRNO]
    cbz x16, 9f
    mov x0, x16
    ret
9:  b _mast_ec_slow

ECQ IsDebuggerPresent
    ldr x16, [x18, #TEB_PEB]
    ldrb w16, [x16, #PEB_DEBUGGED]
    cmp w16, #0
    cset w0, ne
    ret
ECQ GetACP
    mov w0, #1252
    ret
ECQ GetOEMCP
    mov w0, #437
    ret
// The program itself, for no name.
.irp name, GetModuleHandleW, GetModuleHandleA
ECQ \name
    cbnz x0, 9f
    ldr x16, [x18, #TEB_PEB]
    ldr x16, [x16, #PEB_IMAGE]
    cbz x16, 9f
    mov x0, x16
    ret
9:  b _mast_ec_slow
.endr
// Of the only group, or of all.
ECQ GetActiveProcessorCount
    ands w16, w0, #0xFFFF
    b.eq 1f
    mov w17, #0xFFFF
    cmp w16, w17
    b.ne 9f
1:  ldr x16, [x18, #TEB_PEB]
    ldr w0, [x16, #PEB_PROCESSORS]
    ret
9:  b _mast_ec_slow
ECQ IsProcessorFeaturePresent
    cmp w0, #64
    b.hs 9f
    ldr x16, [x18, #TEB_PEB]
    ldr x16, [x16, #PEB_FEATURES]
    cbz x16, 9f
    lsr x16, x16, x0
    and w0, w16, #1
    ret
9:  b _mast_ec_slow

// w17 = the cookie, whose word is 0 as long as there is none.
.macro COOKIE
    ldr x16, [x18, #TEB_PEB]
    ldr x16, [x16, #PEB_COOKIE]
    cbz x16, 9f
    mov w17, w16
.endm
ECQ RtlEncodePointer
    COOKIE
    eor x0, x0, x17
    ror x0, x0, x17
    ret
9:  b _mast_ec_slow
ECQ RtlDecodePointer
    COOKIE
    neg x16, x17
    ror x0, x0, x16
    eor x0, x0, x17
    ret
9:  b _mast_ec_slow

// The counter's time and what the clock is ahead of it. The number before them is odd while the runtime changes them, and another one afterwards:
// the time holds if the counter was read between two looks at that number which are the same. So nothing may go in front of the first
// look, which the acquire and the `isb` see to, and nothing of it behind the second: a `dmb` for the words, and for the counter an
// address that depends on it. The thread's own rdtsc may be a little ahead of the counter, and no time is before that one's.
.irp name, GetSystemTimeAsFileTime, GetSystemTimePreciseAsFileTime
ECQ \name
    ldr x17, [x18, #TEB_PEB]
    ldr x8, [x18, #EC_TEB_THREAD]
    add x11, x17, #PEB_TURN
    ldar x12, [x11]
    tbnz w12, #0, 9f
    ldp x3, x4, [x11, #8]
    ldr x5, [x11, #24]
    ldr x6, [x17, #PEB_CLOCK]
    ldr x8, [x8, #THREAD_STAMP]
    adrp x15, _mast_ec_ahead@PAGE
    ldr w15, [x15, _mast_ec_ahead@PAGEOFF]
    isb
    mrs x16, cntvct_el0
    lsl x16, x16, x15
    subs x15, x16, x8
    csel x16, x8, x16, mi
    dmb ishld
    eor x15, x16, x16
    ldr x15, [x11, x15]
    cmp x15, x12
    b.ne 9f
    umulh x16, x16, x6
    cmp x16, x5
    b.hs 9f
    add x16, x16, x3
    cmp x16, x4
    csel x16, x4, x16, lo
    str x16, [x0]
    ret
9:  b _mast_ec_slow
.endr

// The value is another already. Like the other waits it keeps the program's reads behind its writes.
.irp name, WaitOnAddress, RtlWaitOnAddress
ECQ \name
    dmb ish
    cmp x2, #4
    b.ne 1f
    ldr w16, [x0]
    ldr w17, [x1]
    b 4f
1:  cmp x2, #8
    b.ne 2f
    ldr x16, [x0]
    ldr x17, [x1]
    b 4f
2:  cmp x2, #1
    b.ne 3f
    ldrb w16, [x0]
    ldrb w17, [x1]
    b 4f
3:  cmp x2, #2
    b.ne 9f
    ldrh w16, [x0]
    ldrh w17, [x1]
4:  cmp x16, x17
    b.eq 9f
    .ifc \name, WaitOnAddress
    mov w0, #1
    .else
    mov w0, #0
    .endif
    ret
9:  b _mast_ec_slow
.endr

// GetEnvironmentVariable: x0 the name, x1 where to, w2 how much room is there. The block has texts `NAME=value`, each with a zero, and one
// more. The thread says in its TEB which block it reads, and looks again whether that is still the process's: from then on the block stays,
// whatever other threads do, see `reads::new_block`. Only a full barrier between the two keeps the runtime from missing the one and this
// thread the other. What isn't plain goes the slow way: a letter past ASCII in a name, a `=`, a name in the room for the value.
//
// x4: the entry, w3: the name's first letter, x5 and x6: the 32 bytes that were looked at last, and a bit for each zero in them that
// is still ahead, one for each 4 bits. They are 32 aligned bytes, so never in a page that the text doesn't reach.
.macro ZEROS
    ldp q0, q1, [x5]
    cmeq v0.8h, v0.8h, #0
    cmeq v1.8h, v1.8h, #0
    uzp1 v0.16b, v0.16b, v1.16b
    shrn v0.8b, v0.8h, #4
    fmov x6, d0
    and x6, x6, #0x1111111111111111
.endm
// x16 = where the next zero is.
.macro NEXT_ZERO
1:  cbnz x6, 2f
    add x5, x5, #32
    ZEROS
    b 1b
2:  rbit x16, x6
    clz x16, x16
    add x16, x5, x16, lsr #1
.endm
.macro VARIABLE load, shift
    ldr x11, [x18, #TEB_PEB]
    ldr x16, [x11, #PEB_READS]
    cbz x16, 9f
    \load w3, [x0]
    sub w16, w3, #1
    cmp w16, #127
    b.hs 9f
    cmp w3, #'='
    b.eq 9f
    orr w3, w3, #32
    ldr x11, [x11, #PEB_PARAMETERS]
    ldr x4, [x11, #PARAMETERS_BLOCK]
    // It says so until all is read.
    add x15, x18, #(TEB_READING & ~0xFFF)
    add x15, x15, #(TEB_READING & 0xFFF)
3:  str x4, [x15]
    dmb ish
    mov x5, x4
    ldr x4, [x11, #PARAMETERS_BLOCK]
    cmp x4, x5
    b.ne 3b
    cbz x4, 8f
    tbnz w4, #0, 8f
    and x5, x4, #~31
    ZEROS
    ubfiz x16, x4, #1, #5
    lsr x6, x6, x16
    lsl x6, x6, x16
4:  ldrh w16, [x4]
    cbz w16, 7f
    cmp w16, #127
    b.hi 8f
    orr w16, w16, #32
    cmp w16, w3
    b.eq 6f
5:  NEXT_ZERO
    add x4, x16, #2
    sub x16, x6, #1
    and x6, x6, x16
    b 4b

    // The first letters are alike.
6:  mov x7, #0
1:  .if \shift
    \load w16, [x0, x7, lsl #\shift]
    .else
    \load w16, [x0, x7]
    .endif
    ldrh w17, [x4, x7, lsl #1]
    cbz w16, 3f
    cmp w16, #'='
    b.eq 8f
    cmp w16, #127
    b.hi 8f
    cmp w16, w17
    b.ne 2f
    add x7, x7, #1
    b 1b
2:  cmp w17, #127
    b.hi 8f
    eor w16, w16, w17
    cmp w16, #32
    b.ne 5b
    orr w17, w17, #32
    sub w17, w17, #'a'
    cmp w17, #26
    b.hs 5b
    add x7, x7, #1
    b 1b
3:  cmp w17, #'='
    b.eq 3f
    cbz w17, 8f
    b 5b
    // x4 and x12: the value and how long it is. The zero may be gone from where it was, if the program writes there itself.
3:  add x4, x4, x7, lsl #1
    add x4, x4, #2
    NEXT_ZERO
    subs x12, x16, x4
    b.lo 8f
    lsr x12, x12, #1
    // To 5 if only the room that it needs is asked for.
    cbz x1, 5f
    cmp x12, w2, uxtw
    b.hs 5f
    // Whoever begins again needs the name.
    add x16, x0, x7, lsl #\shift
    add x16, x16, #1
    cmp x16, x1
    b.lo 2f
    add x17, x1, x12, lsl #1
    add x17, x17, #1
    cmp x0, x17
    b.ls 8f
2:
.endm
.macro VARIABLE_END
6:  str wzr, [x18, #TEB_LAST_ERROR]
    stlr xzr, [x15]
    ret
7:  mov w16, #203
    str w16, [x18, #TEB_LAST_ERROR]
    stlr xzr, [x15]
    mov w0, #0
    ret
8:  stlr xzr, [x15]
9:  b _mast_ec_slow
.endm
ECQ GetEnvironmentVariableW
    VARIABLE ldrh, 1
    lsl x16, x12, #1
    subs x16, x16, #16
    b.lo 3f
    mov x8, #0
1:  ldr q0, [x4, x8]
    str q0, [x1, x8]
    add x8, x8, #16
    cmp x8, x16
    b.ls 1b
    // The last 8, some of them once more.
    ldr q0, [x4, x16]
    str q0, [x1, x16]
    b 4f
3:  mov x8, #0
1:  cmp x8, x12
    b.eq 4f
    ldrh w16, [x4, x8, lsl #1]
    strh w16, [x1, x8, lsl #1]
    add x8, x8, #1
    b 1b
4:  strh wzr, [x1, x12, lsl #1]
    mov w0, w12
    b 6f
5:  add w0, w12, #1
    VARIABLE_END
ECQ GetEnvironmentVariableA
    VARIABLE ldrb, 0
    mov x8, #0
1:  add x16, x8, #8
    cmp x16, x12
    b.hi 2f
    add x17, x4, x8, lsl #1
    ldr q0, [x17]
    ushr v1.8h, v0.8h, #7
    umaxv h1, v1.8h
    fmov w17, s1
    cbnz w17, 8f
    xtn v0.8b, v0.8h
    str d0, [x1, x8]
    mov x8, x16
    b 1b
2:  cmp x8, x12
    b.eq 3f
    ldrh w17, [x4, x8, lsl #1]
    cmp w17, #127
    b.hi 8f
    strb w17, [x1, x8]
    add x8, x8, #1
    b 2b
3:  strb wzr, [x1, x12]
    mov w0, w12
    b 6f
    // How long it is as bytes, which is only known of ASCII.
5:  mov x8, #0
1:  cmp x8, x12
    b.eq 4f
    ldrh w17, [x4, x8, lsl #1]
    cmp w17, #127
    b.hi 8f
    add x8, x8, #1
    b 1b
4:  add w0, w12, #1
    VARIABLE_END

// ASCII in the pages that have it as it is: x2 the text, w3 its length or -1, x4 where to, w5 the room. What else there is in the text sends the
// call the slow way, which begins again: so the two texts may not lie over each other.
.macro PAGES
    cbnz w1, 9f
    cbz w0, 1f
    mov w16, #65001
    cmp w0, w16
    b.eq 1f
    cmp w0, #1252
    b.ne 9f
1:  cbz x2, 9f
    tbnz w5, #31, 9f
.endm
// x12 = how many bytes or units there are, with the zero.
.macro COUNTED unit, shift
    mov w12, w3
    cmp w3, #0
    b.gt 4f
    cmn w3, #1
    b.ne 9f
    bic x12, x2, #15
    ldr q0, [x12]
    cmeq v0.\unit, v0.\unit, #0
    shrn v0.8b, v0.8h, #4
    fmov x8, d0
    lsl x11, x2, #2
    lsr x8, x8, x11
    lsl x8, x8, x11
    cbnz x8, 3f
2:  ldr q0, [x12, #16]!
    cmeq v0.\unit, v0.\unit, #0
    shrn v0.8b, v0.8h, #4
    fmov x8, d0
    cbz x8, 2b
3:  rbit x8, x8
    clz x8, x8
    add x12, x12, x8, lsr #2
    sub x12, x12, x2
    lsr x12, x12, #\shift
    add x12, x12, #1
    // Longer than any text may be.
    lsr x8, x12, #31
    cbnz x8, 9f
4:
.endm
ECQ MultiByteToWideChar
    PAGES
    COUNTED 16b, 0
    cbz w5, 5f
    cmp w5, w12
    b.lo 9f
    sub x16, x4, x2
    cmp x16, x12
    b.lo 9f
    neg x16, x16
    cmp x16, x12, lsl #1
    b.lo 9f
    mov x8, #0
    subs x11, x12, #16
    b.lo 2f
1:  ldr q0, [x2, x8]
    umaxv b2, v0.16b
    fmov w16, s2
    tbnz w16, #7, 9f
    ushll2 v1.8h, v0.16b, #0
    ushll v0.8h, v0.8b, #0
    add x16, x4, x8, lsl #1
    stp q0, q1, [x16]
    // And the last 16, some of them once more.
    cmp x8, x11
    b.eq 3f
    add x8, x8, #16
    cmp x8, x11
    csel x8, x11, x8, hi
    b 1b
2:  ldrb w16, [x2, x8]
    tbnz w16, #7, 9f
    strh w16, [x4, x8, lsl #1]
    add x8, x8, #1
    cmp x8, x12
    b.ne 2b
3:  mov w0, w12
    ret
    // Only how many.
5:  mov x8, #0
    subs x11, x12, #16
    b.lo 2f
1:  ldr q0, [x2, x8]
    umaxv b0, v0.16b
    fmov w16, s0
    tbnz w16, #7, 9f
    cmp x8, x11
    b.eq 3b
    add x8, x8, #16
    cmp x8, x11
    csel x8, x11, x8, hi
    b 1b
2:  ldrb w16, [x2, x8]
    tbnz w16, #7, 9f
    add x8, x8, #1
    cmp x8, x12
    b.ne 2b
    b 3b
9:  b _mast_ec_slow
// x6 and x7: a letter for what the page hasn't, and where to say that it was used.
ECQ WideCharToMultiByte
    orr x16, x6, x7
    cbnz x16, 9f
    tbnz w2, #0, 9f
    PAGES
    COUNTED 8h, 1
    cbz w5, 5f
    cmp w5, w12
    b.lo 9f
    sub x16, x4, x2
    cmp x16, x12, lsl #1
    b.lo 9f
    neg x16, x16
    cmp x16, x12
    b.lo 9f
    mov x8, #0
    subs x11, x12, #8
    b.lo 2f
1:  add x16, x2, x8, lsl #1
    ldr q0, [x16]
    umaxv h1, v0.8h
    fmov w16, s1
    cmp w16, #127
    b.hi 9f
    xtn v0.8b, v0.8h
    str d0, [x4, x8]
    cmp x8, x11
    b.eq 3f
    add x8, x8, #8
    cmp x8, x11
    csel x8, x11, x8, hi
    b 1b
2:  ldrh w16, [x2, x8, lsl #1]
    cmp w16, #127
    b.hi 9f
    strb w16, [x4, x8]
    add x8, x8, #1
    cmp x8, x12
    b.ne 2b
3:  mov w0, w12
    ret
5:  mov x8, #0
    subs x11, x12, #8
    b.lo 2f
1:  add x16, x2, x8, lsl #1
    ldr q0, [x16]
    umaxv h0, v0.8h
    fmov w16, s0
    cmp w16, #127
    b.hi 9f
    cmp x8, x11
    b.eq 3b
    add x8, x8, #8
    cmp x8, x11
    csel x8, x11, x8, hi
    b 1b
2:  ldrh w16, [x2, x8, lsl #1]
    cmp w16, #127
    b.hi 9f
    add x8, x8, #1
    cmp x8, x12
    b.ne 2b
    b 3b
9:  b _mast_ec_slow
