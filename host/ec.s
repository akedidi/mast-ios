// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// ARM64EC code: ARM64 code of x86-64 programs, which the Mac's processor runs as it is, beside code that is translated.
//
// Such code knows itself to be a part of an x86-64 program. Microsoft's "Overview of ARM64EC ABI conventions" says which register
// of x86-64's each of its registers is, so a thread's records are those of an x86-64 one whichever code it is in: all that
// looks at them, from exceptions to GetThreadContext, sees one CONTEXT. The eight registers without a partner of their own are
// in those of x87, as that page has it.
//
//     x0 rcx   x1 rdx   x2 r8    x3 r9    x4 r10   x5 r11   x8 rax   x19 r12  x20 r13  x21 r14  x22 r15
//     x25 rsi  x26 rdi  x27 rbx  x29 rbp  sp rsp   v0-v15 xmm0-xmm15   x18 the TEB
//     x30 mm0  x6 mm1   x7 mm2   x9 mm3   x10 mm4  x11 mm5  x12 mm6  x15 mm7
//     x16 and x17 the upper 16 bits of mm0 to mm3 and of mm4 to mm7
//
// mast_ec_run stands where x86_run does. mast_ec_next in ec.c runs translated code until that gets to ARM64EC code, by a call or a
// return, and then it is entered here. It leaves by the helpers below, whose addresses the loader writes into the
// image, or by a signal.

#include "host/state.h"
#include "host/arm.h"
#include "host/ec.h"

.text
.p2align 2

