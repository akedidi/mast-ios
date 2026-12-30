// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The C runtime's small functions for ARM64EC code: text, memory, characters and numbers, as signatures/guest.s has them for x86-64 code, with the same
// results to the last bit. ec-quick.h has how a caller gets here and what holds in these functions.
//
// An access that is refused goes the slow way by itself as long as x9 is as it came, and all is done again. So the arguments stay in their registers up to
// the end, x8, x11, x12, x15, x16, x17 and v0 to v7 do the work, and x9 stays. What can't be done twice, as the target overlaps the source, is done here only
// within one page: there the first access is refused or none.
//
// A look at 16 bytes of text never takes a page that the text might not reach: it is one of 16 aligned bytes, or doesn't cross a page's end. A mask of
// what was found has 4 bits for each of the 16.

#include "host/ec-quick.h"

// Another name of the function that was just begun.
.macro ALSO name
.section __TEXT,__cstring,cstring_literals
Lalso_\@: .asciz "\name"
.section __DATA,__mast_ecq,regular,no_dead_strip
    .quad Lalso_\@, _mast_ecq_\name
.section __TEXT,__mast_ecq,regular,pure_instructions
.globl _mast_ecq_\name
_mast_ecq_\name:
.endm

// x8 = the mask of a comparison's result in a vector, which is lost.
.macro MASK n
    shrn v\n\().8b, v\n\().8h, #4
    fmov x8, d\n
.endm
// x8 = 4 times the number of the first byte in the mask x8, which isn't 0.
.macro FIRST
    rbit x8, x8
    clz x8, x8
.endm

// x12 = the first zero from `at` on. x8, x11 and v0 are used.
.macro END_OF at, unit
    bic x12, \at, #15
    ldr q0, [x12]
    cmeq v0.\unit, v0.\unit, #0
    MASK 0
    lsl x11, \at, #2
    lsr x8, x8, x11
    lsl x8, x8, x11
    cbnz x8, 2f
