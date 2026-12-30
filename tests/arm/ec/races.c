// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// x86-64 code writes to pages that other threads make read-only all the time, in a program with ARM64EC code, as collectors of garbage and
// emulators do to hear what is written. Each write is made, or the program's handler hears of it, and no other end is right.
#include <windows.h>
#include <stdio.h>
#include <string.h>

// A program that draws has a bridge, whose handler sees the faults first. It runs with one and without.
enum { PAGES = 16, ALL = PAGES * 4096, PART = 2048, WRITERS = 6 };
static char *to, *from;
static volatile LONG stop, wrong, grain = 4096;
static volatile LONG64 heard, rounds[WRITERS];

static LONG CALLBACK handle(EXCEPTION_POINTERS *e) {
    const EXCEPTION_RECORD *r = e->ExceptionRecord;
    DWORD old;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->ExceptionInformation[1] - (ULONG_PTR)to >= ALL) return EXCEPTION_CONTINUE_SEARCH;
    VirtualProtect((void *)(r->ExceptionInformation[1] & ~(ULONG_PTR)(grain - 1)), grain, PAGE_READWRITE, &old);
    InterlockedIncrement64(&heard);
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Each has the target in rcx, the source or a value in rdx, and how many bytes in r8. The x64 convention keeps rdi and rsi.
static const BYTE copies[] = { 0x57, 0x56, 0x48, 0x89, 0xCF, 0x48, 0x89, 0xD6, 0x4C, 0x89, 0xC1, 0xF3, 0xA4, 0x5E, 0x5F, 0xC3 };          // rep movsb
static const BYTE bytes[] = { 0x88, 0x11, 0x48, 0xFF, 0xC1, 0x49, 0xFF, 0xC8, 0x75, 0xF6, 0xC3 };                                         // mov [rcx], dl; inc rcx; dec r8
static const BYTE adds[] = { 0xF0, 0x48, 0x01, 0x11, 0x48, 0x83, 0xC1, 0x08, 0x49, 0x83, 0xE8, 0x08, 0x75, 0xF2, 0xC3 };                   // lock add [rcx], rdx; 8 on
static const BYTE wides[] = { 0x66, 0x48, 0x0F, 0x6E, 0xC2, 0x0F, 0x11, 0x01, 0x0F, 0x11, 0x41, 0x10, 0x48, 0x83, 0xC1, 0x20, 0x49, 0x83, 0xE8, 0x20, 0x75, 0xEF, 0xC3 }; // movups, two in a row
static const BYTE fields[] = { 0x89, 0x11, 0x66, 0x89, 0x51, 0x04, 0x88, 0x51, 0x06, 0x48, 0x89, 0x51, 0x08, 0x48, 0x83, 0xC1, 0x10, 0x49, 0x83, 0xE8, 0x10, 0x75, 0xE9, 0xC3 }; // 4, 2, 1 and 8 bytes
static const BYTE swaps[] = { 0x49, 0x89, 0xD1, 0x4C, 0x87, 0x09, 0x48, 0x83, 0xC1, 0x08, 0x49, 0x83, 0xE8, 0x08, 0x75, 0xF0, 0xC3 };       // xchg [rcx], r9
static const struct { const BYTE *code; int size; const char *name; } codes[WRITERS] = {
    { copies, sizeof copies, "rep movsb" }, { bytes, sizeof bytes, "bytes" }, { adds, sizeof adds, "lock add" }, { wides, sizeof wides, "movups" },
    { fields, sizeof fields, "fields" }, { swaps, sizeof swaps, "xchg" } };

static DWORD WINAPI writes(void *which) {
    int id = (int)(INT_PTR)which;
    char *code = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), *mine = to + id * 8192 + 3072;
    memcpy(code, codes[id].code, codes[id].size);
    memcpy(code + 2048, copies, sizeof copies);
    FlushInstructionCache(GetCurrentProcess(), code, 4096);
    void (*run)(void *, UINT64, UINT64) = (void (*)(void *, UINT64, UINT64))code;
    // Such code reads it again too, 16 bytes and more at a time.
    void (*back)(void *, UINT64, UINT64) = (void (*)(void *, UINT64, UINT64))(code + 2048);
    char *seen = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ULONG64 sum = 0;
    while (!stop) {
        UINT64 value = 0x0101010101010101 * (UINT64)(1 + rounds[id] % 100);
        if (id == 0) memset(from, (int)(value & 0xFF), PART);
        run(mine, id == 0 ? (UINT64)from : value, PART);
        sum += value;
        back(seen, (UINT64)mine, PART);
        if (memcmp(seen, mine, PART) && InterlockedIncrement(&wrong) < 5) printf("wrong: %s, round %lld is read otherwise\n", codes[id].name, (long long)rounds[id]);
        // Nobody else writes here, so all of it has to be there now: a write that was lost or made twice shows.
        for (int i = 0; i < PART; i += id == 4 ? 16 : 8) {
            UINT64 is = *(volatile UINT64 *)(mine + i), wants = id == 2 ? sum : value;
            if (id == 3 && i & 8) wants = 0;
            if (id == 4) { is = *(volatile UINT64 *)(mine + i + 8); if (*(volatile UINT32 *)(mine + i) != (UINT32)value || *(volatile UINT16 *)(mine + i + 4) != (UINT16)value || mine[i + 6] != (char)value) is = ~value; }
            if (is != wants && InterlockedIncrement(&wrong) < 5) printf("wrong: %s, byte %d of round %lld has %llx and not %llx\n", codes[id].name, i, (long long)rounds[id], is, wants);
        }
        rounds[id]++;
    }
    return 0;
}
static DWORD WINAPI shuts(void *first) {
    DWORD old;
    for (UINT i = (UINT)(INT_PTR)first; !stop; i++) VirtualProtect(to + i * (ULONG64)grain % ALL, grain, grain > 4096 && i % 3 == 0 ? PAGE_NOACCESS : PAGE_READONLY, &old);
    return 0;
}

int main(int count, char **given) {
    HANDLE threads[WRITERS + 2];
    if (count > 1) printf("with a bridge: %s\n", LoadLibraryA(given[1]) ? "yes" : "no");
    to = VirtualAlloc(NULL, ALL, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    from = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    AddVectoredExceptionHandler(1, handle);
    for (int turn = 0; turn < 2; turn++) {
        stop = 0;
        grain = turn ? 16384 : 4096;
        memset(to, 0, ALL);
        memset((void *)rounds, 0, sizeof rounds);
        heard = 0;
        for (INT_PTR i = 0; i < WRITERS; i++) threads[i] = CreateThread(NULL, 0, writes, (void *)i, 0, NULL);
        for (INT_PTR i = 0; i < 2; i++) threads[WRITERS + i] = CreateThread(NULL, 0, shuts, (void *)i, 0, NULL);
        Sleep(3000);
        stop = 1;
        if (WaitForMultipleObjects(WRITERS + 2, threads, TRUE, 20000) == WAIT_TIMEOUT) { puts("wrong: a thread doesn't end"); wrong++; break; }
        for (int i = 0; i < WRITERS; i++) if (!rounds[i]) { printf("wrong: %s never ran\n", codes[i].name); wrong++; }
        printf("%ld bytes at a time: %s, %ld wrong\n", (long)grain, heard ? "the handler heard of writes" : "the handler never ran", wrong);
        if (!heard) wrong++;
    }
    return wrong != 0;
}