// mast_ec_run(thread, unused): runs the program until something stops it, and gives what, one of STOP_.
.globl _mast_ec_run
_mast_ec_run:
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    stp x19, x20, [sp, #16]
    mov x19, x0
    // What Mast did since the thread stopped may have left marks of its own in FPSR.
    mov x9, #EC_UNSURE
    str x9, [x19, #E_HAS]
    ldr x9, [x19, #E_READY]
    cbnz x9, 1f
    bl _mast_ec_ready
1:
Lnext:
    mov x0, x19
    bl _mast_ec_next
    cbz x0, Lenter
    cmp x0, #EC_CROSSED
    b.ne Lout
Lenter:
    mov x20, x0
    // Each time: translated code may have called the API since, and that a function of the program's, whose run set its own.
    mov x9, sp
    str x9, [x19, #E_HOST]
    mov w0, #1
    bl _os_set_custom_x18_abi_enabled
    ldr x18, [x19, #0x308]
    mov x9, #1
    str x9, [x19, #E_RUNS]
// From here until the program's code runs, a signal that wants the thread to stop sends it to Lagain, and nothing of its records
// has changed.
.globl _mast_ec_enters
_mast_ec_enters:
    ldr x9, [x19, #THREAD_SAFEPOINT]
    cbnz x9, _mast_ec_again
    ldr x9, [x19, #THREAD_ARM_HOW]
    cmp x9, #EC_WHOLE
    b.eq Lwhole
    // Reading and above all writing these takes the processor longer than all of the rest, and nearly always they have what they should.
    // The marks may be more than the program's own after a call: Arm's convention says that no call keeps them.
    add x9, x19, #(E_FPCR & ~0xFFF)
    ldp x10, x11, [x9, #(E_FPCR & 0xFFF)]
    mrs x12, fpcr
    cmp x12, x10
    b.eq 1f
    msr fpcr, x10
1:  ldr x12, [x19, #E_HAS]
    cmp x12, x11
    b.eq 2f
    cmn x12, #1
    b.ne 1f
    mrs x12, fpsr
    mov x13, #EC_MARKS
    and x12, x12, x13
    cmp x12, x11
    b.eq 2f
1:  msr fpsr, x11
2:
    ldp q0, q1, [x19, #(XMM0 + 32 * 0)]
    ldp q2, q3, [x19, #(XMM0 + 32 * 1)]
    ldp q4, q5, [x19, #(XMM0 + 32 * 2)]
    ldp q6, q7, [x19, #(XMM0 + 32 * 3)]
    ldp q8, q9, [x19, #(XMM0 + 32 * 4)]
    ldp q10, q11, [x19, #(XMM0 + 32 * 5)]
    ldp q12, q13, [x19, #(XMM0 + 32 * 6)]
    ldp q14, q15, [x19, #(XMM0 + 32 * 7)]
    ldp x0, x1, [x19, #RCX]
    ldp x2, x3, [x19, #0x40]
    ldp x4, x5, [x19, #R10]
    ldr x8, [x19, #RAX]
    ldr x30, [x19, #X87_AT(0)]
    ldr x6, [x19, #X87_AT(1)]
    ldr x7, [x19, #X87_AT(2)]
    ldr x9, [x19, #X87_AT(3)]
    ldr x10, [x19, #X87_AT(4)]
    ldr x11, [x19, #X87_AT(5)]
    ldr x12, [x19, #X87_AT(6)]
    ldr x15, [x19, #X87_AT(7)]
    ldr x27, [x19, #0x18]
    ldp x17, x29, [x19, #RSP]
    mov sp, x17
    ldp x25, x26, [x19, #0x30]
    ldr x16, [x19, #RIP]
    ldp x21, x22, [x19, #0x70]
    // The processor foretells where a `ret` goes by the calls before it. A thunk's `blr` was one, and all of Mast's own since then came
    // back: so what goes on behind it goes there by a `ret`, or that of the thunk and each further out are foretold wrongly.
    mov x17, x20
    ldp x19, x20, [x19, #0x60]
    cbz x17, 1f
    ret x16
1:  br x16

    // All registers at once, which only the return from a signal can do: the handler fills them in.
Lwhole:
.globl _mast_ec_filled
_mast_ec_filled:
    udf #0x4D45
.globl _mast_ec_entered
_mast_ec_entered:

// The helpers. The program's code may be stopped in them as anywhere else, up to mast_ec_again.
.globl _mast_ec_helpers
_mast_ec_helpers:

// __os_arm64x_check_icall and __os_arm64x_check_icall_cfg: x11 is a function's address, and x10 a thunk that calls an x86-64
// one of its kind. An ARM64EC function stays in x11. Else x9 gets the address, and x11 the thunk. No register that an argument may
// be in changes. __os_arm64x_check_call has an ARM64EC function in x9 and what stands for it in x86-64 code in x11: as long as
// nobody has changed the latter, it leads to the former. For an export of Mast's with an ARM64 version x11 gets that, see ec-quick.h.
.globl _mast_ec_check
_mast_ec_check:
    adrp x16, _mast_ec_map@PAGE
    ldr x16, [x16, _mast_ec_map@PAGEOFF]
    lsr x9, x11, #47
    cbnz x9, Lplain
    lsr x17, x11, #15
    ldrb w17, [x16, x17]
    ubfx x9, x11, #12, #3
    lsr w17, w17, w9
    tbz w17, #0, 1f
    ret
    // Is it such an export? The table has its address, the 8 bytes that it begins with as long as no hook is there, and its ARM64 version. The
    // place follows from the address, and is the next one for as long as another export has it, see mast_ec_library in ec.c.
1:  adrp x17, _mast_ec_quick@PAGE
    ldr x17, [x17, _mast_ec_quick@PAGEOFF]
    eor x9, x11, x11, lsr #EC_QUICK_BITS
    and x9, x9, #(((1 << EC_QUICK_BITS) - 1) << 5)
    add x17, x17, x9
    // x9 becomes 0 for its place. That goes into the next address, so that the rest is read after it: mast_ec_library writes it last.
2:  ldr x9, [x17]
    cmp x9, x11
    b.ne 3f
    sub x9, x9, x11
    add x17, x17, x9
.globl _mast_ec_looks
_mast_ec_looks:
    ldr x9, [x11]
    ldp x16, x17, [x17, #8]
    cmp x9, x16
    b.ne Lplain
    mov x9, x11
    mov x11, x17
    ret
3:  add x17, x17, #32
    cbnz x9, 2b
    // The x86-64 stand-in that a linker makes for an ARM64EC function that others find by its name:
    // mov rax, rsp; mov [rax+20h], rbx; push rbp; pop rbp; jmp. Nobody may have changed it. A page that isn't there is no such.
    ldr x17, [x11]
    movz x9, #0x8B48
    movk x9, #0x48C4, lsl #16
    movk x9, #0x5889, lsl #32
    movk x9, #0x5520, lsl #48
    cmp x17, x9
    b.ne Lplain
    ldr x17, [x11, #6]
.globl _mast_ec_looked
_mast_ec_looked:
    // 20h 55h 5Dh E9h, and then where to, from the end.
    movz w9, #0x5520
    movk w9, #0xE95D, lsl #16
    cmp w17, w9
    b.ne Lplain
    asr x17, x17, #32
    add x17, x17, x11
    add x17, x17, #14
    lsr x9, x17, #47
    cbnz x9, Lplain
    lsr x9, x17, #15
    ldrb w9, [x16, x9]
    ubfx x16, x17, #12, #3
    lsr w9, w9, w16
    tbz w9, #0, Lplain
    mov x11, x17
    ret
.globl _mast_ec_plain
_mast_ec_plain:
Lplain:
    mov x9, x11
    mov x11, x10
    // A compiler that calls memcpy and the like on its own account has no thunk for them, as Windows has ARM64EC code there. They get one
    // that does for any function whose arguments are all in registers of one sort, or on the stack.
    lsr x17, x11, #47
    cbnz x17, 1f
    adrp x16, _mast_ec_map@PAGE
    ldr x16, [x16, _mast_ec_map@PAGEOFF]
    lsr x17, x11, #15
    ldrb w17, [x16, x17]
    ubfx x16, x11, #12, #3
    lsr w17, w17, w16
    tbz w17, #0, 1f
    ret
1:  adrp x11, _mast_ec_thunk@PAGE
    ldr x11, [x11, _mast_ec_thunk@PAGEOFF]
    ret

// That thunk, of which the program's memory has a copy. The runtime knows its frame, see `ec::step`.
.globl _mast_ec_thunk_begins
_mast_ec_thunk_begins:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    sub sp, sp, #(32 + 64)
    ldp x16, x17, [x29, #16]
    stp x16, x17, [sp, #32]
    ldp x16, x17, [x29, #32]
    stp x16, x17, [sp, #48]
    ldp x16, x17, [x29, #48]
    stp x16, x17, [sp, #64]
    ldp x16, x17, [x29, #64]
    stp x16, x17, [sp, #80]
    ldr x16, 1f
    blr x16
.globl _mast_ec_thunk_returns
_mast_ec_thunk_returns:
    mov x0, x8
    mov sp, x29
    ldp x29, x30, [sp], #16
    ret
1:  .quad 0
.globl _mast_ec_thunk_ends
_mast_ec_thunk_ends:

// __os_arm64x_get_x64_information and __os_arm64x_set_x64_information: nobody says which kinds there are.
// STATUS_NOT_SUPPORTED.
.globl _mast_ec_information
_mast_ec_information:
    movz w0, #0x00BB
    movk w0, #0xC000, lsl #16
    ret

// From here on the thread is on its way out, which a signal doesn't keep it from.
.globl _mast_ec_again
_mast_ec_again:
    ldr x19, [x18, #EC_TEB_THREAD]
    mov x0, #STOP_SAFEPOINT
    b _mast_ec_left

// Out of the program's code: the host's stack, its way to round, and x18 as the Mac has it. The thread is in x19.
.macro out
    str xzr, [x19, #E_RUNS]
    ldr x9, [x19, #E_HOST]
    mov sp, x9
    mov x29, sp
    mrs x9, fpcr
    cbz x9, 9f
    msr fpcr, xzr
9:  mov w0, #0
    bl _os_set_custom_x18_abi_enabled
.endm

// The registers that both conventions know, to the records in x16. It changes x17.
.macro spill
    stp x0, x1, [x16, #RCX]
    stp x2, x3, [x16, #0x40]
    stp x4, x5, [x16, #R10]
    str x8, [x16, #RAX]
    str x27, [x16, #0x18]
    mov x17, sp
    stp x17, x29, [x16, #RSP]
    stp x25, x26, [x16, #0x30]
    stp x19, x20, [x16, #0x60]
    stp x21, x22, [x16, #0x70]
    stp q0, q1, [x16, #(XMM0 + 32 * 0)]
    stp q2, q3, [x16, #(XMM0 + 32 * 1)]
    stp q4, q5, [x16, #(XMM0 + 32 * 2)]
    stp q6, q7, [x16, #(XMM0 + 32 * 3)]
    stp q8, q9, [x16, #(XMM0 + 32 * 4)]
    stp q10, q11, [x16, #(XMM0 + 32 * 5)]
    stp q12, q13, [x16, #(XMM0 + 32 * 6)]
    stp q14, q15, [x16, #(XMM0 + 32 * 7)]
    mrs x17, fpcr
    str x17, [x16, #E_FPCR]
    mrs x17, fpsr
    str x17, [x16, #E_FPSR]
.endm

// FPCR as the MXCSR in the records in x16 has it, to `to`: control_of in ec.c. It changes `from`.
.macro control to, from
    ldr \from, [x16, #CPU_MXCSR]
    lsr \from, \from, #13
    ubfx \to, \from, #2, #1
    lsl \to, \to, #24
    bfi \to, \from, #23, #1
    lsr \from, \from, #1
    bfi \to, \from, #22, #1
.endm

// __os_arm64x_dispatch_call_no_redirect: a thunk calls the x86-64 function at x9, with its arguments in place. The function returns
// behind the thunk's `blr x16`. __os_arm64x_x64_jump goes to a function at x9 of either kind, whose arguments are
// where x86-64 has them, and which returns to where x30 says. Both are one: who is called finds the return address on the stack.
.globl _mast_ec_call
_mast_ec_call:
    ldr x16, [x18, #EC_TEB_THREAD]
    // The short way, for a quiet function that came by before: mast_ec_shorts has it. All that x86-64 code would see is in the records, as
    // mast_ec_crosses leaves it, for who stops the thread meanwhile. But nothing of them is loaded again: the thunk that called expects
    // no more than what the Mac's own convention keeps. FPSR stays as it is, since on x64 no call keeps MXCSR's marks.
    adrp x17, _mast_ec_shorts@PAGE
    add x17, x17, _mast_ec_shorts@PAGEOFF
    lsr x10, x9, #2
    eor x10, x10, x9, lsr #14
    ubfiz x10, x10, #5, #EC_SHORT_BITS
    add x17, x17, x10
    ldr x10, [x17]
    cmp x10, x9
    b.ne Llong
    // 0, so that the rest is read after it.
    sub x10, x10, x9
    add x17, x17, x10
    ldp x11, x12, [x17, #8]
    // What may have changed since: a function that ends all quiet, doors, draws of Direct3D 11 that wait and what is known of its context, a
    // tape, a trace, and a run that a jump left.
    adrp x6, _quiet_over@PAGE
    ldr w6, [x6, _quiet_over@PAGEOFF]
    adrp x7, _doors_in@PAGE
    ldr w7, [x7, _doors_in@PAGEOFF]
    orr w6, w6, w7
    adrp x7, _calls_rings@PAGE
    ldr w7, [x7, _calls_rings@PAGEOFF]
    orr w6, w6, w7
    adrp x7, _calls_on@PAGE
    ldr w7, [x7, _calls_on@PAGEOFF]
    orr w6, w6, w7
    adrp x7, _mast_tape@PAGE
    ldr w7, [x7, _mast_tape@PAGEOFF]
    orr w6, w6, w7
    ldr x7, [x16, #THREAD_PROCESS]
    ldr x7, [x7, #PROCESS_TRACE]
    orr x6, x6, x7
    // How the program rounds is all that FPCR may say, and the records have to know of it.
    control x17, x15
    mrs x7, fpcr
    eor x7, x7, x17
    orr x6, x6, x7
    ldr x7, [x16, #E_ONE]
    orr x6, x6, x7
    cbnz x6, Llong
    // Its page has the thunk's frame, but the one below may not be there yet.
    mov x15, sp
    tst x15, #0xFFF
    b.eq Llong
    ldr x7, [x16, #THREAD_FRAME]
    ldr x7, [x7, #8]
    add x7, x7, #16
    cmp x15, x7
    b.hi Llong
    ldur w7, [x30, #-4]
    movz w6, #0x0200
    movk w6, #0xD63F, lsl #16
    cmp w7, w6
    b.ne Llong
    // An object of the program's own may be the second argument: `guests` in bridge.c has the same places.
    tbz x12, #(32 + 1), 1f
    cbz x1, 1f
    lsr x7, x1, #28
    cmp x7, #0x11
    b.lo Llong
    sub x6, x7, #0x14
    cmp x6, #2
    b.lo Llong
    lsr x7, x1, #39
    cbnz x7, Llong
1:
    str x1, [x16, #RDX]
    stp x2, x3, [x16, #0x40]
    ldr x7, [x16, #CPU_FLAGS]
    stp x0, x7, [x16, #R10]
    str x11, [x16, #RIP]
    mov w7, w12
    stp x7, x11, [x16, #RAX]
    str x27, [x16, #0x18]
    str x7, [x16, #THREAD_EXPORT]
    str x30, [x15, #-8]!
    stp x15, x29, [x16, #RSP]
    stp x25, x26, [x16, #0x30]
    stp x19, x20, [x16, #0x60]
    stp x21, x22, [x16, #0x70]
    stp q0, q1, [x16, #(XMM0 + 32 * 0)]
    stp q2, q3, [x16, #(XMM0 + 32 * 1)]
    stp q4, q5, [x16, #(XMM0 + 32 * 2)]
    stp q6, q7, [x16, #(XMM0 + 32 * 3)]
    stp q8, q9, [x16, #(XMM0 + 32 * 4)]
    stp q10, q11, [x16, #(XMM0 + 32 * 5)]
    stp q12, q13, [x16, #(XMM0 + 32 * 6)]
    stp q14, q15, [x16, #(XMM0 + 32 * 7)]
    str x17, [x16, #E_FPCR]
    str x30, [x16, #E_RETURN]
    str xzr, [x16, #THREAD_ARM_HOW]
    // x19 is the thread, x20 the place in the table, x21 the program's stack, and x22 where it goes on. All four are in the records too.
    mov x19, x16
    mov x20, x12
    mov x21, x15
    mov x22, x30
    str xzr, [x19, #E_RUNS]
    ldr x10, [x19, #E_HOST]
    mov x29, x10
    sub sp, x10, #64
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    str x9, [sp, #32]
    // Small numbers may stay flushed to zero, as in a call on Windows: FPCR takes longer to write than all of the rest.
    tst x17, #0xC00000
    b.eq 1f
    msr fpcr, xzr
1:  add x10, x19, #THREAD_IN_GUEST
    stlr xzr, [x10]
    mov w0, #0
    bl _os_set_custom_x18_abi_enabled
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldr x9, [sp, #32]
    tbz x20, #32, 1f
    ldp x4, x5, [x21, #(8 + 32)]
    ldp x6, x7, [x21, #(8 + 48)]
1:  blr x9
    mov w9, w0
    tst x20, #(EC_SHORT_WORD << 32)
    csel x20, x0, x9, eq
    str x20, [x19, #RAX]
    mov w0, #1
    bl _os_set_custom_x18_abi_enabled
    ldr x18, [x19, #0x308]
    mov x16, x19
    // As in runs_again of ec.c. Only after that nobody else writes to the records, and what they say now counts: who stopped the thread meanwhile
    // may have given it another place, or have it return to one.
    mov x9, #1
    str x9, [x16, #THREAD_IN_GUEST]
    dmb ish
    control x12, x9
    str x12, [x16, #E_FPCR]
    mrs x9, fpcr
    cmp x9, x12
    b.eq 1f
    msr fpcr, x12
1:  ldr x9, [x16, #THREAD_SAFEPOINT]
    cbnz x9, _mast_ec_short_entered
    ldp x17, x29, [x16, #RSP]
    ldr x8, [x16, #RAX]
    ldr x9, [x16, #RIP]
    ldr x10, [x16, #RCX]
    ldr x11, [x16, #THREAD_ARM_HOW]
    ldr x12, [x16, #E_ONE]
    ldr x30, [x21]
    sub x9, x9, x10
    sub x10, x17, x21
    sub x15, x30, x22
    orr x9, x9, x10
    orr x11, x11, x12
    orr x9, x9, x11
    orr x9, x9, x15
    cbnz x9, _mast_ec_short_entered
    ldp x19, x20, [x16, #0x60]
    ldp x21, x22, [x16, #0x70]
    ldp x25, x26, [x16, #0x30]
    ldr x27, [x16, #0x18]
    add sp, x17, #8
    mov x9, #1
    str x9, [x16, #E_RUNS]
// From here on a signal that wants the thread to stop sends it to the end of this, where the records still are those of the stub's system
// call. One that came before did nothing, but what it is about can be seen.
.globl _mast_ec_short_enters
_mast_ec_short_enters:
    ldr x9, [x16, #THREAD_SAFEPOINT]
    cbnz x9, _mast_ec_short_entered
    ret
.globl _mast_ec_short_entered
_mast_ec_short_entered:
    mrs x9, fpsr
    str x9, [x16, #E_FPSR]
    mov x19, x16
    // Without a safepoint it goes on where the records say.
    ldr x9, [x16, #THREAD_SAFEPOINT]
    mov x0, #STOP_SAFEPOINT
    cmp x9, #0
    csel x0, x0, xzr, ne
    b _mast_ec_left
Llong:
    spill
    str x30, [x16, #E_RETURN]
    str x9, [x16, #RIP]
    mov x9, #EC_CALLS
    str x9, [x16, #THREAD_ARM_HOW]
    mov x19, x16
    out
    // What Mast can do at once for such a call, it does here: see mast_ec_crosses.
    mov x0, x19
    bl _mast_ec_crosses
    cbz x0, Lnext
    cmp x0, #EC_CROSSED
    b.eq Lenter
    b Lout

// __os_arm64x_dispatch_ret: a thunk is done with a call from x86-64 code, which goes on at x30.
.globl _mast_ec_return
_mast_ec_return:
    ldr x16, [x18, #EC_TEB_THREAD]
    spill
    str x30, [x16, #RIP]
    str xzr, [x16, #THREAD_ARM_HOW]
    mov x19, x16
    mov x0, #0

// Out of the program's code, with the stop in x0, or 0 if it goes on in other code, and the thread in x19.
.globl _mast_ec_left
_mast_ec_left:
    mov x20, x0
    out
    mov x0, x19
    bl _mast_ec_took
    cbz x20, Lnext
    mov x0, x20
Lout:
    // No `ret`, as mast_run_guest doesn't come here by a `bl`: the program's own calls are what is next to come back, see above.
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #32
    br x30
.globl _mast_ec_end
_mast_ec_end:

// uint64_t mast_ec_real(thread, function): a function of the Mac's library that takes real numbers alone, in the program's way to
// round. It gives the bits of d0.
.globl _mast_ec_real
_mast_ec_real:
    stp x29, x30, [sp, #-48]!
    mov x29, sp
    stp x19, x21, [sp, #16]
    str x24, [sp, #32]
    mov x19, x0
    mov x21, x1
    ldr d0, [x19, #XMM0]
    ldr d1, [x19, #(XMM0 + 16)]
    bl _mast_call_host
    fmov x0, d0
    ldr x24, [sp, #32]
    ldp x19, x21, [sp, #16]
    ldp x29, x30, [sp], #48
    ret

// Native code called such a function by its own address, so it runs as native code does, without a TEB. What it calls comes here from
// the handler of the fault that mast_ec_call made, with everything as at that call: the arguments past the fourth are where x86-64
// has them, and go to where native code has them.
.globl _mast_ec_from_native
_mast_ec_from_native:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    sub sp, sp, #64
    add x10, x29, #(16 + 32)
    ldp x4, x5, [x10]
    ldp x6, x7, [x10, #16]
    ldp q16, q17, [x10, #32]
    ldp q18, q19, [x10, #64]
    stp q16, q17, [sp]
    stp q18, q19, [sp, #32]
    mov x16, x9
    bl _mast_guest_entry
    // Its thunk has the result of x86-64 code in x8.
    mov x8, x0
    mov sp, x29
    ldp x29, x30, [sp], #16
    ret

// Where the Mac's code goes on that wanted to run what a translator of its own made, at x16, see mast_ec_side. Its registers stay.
.globl _mast_ec_free
_mast_ec_free:
    stp x29, x30, [sp, #-288]!
    mov x29, sp
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    stp x8, x9, [sp, #80]
    stp x10, x11, [sp, #96]
    stp x12, x13, [sp, #112]
    stp x14, x15, [sp, #128]
    str x16, [sp, #144]
    stp q0, q1, [sp, #160]
    stp q2, q3, [sp, #192]
    stp q4, q5, [sp, #224]
    stp q6, q7, [sp, #256]
    mov w0, #EC_OUTSIDE_FREE
    bl _mast_ec_side
    ldp q6, q7, [sp, #256]
    ldp q4, q5, [sp, #224]
    ldp q2, q3, [sp, #192]
    ldp q0, q1, [sp, #160]
    ldr x16, [sp, #144]
    ldp x14, x15, [sp, #128]
    ldp x12, x13, [sp, #112]
    ldp x10, x11, [sp, #96]
    ldp x8, x9, [sp, #80]
    ldp x6, x7, [sp, #64]
    ldp x4, x5, [sp, #48]
    ldp x2, x3, [sp, #32]
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #288
    br x16
