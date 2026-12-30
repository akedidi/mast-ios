// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// ARM64 versions of small functions of Windows, for ARM64EC code, which so stays in ARM64 code. signatures/guest.s has the same functions
// for x86-64 code, `NAME@quick`, and what a word in memory means is said there. `ECQ NAME` begins one, and that is all it takes: the host
// finds it by the record that this makes, see mast_ec_library in ec.c.
//
// - mast_ec_check gives its address when the program is about to call the export NAME, whose first bytes nobody changed. The arguments are
//   in x0 to x7 and v0 to v7, x18 is the TEB, x30 where it returns, x9 the export and x10 the caller's thunk for calls of x86-64 code.
// - It does the usual case and returns, or goes to _mast_ec_slow, which calls the export: with x0 to x7, x9, x10, x30, sp and
//   the vector registers with arguments as they came, and with nothing changed in memory. x8, x11, x12, x15, x16 and x17 are free. An ARM64EC
//   program's records have no x13, x14, x23, x24, x28 and v16 to v31, so those are never used.
// - It is a leaf: x30 stays where it is and sp as it is. A thread that is to stop goes on until the function returns, so that nobody
//   sees Mast's addresses in a CONTEXT, and stops then. So it waits for no other thread without a limit.
// - A load or store that the Mac refuses sends it the slow way too, by itself, and the x86-64 version meets the same: the
//   exception is where the program expects it. A function that changed something in memory that can't be changed twice puts 0 into x9 before
//   the next access: then the runtime sees to the page and the thread goes on at the same instruction, also after a handler of the
//   program's. Whoever goes the slow way after that puts the memory and x9 back first.
// - The Mac's own code may run ARM64EC code too, see mast_ec_from_native, and then x18 is 0. So whoever wants something of the TEB reads
//   it before that, and goes the slow way like for any other address where nothing is.
#pragma once

.macro ECQ name
.section __TEXT,__cstring,cstring_literals
Lecq_\@: .asciz "\name"
.section __DATA,__mast_ecq,regular,no_dead_strip
.p2align 3
    .quad Lecq_\@, _mast_ecq_\name
.section __TEXT,__mast_ecq,regular,pure_instructions
.p2align 5
.globl _mast_ecq_\name
_mast_ecq_\name:
.endm