1:  ldr q0, [x12, #16]!
    cmeq v0.\unit, v0.\unit, #0
    MASK 0
    cbz x8, 1b
2:  FIRST
    add x12, x12, x8, lsr #2
.endm
ECQ strlen
    END_OF x0, 16b
    sub x0, x12, x0
    ret
// A branch with a condition can't leave the file.
Lslow:
    b _mast_ec_slow
ECQ wcslen
    tbnz w0, #0, Lslow
    END_OF x0, 8h
    sub x0, x12, x0
    lsr x0, x0, #1
    ret

// -1, 0 or 1 for w16 and w17.
.macro ORDER a, b
    cmp \a, \b
    cset w0, hi
    csinv w0, w0, wzr, hs
    ret
.endm
// x11 and x12 are where it is in both, x15 how many units are left. Within 16 bytes of a page's end it goes by single units.
.macro COMPARE load, vector, shift, counted
    mov x11, x0
    mov x12, x1
    .if \counted
    mov x15, x2
    .endif
1:
    .if \counted
    cbz x15, 5f
    .endif
    and x8, x11, #0xFFF
    and x16, x12, #0xFFF
    cmp x8, x16
    csel x8, x8, x16, hi
    cmp x8, #0xFF0
    b.hi 4f
    ldr q0, [x11]
    ldr q1, [x12]
    cmeq v1.\vector, v0.\vector, v1.\vector
    cmeq v0.\vector, v0.\vector, #0
    orn v0.16b, v0.16b, v1.16b
    MASK 0
    cbnz x8, 3f
    .if \counted
    subs x15, x15, #(16 >> \shift)
    b.ls 5f
    .endif
    add x11, x11, #16
    add x12, x12, #16
    b 1b
    // Where they differ or end.
3:  FIRST
    lsr x8, x8, #2
    .if \counted
    cmp x15, x8, lsr #\shift
    b.ls 5f
    .endif
    \load w16, [x11, x8]
    \load w17, [x12, x8]
    b 6f
4:  \load w16, [x11], #(1 << \shift)
    \load w17, [x12], #(1 << \shift)
    cmp w16, w17
    b.ne 6f
    .if \counted
    sub x15, x15, #1
    .endif
    cbnz w16, 1b
5:  mov w0, #0
    ret
6:  ORDER w16, w17
.endm
ECQ strcmp
    COMPARE ldrb, 16b, 0, 0
ECQ wcscmp
    COMPARE ldrh, 8h, 1, 0
ECQ strncmp
    COMPARE ldrb, 16b, 0, 1
ECQ wcsncmp
    COMPARE ldrh, 8h, 1, 1

ECQ memcmp
    mov x11, x0
    mov x12, x1
    mov x15, x2
    cmp x15, #16
    b.lo 5f
1:  cmp x15, #64
    b.lo 2f
    ldp q0, q1, [x11]
    ldp q2, q3, [x12]
    eor v0.16b, v0.16b, v2.16b
    eor v1.16b, v1.16b, v3.16b
    orr v0.16b, v0.16b, v1.16b
    umaxp v0.4s, v0.4s, v0.4s
    fmov x8, d0
    // It is one of these 32.
    cbnz x8, 2f
    add x11, x11, #32
    add x12, x12, #32
    sub x15, x15, #32
    b 1b
2:  ldr q0, [x11]
    ldr q1, [x12]
    cmeq v0.16b, v0.16b, v1.16b
    mvn v0.16b, v0.16b
    MASK 0
    cbnz x8, 4f
    subs x15, x15, #16
    b.eq 8f
    add x11, x11, #16
    add x12, x12, #16
    cmp x15, #16
    b.hs 2b
    // The last 16, of which some were looked at.
    sub x8, x15, #16
    add x11, x11, x8
    add x12, x12, x8
    mov x15, #16
    b 2b
4:  FIRST
    lsr x8, x8, #2
    ldrb w16, [x11, x8]
    ldrb w17, [x12, x8]
    ORDER w16, w17
5:  tbz x15, #3, 6f
    ldr x16, [x11], #8
    ldr x17, [x12], #8
    cmp x16, x17
    b.ne 7f
6:  tbz x15, #2, 6f
    ldr w16, [x11], #4
    ldr w17, [x12], #4
    cmp x16, x17
    b.ne 7f
6:  tbz x15, #1, 6f
    ldrh w16, [x11], #2
    ldrh w17, [x12], #2
    cmp x16, x17
    b.ne 7f
6:  tbz x15, #0, 8f
    ldrb w16, [x11]
    ldrb w17, [x12]
    ORDER w16, w17
    // The first byte counts most.
7:  rev x16, x16
    rev x17, x17
    ORDER x16, x17
8:  mov w0, #0
    ret

// memchr(at, byte, count): what is behind the first one may be in memory that isn't there, and is only looked at within its 16 bytes.
ECQ memchr
    cbz x2, 3f
    dup v1.16b, w1
    // x11: the end, or the last place that there is.
    adds x11, x0, x2
    csinv x11, x11, xzr, lo
    bic x12, x0, #15
    ldr q0, [x12]
    cmeq v0.16b, v0.16b, v1.16b
    MASK 0
    lsl x15, x0, #2
    lsr x8, x8, x15
    lsl x8, x8, x15
    cbnz x8, 2f
1:  add x12, x12, #16
    cmp x12, x11
    b.hs 3f
    ldr q0, [x12]
    cmeq v0.16b, v0.16b, v1.16b
    MASK 0
    cbz x8, 1b
2:  FIRST
    add x8, x12, x8, lsr #2
    cmp x8, x11
    csel x0, x8, xzr, lo
    ret
3:  mov x0, #0
    ret

// Goes the slow way if a page that is to be written has x86-64 code which was translated: the x86-64 version's writes are what drops the translation. One look at each
// page is enough, as at a translated write. Places that no program's memory is at have none. x8, x11, x15, x16 and x17 are used.
.macro NO_CODE at, n
    cbz \n, 18f
    sub x16, \n, #1
    adds x16, \at, x16
    b.cs Lslow
    lsr x11, x16, #47
    cbnz x11, Lslow
    lsr x16, x16, #12
    lsr x15, \at, #12
    adrp x17, _mast_ec_pages@PAGE
    ldr x17, [x17, _mast_ec_pages@PAGEOFF]
16: lsr x11, x15, #20
    ldr x11, [x17, x11, lsl #3]
    cbz x11, 17f
    ubfx x8, x15, #0, #20
    ldrb w11, [x11, x8]
    tbnz w11, #7, Lslow
17: cmp x15, x16
    add x15, x15, #1
    b.lo 16b
18:
.endm
// Goes the slow way if a refused access could come after a write that changed the source: if two places overlap and are on more than one page. x8 = how
// far they are apart. x11, x15 and x16 are used.
.macro ONCE to, from, n
    subs x8, \to, \from
    csneg x11, x8, x8, hs
    csel x15, \from, \to, hs
    cmp x11, \n
    b.hs 19f
    add x16, x15, x11
    add x16, x16, \n
    sub x16, x16, #1
    eor x16, x16, x15
    lsr x16, x16, #12
    cbnz x16, Lslow
19:
.endm
// `n` bytes from `from` to x12, with x0 as it is, and then to `then`. The places may overlap. Both ends are read before anything is written, and each part before
// it is; where the target begins within the source, it goes from the end to the beginning. `from` and `n` stay, and may be none of the registers that this uses.
.macro COPY from, n, then
    NO_CODE x12, \n
    ONCE x12, \from, \n
    cmp \n, #32
    b.hi 23f
    cmp \n, #16
    b.hs 22f
    tbnz \n, #3, 21f
    tbnz \n, #2, 20f
    cbz \n, 29f
    // One to three bytes: the first, the middle one and the last, which may be the same.
    lsr x11, \n, #1
    sub x15, \n, #1
    ldrb w8, [\from]
    ldrb w16, [\from, x11]
    ldrb w17, [\from, x15]
    strb w8, [x12]
    strb w16, [x12, x11]
    strb w17, [x12, x15]
29: \then
20: sub x15, \n, #4
    ldr w8, [\from]
    ldr w11, [\from, x15]
    str w8, [x12]
    str w11, [x12, x15]
    \then
21: sub x15, \n, #8
    ldr x8, [\from]
    ldr x11, [\from, x15]
    str x8, [x12]
    str x11, [x12, x15]
    \then
22: sub x15, \n, #16
    ldr q0, [\from]
    ldr q1, [\from, x15]
    str q0, [x12]
    str q1, [x12, x15]
    \then
    // x11 and x15: the ends of both.
23: add x11, \from, \n
    add x15, x12, \n
    cmp \n, #64
    b.hi 24f
    ldp q0, q1, [\from]
    ldp q2, q3, [x11, #-32]
    stp q0, q1, [x12]
    stp q2, q3, [x15, #-32]
    \then
    // A count that no memory has would wrap around.
24: lsr x17, \n, #47
    cbnz x17, Lslow
    cmp x8, \n
    b.lo 26f
    ldp q4, q5, [x11, #-64]
    ldp q6, q7, [x11, #-32]
    sub x15, x15, #64
    mov x16, \from
    mov x17, x12
25: ldp q0, q1, [x16]
    ldp q2, q3, [x16, #32]
    add x16, x16, #64
    stp q0, q1, [x17]
    stp q2, q3, [x17, #32]
    add x17, x17, #64
    cmp x17, x15
    b.lo 25b
    stp q4, q5, [x15]
    stp q6, q7, [x15, #32]
    \then
26: ldp q4, q5, [\from]
    ldp q6, q7, [\from, #32]
    add x17, x12, #64
27: ldp q0, q1, [x11, #-64]
    ldp q2, q3, [x11, #-32]
    sub x11, x11, #64
    stp q0, q1, [x15, #-64]
    stp q2, q3, [x15, #-32]
    sub x15, x15, #64
    cmp x15, x17
    b.hi 27b
    stp q4, q5, [x12]
    stp q6, q7, [x12, #32]
    \then
.endm
ECQ memcpy
.irp name, memmove, RtlMoveMemory, RtlCopyMemory
    ALSO \name
.endr
    mov x12, x0
    COPY x1, x2, ret
// With the target's size in x1. What isn't right is the runtime's to say.
ECQ memcpy_s
    ALSO memmove_s
    cmp x1, x3
    b.lo Lslow
    cbz x0, Lslow
    cbz x2, Lslow
    mov x12, x0
    COPY x2, x3, "b 1f"
1:  mov w0, #0
    ret

// `n` bytes of what v0 is full of, from `at` on, and back.
.macro FILL at, n
    NO_CODE \at, \n
    cmp \n, #16
    b.hs 32f
    fmov x8, d0
    tbnz \n, #3, 31f
    tbnz \n, #2, 30f
    cbz \n, 39f
    lsr x11, \n, #1
    sub x15, \n, #1
    strb w8, [\at]
    strb w8, [\at, x11]
    strb w8, [\at, x15]
39: ret
30: sub x15, \n, #4
    str w8, [\at]
    str w8, [\at, x15]
    ret
31: sub x15, \n, #8
    str x8, [\at]
    str x8, [\at, x15]
    ret
32: add x15, \at, \n
    cmp \n, #32
    b.hi 33f
    str q0, [\at]
    stur q0, [x15, #-16]
    ret
33: cmp \n, #64
    b.hi 34f
    stp q0, q0, [\at]
    stp q0, q0, [x15, #-32]
    ret
    // A count that no memory has would wrap around.
34: lsr x11, \n, #47
    cbnz x11, Lslow
    sub x15, x15, #64
    mov x11, \at
35: stp q0, q0, [x11]
    stp q0, q0, [x11, #32]
    add x11, x11, #64
    cmp x11, x15
    b.lo 35b
    stp q0, q0, [x15]
    stp q0, q0, [x15, #32]
    ret
.endm
ECQ memset
    dup v0.16b, w1
    FILL x0, x2
ECQ RtlFillMemory
    dup v0.16b, w2
    FILL x0, x1
ECQ RtlZeroMemory
    movi v0.2d, #0
    FILL x0, x1

// The first one or the zero, whichever comes first.
.macro FIND_FIRST load, vector, extend
    dup v1.\vector, w1
    bic x12, x0, #15
    ldr q0, [x12]
    cmeq v2.\vector, v0.\vector, v1.\vector
    cmeq v0.\vector, v0.\vector, #0
    orr v0.16b, v0.16b, v2.16b
    MASK 0
    lsl x15, x0, #2
    lsr x8, x8, x15
    lsl x8, x8, x15
    cbnz x8, 2f
1:  ldr q0, [x12, #16]!
    cmeq v2.\vector, v0.\vector, v1.\vector
    cmeq v0.\vector, v0.\vector, #0
    orr v0.16b, v0.16b, v2.16b
    MASK 0
    cbz x8, 1b
2:  FIRST
    add x12, x12, x8, lsr #2
    \load w8, [x12]
    cmp w8, w1, \extend
    csel x0, x12, xzr, eq
    ret
.endm
ECQ strchr
    FIND_FIRST ldrb, 16b, uxtb
ECQ wcschr
    tbnz w0, #0, Lslow
    FIND_FIRST ldrh, 8h, uxth

// The last one before the zero, or the zero itself. x11 has the bits of the first 16 bytes that belong to the text, x15 what was found.
.macro FIND_LAST vector, unit
    dup v1.\vector, w1
    lsl x8, x0, #2
    mov x11, #-1
    lsl x11, x11, x8
    bic x12, x0, #15
    mov x15, #0
1:  ldr q0, [x12]
    cmeq v2.\vector, v0.\vector, v1.\vector
    cmeq v0.\vector, v0.\vector, #0
    MASK 0
    ands x16, x8, x11
    MASK 2
    and x8, x8, x11
    b.ne 3f
    mov x11, #-1
    cbz x8, 2f
    clz x8, x8
    eor x8, x8, #63
    add x15, x12, x8, lsr #2
2:  add x12, x12, #16
    b 1b
    // The bits up to the first zero's first, and that one.
3:  sub x17, x16, #1
    eor x17, x17, x16
    ands x8, x8, x17
    b.eq 4f
    clz x8, x8
    eor x8, x8, #63
    add x15, x12, x8, lsr #2
4:
    .if \unit == 2
    and x15, x15, #~1
    .endif
    mov x0, x15
    ret
.endm
ECQ strrchr
    FIND_LAST 16b, 1
ECQ wcsrchr
    tbnz w0, #0, Lslow
    FIND_LAST 8h, 2

// x8 has the places among the 16 bytes at x12 that have the first of what is looked for, or the zero. x11 is one of them, and x16 how much was compared there.
.macro FIND_TEXT load, vector, unit
    \load w8, [x1]
    cbz w8, 7f
    dup v1.\vector, w8
    bic x12, x0, #15
    lsl x15, x0, #2
    mov x17, #-1
    lsl x17, x17, x15
1:  ldr q0, [x12]
    cmeq v2.\vector, v0.\vector, v1.\vector
    cmeq v0.\vector, v0.\vector, #0
    orr v0.16b, v0.16b, v2.16b
    MASK 0
    and x8, x8, x17
    mov x17, #-1
2:  cbz x8, 4f
    rbit x11, x8
    clz x11, x11
    mov x16, #((1 << (4 * \unit)) - 1)
    lsl x16, x16, x11
    bic x8, x8, x16
    add x11, x12, x11, lsr #2
    \load w15, [x11]
    cbz w15, 5f
    mov x16, #\unit
3:  \load w15, [x1, x16]
    cbz w15, 6f
    \load w3, [x11, x16]
    add x16, x16, #\unit
    cmp w15, w3
    b.eq 3b
    b 2b
4:  add x12, x12, #16
    b 1b
5:  mov x11, #0
6:  mov x0, x11
7:  ret
.endm
ECQ strstr
    FIND_TEXT ldrb, 16b, 1
ECQ wcsstr
    tbnz w0, #0, Lslow
    FIND_TEXT ldrh, 8h, 2

// x3 = the bytes of the text at x1, with its zero.
.macro LENGTH vector, unit
    END_OF x1, \vector
    sub x3, x12, x1
    add x3, x3, #\unit
.endm
ECQ strcpy
    LENGTH 16b, 1
    mov x12, x0
    COPY x1, x3, ret
ECQ wcscpy
    tbnz w1, #0, Lslow
    LENGTH 8h, 2
    mov x12, x0
    COPY x1, x3, ret
// The first write takes the target's zero away, so there is no second time: what goes over a page's end is x86-64 code's.
.macro APPEND_TEXT vector, unit
    LENGTH \vector, \unit
    END_OF x0, \vector
    add x8, x12, x3
    sub x8, x8, #1
    eor x8, x8, x12
    lsr x8, x8, #12
    cbnz x8, Lslow
    COPY x1, x3, ret
.endm
ECQ strcat
    APPEND_TEXT 16b, 1
ECQ wcscat
    orr w8, w0, w1
    tbnz w8, #0, Lslow
    APPEND_TEXT 8h, 2

// strncpy(to, from, count): zeros fill the rest. x4 = the bytes that there is room for, x3 = those of the text without its zero, or all of these.
.macro COPY_SOME vector
    cbz x4, 9f
    add x15, x1, x4
    bic x12, x1, #15
    ldr q0, [x12]
    cmeq v0.\vector, v0.\vector, #0
    MASK 0
    lsl x11, x1, #2
    lsr x8, x8, x11
    lsl x8, x8, x11
    cbnz x8, 2f
1:  add x12, x12, #16
    cmp x12, x15
    b.hs 3f
    ldr q0, [x12]
    cmeq v0.\vector, v0.\vector, #0
    MASK 0
    cbz x8, 1b
2:  FIRST
    add x12, x12, x8, lsr #2
    cmp x12, x15
    csel x15, x12, x15, lo
3:  sub x3, x15, x1
    ONCE x0, x1, x4
    mov x12, x0
    COPY x1, x3, "b 4f"
4:  add x12, x0, x3
    sub x4, x4, x3
    movi v0.2d, #0
    FILL x12, x4
9:  ret
.endm
// A count that can't be is the runtime's.
ECQ strncpy
    lsr x8, x2, #47
    cbnz x8, Lslow
    mov x4, x2
    COPY_SOME 16b
ECQ wcsncpy
    tbnz w1, #0, Lslow
    lsr x8, x2, #46
    cbnz x8, Lslow
    lsl x4, x2, #1
    COPY_SOME 8h

// Without a difference between A to Z and a to z. Other letters depend on the locale, and two different ones of those are the runtime's, which starts again.
.macro LOWER to, from
    // w8 is used.
    sub w8, \from, #65
    cmp w8, #26
    orr w8, \from, #32
    csel \to, w8, \from, lo
.endm
.macro LOWER_ALL to, from, vector
    sub \to\().\vector, \from\().\vector, v4.\vector
    cmhi \to\().\vector, v5.\vector, \to\().\vector
    and \to\().16b, \to\().16b, v6.16b
    orr \to\().16b, \to\().16b, \from\().16b
.endm
.macro COMPARE_LETTERS load, vector, shift, counted
    cbz x0, Lslow
    cbz x1, Lslow
    mov x11, x0
    mov x12, x1
    .if \counted
    mov x15, x2
    .endif
    movi v4.\vector, #65
    movi v5.\vector, #26
    movi v6.\vector, #32
1:
    .if \counted
    cbz x15, 5f
    .endif
    and x8, x11, #0xFFF
    and x16, x12, #0xFFF
    cmp x8, x16
    csel x8, x8, x16, hi
    cmp x8, #0xFF0
    b.hi 4f
    ldr q0, [x11]
    ldr q1, [x12]
    LOWER_ALL v2, v0, \vector
    LOWER_ALL v3, v1, \vector
    cmeq v2.\vector, v2.\vector, v3.\vector
    cmeq v0.\vector, v0.\vector, #0
    orn v0.16b, v0.16b, v2.16b
    MASK 0
    cbnz x8, 3f
    .if \counted
    subs x15, x15, #(16 >> \shift)
    b.ls 5f
    .endif
    add x11, x11, #16
    add x12, x12, #16
    b 1b
3:  FIRST
    lsr x8, x8, #2
    .if \counted
    cmp x15, x8, lsr #\shift
    b.ls 5f
    .endif
    \load w16, [x11, x8]
    \load w17, [x12, x8]
    b 6f
4:  \load w16, [x11], #(1 << \shift)
    \load w17, [x12], #(1 << \shift)
    .if \counted
    sub x15, x15, #1
    .endif
    cmp w16, w17
    b.ne 6f
    cbnz w16, 1b
5:  mov w0, #0
    ret
6:  cmp w16, w17
    b.eq 5b
    orr w8, w16, w17
    cmp w8, #127
    b.hi Lslow
    LOWER w16, w16
    LOWER w17, w17
    cmp w16, w17
    b.eq 1b
    ORDER w16, w17
.endm
ECQ _stricmp
    COMPARE_LETTERS ldrb, 16b, 0, 0
ECQ _wcsicmp
    COMPARE_LETTERS ldrh, 8h, 1, 0
ECQ _strnicmp
    COMPARE_LETTERS ldrb, 16b, 0, 1
ECQ _wcsnicmp
    COMPARE_LETTERS ldrh, 8h, 1, 1
// In place, and only what changes is written, as the text may be one that can't be. What was changed before a letter of the locale's stays as it is
// when the runtime does it again.
.macro CHANGE_LETTERS load, store, unit, first
    mov x12, x0
1:  \load w8, [x12], #\unit
    cmp w8, #127
    b.hi Lslow
    sub w11, w8, #\first
    cmp w11, #26
    b.hs 2f
    eor w8, w8, #32
    \store w8, [x12, #-\unit]
    b 1b
2:  cbnz w8, 1b
    ret
.endm
ECQ _strlwr
    CHANGE_LETTERS ldrb, sturb, 1, 65
ECQ _strupr
    CHANGE_LETTERS ldrb, sturb, 1, 97
ECQ _wcslwr
    CHANGE_LETTERS ldrh, sturh, 2, 65
ECQ _wcsupr
    CHANGE_LETTERS ldrh, sturh, 2, 97

// The first 128 characters are the same in every locale. The results have the bits of the runtime's table, see `text::kind`:
// upper case 1, lower case 2, digit 4, space 8, punctuation 0x10, control 0x20, blank 0x40, digit of base 16 0x80, letter 0x100. w8 = the character.
.macro ASCII wide
    .if \wide
    and w8, w0, #0xFFFF
    .else
    mov w8, w0
    .endif
    cmp w8, #127
    b.hi Lslow
.endm
// The bits if the character is one of `count` from `first` on.
.macro BETWEEN first, count, bits
    sub w11, w8, #\first
    mov w12, #\bits
    cmp w11, #\count
    csel w0, w12, wzr, lo
    ret
.endm
// On at 1 if it is none of `count` from `first` on, with the bit for small letters set before if they count too.
.macro UNLESS first, count, small
    .if \small
    orr w11, w8, #32
    sub w11, w11, #\first
    .else
    sub w11, w8, #\first
    .endif
    cmp w11, #\count
    b.hs 1f
.endm
// A letter's two bits as the result, or on.
.macro LETTER
    UNLESS 97, 26, 1
    ubfx w0, w8, #5, #1
    add w0, w0, #0x101
    ret
1:
.endm
.macro GIVES bits
    mov w0, #\bits
    ret
1:
.endm
.macro IS_UPPER
    BETWEEN 65, 26, 1
.endm
.macro IS_LOWER
    BETWEEN 97, 26, 2
.endm
.macro IS_DIGIT
    BETWEEN 48, 10, 4
.endm
.macro IS_ALPHA
    LETTER
    mov w0, #0
    ret
.endm
.macro IS_ALNUM
    LETTER
    BETWEEN 48, 10, 4
.endm
.macro IS_XDIGIT
    UNLESS 97, 6, 1
    GIVES 0x80
    BETWEEN 48, 10, 0x80
.endm
.macro IS_SPACE
    UNLESS 32, 1, 0
    GIVES 8
    BETWEEN 9, 5, 8
.endm
.macro IS_CNTRL
    UNLESS 127, 1, 0
    GIVES 0x20
    BETWEEN 0, 32, 0x20
.endm
.macro IS_GRAPH
    LETTER
    UNLESS 48, 10, 0
    GIVES 4
    BETWEEN 33, 94, 0x10
.endm
.macro IS_PRINT
    UNLESS 32, 1, 0
    GIVES 0x40
    IS_GRAPH
.endm
.macro IS_PUNCT
    UNLESS 97, 26, 1
    GIVES 0
    UNLESS 48, 10, 0
    GIVES 0
    BETWEEN 33, 94, 0x10
.endm
.macro TO_LOWER
    sub w11, w8, #65
    cmp w11, #26
    orr w11, w8, #32
    csel w0, w11, w8, lo
    ret
.endm
.macro TO_UPPER
    sub w11, w8, #97
    cmp w11, #26
    and w11, w8, #~32
    csel w0, w11, w8, lo
    ret
.endm
.macro CHARACTERS what, narrow, wide
ECQ \narrow
    ASCII 0
    \what
ECQ \wide
    ASCII 1
    \what
.endm
CHARACTERS IS_UPPER, isupper, iswupper
CHARACTERS IS_LOWER, islower, iswlower
CHARACTERS IS_DIGIT, isdigit, iswdigit
CHARACTERS IS_ALPHA, isalpha, iswalpha
CHARACTERS IS_ALNUM, isalnum, iswalnum
CHARACTERS IS_XDIGIT, isxdigit, iswxdigit
CHARACTERS IS_SPACE, isspace, iswspace
CHARACTERS IS_CNTRL, iscntrl, iswcntrl
CHARACTERS IS_GRAPH, isgraph, iswgraph
CHARACTERS IS_PRINT, isprint, iswprint
CHARACTERS IS_PUNCT, ispunct, iswpunct
CHARACTERS TO_LOWER, tolower, towlower
CHARACTERS TO_UPPER, toupper, towupper

// Whole numbers near one. The processor's instructions say nothing in the flags of what they rounded, and take no notice of the program's way of rounding. But
// they would take a number that is too small for its exponent for 0 where the program asked for that, so those between -1 and 1 that are that small go by
// their bits. What isn't a number and the infinities are the runtime's.
.macro WHOLE kind, instruction
ECQ \kind
    fmov x8, d0
    ubfx x11, x8, #52, #11
    cbz x11, 2f
    cmp x11, #0x7FF
    b.eq Lslow
    \instruction d0, d0
1:  ret
2:  lsl x11, x8, #1
    cbz x11, 1b
    and x8, x8, #0x8000000000000000
    .ifc \kind, floor
    cbz x8, 3f
    mov x8, #0xBFF0000000000000
    .endif
    .ifc \kind, ceil
    cbnz x8, 3f
    mov x8, #0x3FF0000000000000
    .endif
3:  fmov d0, x8
    ret
ECQ \kind\()f
    fmov w8, s0
    ubfx w11, w8, #23, #8
    cbz w11, 2f
    cmp w11, #0xFF
    b.eq Lslow
    \instruction s0, s0
1:  ret
2:  lsl w11, w8, #1
    cbz w11, 1b
    and w8, w8, #0x80000000
    .ifc \kind, floor
    cbz w8, 3f
    mov w8, #0xBF800000
    .endif
    .ifc \kind, ceil
    cbnz w8, 3f
    mov w8, #0x3F800000
    .endif
3:  fmov s0, w8
    ret
.endm
WHOLE floor, frintm
WHOLE ceil, frintp
WHOLE trunc, frintz
WHOLE round, frinta
// modf(number, whole): the part behind the point, with the number's sign, and the other one at x0.
.macro PART name, f, x, exponent, bits, one, sign
ECQ \name
    fmov \x\()8, \f\()0
    ubfx \x\()11, \x\()8, #\exponent, #\bits
    cmp \x\()11, #((1 << \bits) - 1)
    b.eq Lslow
    cmp \x\()11, #\one
    b.lo 2f
    frintz \f\()1, \f\()0
    fmov \x\()12, \f\()1
    cmp \x\()12, \x\()8
    b.eq 1f
    str \f\()1, [x0]
    fsub \f\()0, \f\()0, \f\()1
    ret
1:  str \f\()0, [x0]
    and \x\()8, \x\()8, #\sign
    fmov \f\()0, \x\()8
    ret
2:  and \x\()8, \x\()8, #\sign
    str \x\()8, [x0]
    ret
.endm
PART modf, d, x, 52, 11, 1023, 0x8000000000000000
PART modff, s, w, 23, 8, 127, 0x80000000
ECQ fabs
    fabs d0, d0
    ret
ECQ fabsf
    fabs s0, s0
    ret
// The root of a number below 0 is an error, which the runtime tells. One that is too small for its exponent is left to x86-64 code, see above.
.macro ROOT name, f, x, least, infinity
ECQ \name
    fmov \x\()8, \f\()0
    mov \x\()11, #\least
    sub \x\()12, \x\()8, \x\()11
    mov \x\()11, #(\infinity - \least)
    cmp \x\()12, \x\()11
    b.hi 1f
    fsqrt \f\()0, \f\()0
    ret
1:  lsl \x\()11, \x\()8, #1
    cbnz \x\()11, Lslow
    ret
.endm
ROOT sqrt, d, x, 0x0010000000000000, 0x7FF0000000000000
ROOT sqrtf, s, w, 0x00800000, 0x7F800000

// What kind of number, and which sign, by its bits without the sign.
.macro DOUBLE_BITS
    fmov x8, d0
    and x12, x8, #0x7FFFFFFFFFFFFFFF
    mov x11, #0x7FF0000000000000
    cmp x12, x11
.endm
.macro FLOAT_BITS
    fmov w8, s0
    and w12, w8, #0x7FFFFFFF
    mov w11, #0x7F800000
    cmp w12, w11
.endm
ECQ _finite
    DOUBLE_BITS
    cset w0, lo
    ret
ECQ _finitef
    FLOAT_BITS
    cset w0, lo
    ret
ECQ _isnan
    DOUBLE_BITS
    cset w0, hi
    ret
ECQ _isnanf
    FLOAT_BITS
    cset w0, hi
    ret
// Zero, subnormal, normal, infinity and NaN give 0, -2, -1, 1 and 2.
.macro FP_CLASS x, least
    b.hs 1f
    mov w0, #-1
    mov \x\()11, #\least
    cmp \x\()12, \x\()11
    b.hs 2f
    mov w0, #-2
    cmp \x\()12, #0
    csel w0, wzr, w0, eq
2:  ret
1:  cset w0, hi
    add w0, w0, #1
    ret
.endm
ECQ _fdclass
    FLOAT_BITS
    FP_CLASS w, 0x00800000
ECQ _dclass
    ALSO _ldclass
    DOUBLE_BITS
    FP_CLASS x, 0x0010000000000000
ECQ _fdsign
    fmov w8, s0
    lsr w8, w8, #16
    and w0, w8, #0x8000
    ret
ECQ _dsign
    ALSO _ldsign
    fmov x8, d0
    lsr x8, x8, #48
    and w0, w8, #0x8000
    ret
// From zero to infinity the positive kinds have bits 6 to 9, the negative ones 5 down to 2. A quiet NaN has bit 1, and one that signals bit 0.
ECQ _fpclass
    DOUBLE_BITS
    b.hi 3f
    mov w0, #9
    b.eq 1f
    mov w0, #8
    lsr x11, x12, #52
    cbnz x11, 1f
    cmp x12, #0
    mov w0, #6
    cinc w0, w0, ne
1:  tbz x8, #63, 2f
    mov w11, #11
    sub w0, w11, w0
2:  mov w11, #1
    lsl w0, w11, w0
    ret
3:  ubfx x0, x12, #51, #1
    add w0, w0, #1
    ret
