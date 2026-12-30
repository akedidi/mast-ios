// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The heap for ARM64EC code: what signatures/guest.s does of HeapAlloc, HeapFree, malloc and the like for x86-64 code, as ARM64 code, so that such a
// caller needs no crossing. runtime/src/heap.rt has the stocks that both take from, and says what a block's header is. ec-quick.h has how a caller gets
// here and what holds in these functions.
//
// Each does the usual case, or goes to mast_ec_slow with nothing changed in memory: then the export is called as ever, and the runtime finds a block that
// was freed twice, a damaged header, a heap without a stock or a flag that needs it. Until that is decided only x8, x11, x12, x15, x16 and x17 are used.
// A list can't be changed twice. So a block's bytes are written while it is still on its list, and its header once as it is: if the program
// closed the page, then the access is refused before anything changed. After that x9 becomes 0.
//
// Why ARM's order of memory needs no barrier in here, though x86-64 code has an order by itself:
// - A stock is its thread's alone. Translated code, this code and the runtime use it on that thread, one after the other, and a processor always sees
//   its own writes in their order. The runtime empties the stock of a thread that ends on that thread, or once the Mac has stopped it, which orders all.
// - A block's header is written before the program has the block's address. To give that to another thread in order is the program's to do, as with
//   what it writes into the block; translated code does so with every write. So whoever frees it there reads the header that was written here.
// - Blocks go from one thread's stock to another's only by the heap's own lists in the runtime, under a lock that acquires and releases.
// - The cookie and the stock's place in the heap's page are written before anyone has the heap's handle, and stay.
//
// A thread may be ended at each instruction. So a list never has a block that isn't whole: a block's header is complete before the list gets it, and the
// block is off the list before its header changes. What such an end can cost is a block.

#include "host/ec-quick.h"

// In a heap's page, see OF_PAGE in heap.rt.
#define COOKIE 0xF00
#define STOCK 0xF08
// Of a stock: the heap's handle, the first block of each class, and how many they are.
#define LISTS 8
#define LENGTHS 520
#define MOST 1024
#define FULL 32

.macro PROCESS_HEAP
    ldr x16, [x18, #0x60]
    ldr x16, [x16, #0x30]
.endm
// The class of a size up to MOST, which is that of 16 bytes for 0 too.
.macro CLASS to, size
    add \to, \size, #15
    lsr \to, \to, #4
    subs \to, \to, #1
    csel \to, \to, xzr, hs
.endm
// x12 = the lists of this thread's stock of the heap, which is in x16 or x0, and x17 = the cookie.
.macro STOCK_OF heap
    ldr x12, [\heap, #STOCK]
    cbz x12, Lslow
    add x12, x12, x18
    ldr x8, [x12], #LISTS
    cmp x8, \heap
    b.ne Lslow
    ldr x17, [\heap, #COOKIE]
.endm

// The first block of the class x15 in the stock x12: x11, with x8 = the word in its header and x17 = the cookie ^ the block.
.macro FIND
    ldr x11, [x12, x15, lsl #3]
    cbz x11, Lslow
    // The header has the next one, and its check.
    ldp x8, x16, [x11, #-16]
    eor x17, x17, x11
    eor x16, x16, x8
    eor x16, x16, x17
    cmn x16, #1
    b.ne Lslow
.endm
// Takes the first block of the class off its list. x8 = the word in its header, and is used. `lengths` = where the lengths are.
.macro TAKE_OFF class, lengths
    and x8, x8, #0x00FFFFFFFFFFFFFF
    str x8, [x12, \class, lsl #3]
    add \lengths, x12, #(LENGTHS - LISTS)
    ldrb w8, [\lengths, \class]
    sub w8, w8, #1
    strb w8, [\lengths, \class]
.endm
// The header of the block `at` in use. x17 = the cookie ^ the block.
.macro HEADER at, size
    lsl x8, \size, #1
    orr x8, x8, #1
    eor x8, x8, x17
    stp \size, x8, [\at, #-16]
.endm
.macro TAKE size
    eon x16, x8, x17
    stur x16, [x11, #-8]
    mov x9, #0
    TAKE_OFF x15, x16
    HEADER x11, \size
.endm
// Zeros for the first bytes of the block, x16, and for what is left of the last 16.
.macro CLEAR
    add x16, x16, #15
    ands x16, x16, #~15
    b.eq 6f
    movi v0.2d, #0
5:  sub x16, x16, #16
    str q0, [x11, x16]
    cbnz x16, 5b
6:
.endm

// The block `at`, which must be in use and may have to be no larger: x8 = its size, and x17 = the cookie, as it is at first, ^ the block.
.macro IN_USE at, largest
    ldp x8, x16, [\at, #-16]
    .ifnb \largest
    cmp x8, #\largest
    b.hi Lslow
    .endif
    eor x17, x17, \at
    lsl x11, x8, #1
    orr x11, x11, #1
    eor x11, x11, x17
    cmp x11, x16
    b.ne Lslow
.endm
// w8 = how many blocks of the class x15 there are, of which there may be one more. `lengths` = where that is.
.macro ROOM lengths
    add \lengths, x12, #(LENGTHS - LISTS)
    ldrb w8, [\lengths, x15]
    cmp w8, #FULL
    b.hs Lslow
.endm
// Puts the block `at` on the list of the class x15. x17 = the cookie ^ the block. x8 and x16 are used.
.macro PUT at, lengths
    ldr x8, [x12, x15, lsl #3]
    orr x8, x8, x15, lsl #56
    eon x16, x17, x8
    stp x8, x16, [\at, #-16]
    str \at, [x12, x15, lsl #3]
    ldrb w8, [\lengths, x15]
    add w8, w8, #1
    strb w8, [\lengths, x15]
.endm
.macro GIVE at
    IN_USE \at, MOST
    CLASS x15, x8
    ROOM x11
    stur x16, [\at, #-8]
    mov x9, #0
    PUT \at, x11
.endm

// HeapReAlloc and realloc of the block `at` to `size` bytes, and back with it. x12 and x17 as STOCK_OF has them.
.macro RESIZE at, size
    IN_USE \at, MOST
    cmp \size, #MOST
    b.hi Lslow
    CLASS x15, x8
    CLASS x16, \size
    cmp x15, x16
    b.ne 2f
    // As heap::resize: only a size of the same class stays where it is, and its header says the new size.
    HEADER \at, \size
    mov x0, \at
    ret

    // Another class: nothing changes until both lists are known to do it. x15 is the old class and x16 the new one, x11 the new block.
2:  ROOM x8
    ldr x11, [x12, x16, lsl #3]
    cbz x11, Lslow
    tst x11, #15
    b.ne Lslow
    cmp x11, \at
    b.eq Lslow
    ldur x8, [x11, #-16]
    cmp x16, x8, lsr #56
    b.ne Lslow
    // The check: the cookie ^ the old block, without that, with the new one, and then with the word.
    eor x17, x17, \at
    eor x17, x17, x11
    eor x17, x17, x8
    ldur x8, [x11, #-8]
    eor x8, x8, x17
    cmn x8, #1
    b.ne Lslow

    // What both have, by whole 16 bytes, as every block has room for them.
    ldur x8, [\at, #-16]
    cmp x8, \size
    csel x8, x8, \size, lo
    add x8, x8, #15
    ands x8, x8, #~15
    b.eq 4f
3:  sub x8, x8, #16
    ldr q0, [\at, x8]
    str q0, [x11, x8]
    cbnz x8, 3b
4:  ldur x8, [\at, #-8]
    stur x8, [\at, #-8]
    ldur x8, [x11, #-8]
    stur x8, [x11, #-8]

    // From here on it is done, and all that a function may change is free. x4 the old block, x5 the new size, x7 the lengths.
    mov x9, #0
    mov x4, \at
    mov x5, \size
    ldur x8, [x11, #-16]
    eor x17, x17, x8
    TAKE_OFF x16, x7
    HEADER x11, x5
    eor x17, x17, x11
    eor x17, x17, x4
    PUT x4, x7
    mov x0, x11
    ret
.endm

// RtlAllocateHeap(heap, flags, size), with none but HEAP_NO_SERIALIZE, HEAP_GENERATE_EXCEPTIONS and HEAP_ZERO_MEMORY.
ECQ RtlAllocateHeap
    mov w8, #0xD
    bics wzr, w1, w8
    b.ne Lslow
    cmp x2, #MOST
    b.hi Lslow
    STOCK_OF x0
    CLASS x15, x2
    FIND
    tbz w1, #3, 7f
    mov x16, x2
    CLEAR
7:  TAKE x2
    mov x0, x11
    ret
// A branch with a condition can't leave the file.
Lslow:
    b _mast_ec_slow

// RtlFreeHeap(heap, flags, block).
ECQ RtlFreeHeap
    cbz x2, 1f
    tst x2, #15
    b.ne Lslow
    STOCK_OF x0
    GIVE x2
1:  mov w0, #1
    ret

// RtlReAllocateHeap(heap, flags, block, size), with no flags but HEAP_NO_SERIALIZE.
ECQ RtlReAllocateHeap
    tst w1, #0xFFFFFFFE
    b.ne Lslow
    cbz x2, Lslow
    tst x2, #15
    b.ne Lslow
    STOCK_OF x0
    RESIZE x2, x3

// RtlSizeHeap(heap, flags, block), of a heap that has a stock.
ECQ RtlSizeHeap
    tst x2, #15
    b.ne Lslow
    ldr x8, [x0, #STOCK]
    cbz x8, Lslow
    ldr x17, [x0, #COOKIE]
    IN_USE x2
    mov x0, x8
    ret

ECQ malloc
    cmp x0, #MOST
    b.hi Lslow
    PROCESS_HEAP
    STOCK_OF x16
    CLASS x15, x0
    FIND
    TAKE x0
    mov x0, x11
    ret

// x86-64 code has calloc from the runtime, whose `quick` does it if both numbers are of 32 bits.
ECQ calloc
    orr x8, x0, x1
    lsr x8, x8, #32
    cbnz x8, Lslow
    mul x15, x0, x1
    cmp x15, #MOST
    b.hi Lslow
    PROCESS_HEAP
    STOCK_OF x16
    CLASS x15, x15
    FIND
    mul x16, x0, x1
    CLEAR
    // x1 stays as it came: the slow way may still have to begin again.
    mul x2, x0, x1
    TAKE x2
    mov x0, x11
    ret

ECQ free
    cbz x0, 1f
    tst x0, #15
    b.ne Lslow
    PROCESS_HEAP
    STOCK_OF x16
    GIVE x0
1:  mov w0, #0
    ret

// realloc(block, size): the same as malloc for NULL, and as free for a size of 0.
ECQ realloc
    PROCESS_HEAP
    STOCK_OF x16
    cbz x0, 1f
    tst x0, #15
    b.ne Lslow
    cbz x1, 2f
    RESIZE x0, x1
1:  cmp x1, #MOST
    b.hi Lslow
    CLASS x15, x1
    FIND
    TAKE x1
    mov x0, x11
    ret
2:  GIVE x0
    mov x0, #0
    ret
