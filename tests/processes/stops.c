// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// How calls that wait for a pipe end early: CancelIoEx, CancelSynchronousIo, DisconnectNamedPipe, the close of the last handle and
// TerminateThread, for a read, a write to a full pipe and ConnectNamedPipe. Pipes that don't wait, through WriteFile and through C's
// functions. The order of writes. And wait completion packets. stops.exe [ROUNDS]
#include <windows.h>
#include <winternl.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int wrong, rounds = 40;
#define CHECK(x) do { if (!(x)) { wrong++; printf("  failed: %s, line %d, error %lu\n", #x, __LINE__, GetLastError()); } } while (0)
#define SURELY(x) do { if (!(x)) { printf("  failed: %s, line %d, error %lu: it stands still\n", #x, __LINE__, GetLastError()); exit(1); } } while (0)
static char big[1 << 20];

enum { READS, WRITES, CONNECTS, KINDS };
enum { BY_OVERLAPPED, BY_FILE, BY_THREAD, BY_DISCONNECT, BY_CLOSE, BY_TERMINATE, WAYS };
static const char *const kinds[] = { "read", "write", "connect" }, *const ways[] = { "CancelIoEx", "CancelIoEx for all", "CancelSynchronousIo", "DisconnectNamedPipe", "CloseHandle", "TerminateThread" };
struct call { HANDLE pipe; int kind; volatile LONG begun; OVERLAPPED o; BOOL done; DWORD n, error; };
static DWORD WINAPI calls(void *p) {
    struct call *c = p;
    char b[16];
    // A file that wasn't opened for overlapped requests waits also with an OVERLAPPED, and can be asked for by it.
    c->begun = 1;
    c->done = c->kind == READS ? ReadFile(c->pipe, b, sizeof b, &c->n, &c->o) : c->kind == WRITES ? WriteFile(c->pipe, big, sizeof big, &c->n, &c->o) : ConnectNamedPipe(c->pipe, &c->o);
    c->error = GetLastError();
    return 1;
}
static void ends(int kind, int way, int named, int round) {
    static int number;
    HANDLE one = NULL, other = NULL;
    if (named) {
        char name[64];
        sprintf(name, "\\\\.\\pipe\\stops-%lu-%d", GetCurrentProcessId(), number++);
        one = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, named == 2 ? PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE : 0, 1, 0, 0, 0, NULL);
        if (kind != CONNECTS) other = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    } else if (kind == READS) CreatePipe(&one, &other, NULL, 0); else CreatePipe(&other, &one, NULL, 0);
    struct call *c = calloc(1, sizeof *c);
    c->pipe = one;
    c->kind = kind;
    HANDLE t = CreateThread(NULL, 0, calls, c, 0, NULL);
    // Mostly as soon as it may wait, and some once it surely does.
    while (!c->begun) SwitchToThread();
    if (round % 4 == 0 || way < BY_DISCONNECT) Sleep(round % 4 ? 2 : 20); else for (volatile int i = 0; i < round * 500; i++) { }
    DWORD was = GetTickCount(), code = 0;
    BOOL ok = FALSE;
    // A call that hasn't begun to wait can't be cancelled yet.
    for (int k = 0; k < 2000 && !ok; k++) {
        ok = way == BY_OVERLAPPED ? CancelIoEx(one, &c->o) : way == BY_FILE ? CancelIoEx(one, NULL) : way == BY_THREAD ? CancelSynchronousIo(t) :
            way == BY_DISCONNECT ? DisconnectNamedPipe(one) : way == BY_CLOSE ? CloseHandle(one) : TerminateThread(t, 77);
        if (!ok) Sleep(1);
    }
    if (!ok || WaitForSingleObject(t, 8000) != WAIT_OBJECT_0) { printf("  failed: %s of a %s, pipe %d, round %d: %s, it stands still\n", ways[way], kinds[kind], named, round, ok ? "done" : "refused"); exit(1); }
    was = GetTickCount() - was;
    GetExitCodeThread(t, &code);
    if (way == BY_TERMINATE) { if (code != 77 && round % 4 == 0) { wrong++; printf("  failed: TerminateThread of a %s, code %lu\n", kinds[kind], code); } }
    else {
        int right = !c->done && (way < BY_DISCONNECT ? c->error == ERROR_OPERATION_ABORTED : 1);
        if (!right || code != 1) { wrong++; printf("  failed: %s of a %s, pipe %d, round %d: done %d, error %lu\n", ways[way], kinds[kind], named, round, c->done, c->error); }
    }
    if (was > 700) { wrong++; printf("  failed: %s of a %s, pipe %d, took %lu ms\n", ways[way], kinds[kind], named, was); }
    // What was cancelled leaves the pipe usable.
    if (way < BY_DISCONNECT && kind == READS) {
        char b[8]; DWORD n = 0, m = 0;
        CHECK(WriteFile(other, "on", 2, &n, NULL) && n == 2 && ReadFile(one, b, sizeof b, &m, NULL) && m == 2 && !memcmp(b, "on", 2));
    }
    if (way != BY_CLOSE) CloseHandle(one);
    if (other) CloseHandle(other);
    CloseHandle(t);
    free(c);
}

static void without_wait(void) {
    HANDLE r, w;
    DWORD mode = PIPE_NOWAIT, n = 0, all = 0, got, sum = 0;
    static char back[1 << 20];
    for (unsigned i = 0; i < sizeof big; i++) big[i] = (char)(i * 7 + (i >> 9));
    CHECK(CreatePipe(&r, &w, NULL, 0) && SetNamedPipeHandleState(w, &mode, NULL, NULL));
    CHECK(WriteFile(w, big, sizeof big, &n, NULL) && n && n < sizeof big);
    all = n;
    CHECK(WriteFile(w, big + all, sizeof big - all, &n, NULL) && n < sizeof big - all);
    all += n;
    while (sum < all && ReadFile(r, back + sum, 4096, &got, NULL)) sum += got;
    CHECK(sum == all && !memcmp(back, big, all));
    CHECK(WriteFile(w, "again", 5, &n, NULL) && n == 5 && ReadFile(r, back, 5, &n, NULL) && n == 5);
    // C's functions: what they say went is what comes, once, whatever had no room at first.
    int fd = _open_osfhandle((intptr_t)w, _O_BINARY);
    FILE *f = _fdopen(fd, "wb");
    size_t went = 0;
    int refused = 0;
    sum = 0;
    while (went < sizeof big) {
        size_t some = sizeof big - went < 5000 ? sizeof big - went : 5000, m = fwrite(big + went, 1, some, f);
        went += m;
        if (m < some) {
            refused++;
            CHECK(ferror(f));
            clearerr(f);
            CHECK(ReadFile(r, back + sum, 30000, &got, NULL));
            sum += got;
        }
    }
    for (int k = 0; k < 1000 && fflush(f); k++) { clearerr(f); CHECK(ReadFile(r, back + sum, 30000, &got, NULL)); sum += got; }
    fclose(f);
    while (ReadFile(r, back + sum, sizeof back - sum, &got, NULL) && got) sum += got;
    CHECK(refused && sum == sizeof big && !memcmp(back, big, sizeof big));
    CloseHandle(r);
    // Text: a line feed counts once it went itself.
    CHECK(CreatePipe(&r, &w, NULL, 0) && SetNamedPipeHandleState(w, &mode, NULL, NULL));
    fd = _open_osfhandle((intptr_t)w, _O_TEXT);
    static char lines[60001], room[1 << 18];
    for (int i = 0; i < 60001; i++) lines[i] = i % 3 ? 'a' + i % 26 : '\n';
    sum = 0;
    for (int at = 0; at < 60001;) {
        int m = _write(fd, lines + at, 60001 - at);
        if (m > 0) at += m;
        if (at < 60001) { CHECK(ReadFile(r, room + sum, 777, &got, NULL)); sum += got; }
    }
    _close(fd);
    while (ReadFile(r, room + sum, sizeof room - sum, &got, NULL) && got) sum += got;
    unsigned k = 0, bad = 0;
    for (int i = 0; i < 60001; i++) { if (lines[i] == '\n' && room[k++] != '\r') bad++; if (room[k++] != lines[i]) bad++; }
    CHECK(k == sum && !bad);
    CloseHandle(r);
}

// Writers of one pipe: each block comes whole, and those of one thread in their order. A reader takes them in odd pieces.
enum { THREADS = 4, BLOCKS = 300, BLOCK = 3000 };
static HANDLE full;
static DWORD WINAPI writes(void *p) {
    char b[BLOCK];
    DWORD n;
    for (int i = 0; i < BLOCKS; i++) { memset(b, i, BLOCK); b[0] = 'A' + (char)(INT_PTR)p; if (!WriteFile(full, b, BLOCK, &n, NULL) || n != BLOCK) return 1; }
    return 0;
}
static void in_order(void) {
    HANDLE r, t[THREADS];
    int next[THREADS] = {0}, bad = 0;
    DWORD got, sum = 0, whole = THREADS * BLOCKS * BLOCK, code;
    char *all = malloc(whole + 2000);
    CHECK(CreatePipe(&r, &full, NULL, 0));
    for (int i = 0; i < THREADS; i++) t[i] = CreateThread(NULL, 0, writes, (void *)(INT_PTR)i, 0, NULL);
    while (sum < whole && ReadFile(r, all + sum, 1777, &got, NULL)) sum += got;
    CHECK(sum == whole && WaitForMultipleObjects(THREADS, t, TRUE, 5000) == 0);
    for (DWORD at = 0; at + BLOCK <= sum; at += BLOCK) {
        int who = all[at] - 'A';
        if (who < 0 || who >= THREADS) { bad++; continue; }
        char want = (char)next[who]++;
        for (int i = 1; i < BLOCK; i++) if (all[at + i] != want) { bad++; break; }
    }
    CHECK(!bad);
    for (int i = 0; i < THREADS; i++) { CHECK(GetExitCodeThread(t[i], &code) && !code); CloseHandle(t[i]); }
    CloseHandle(full);
    CloseHandle(r);
    free(all);
}

// Overlapped writes to a full pipe end in the order in which they were called, and those that are cancelled or closed say so.
static void later(void) {
    char name[64];
    sprintf(name, "\\\\.\\pipe\\stops-later-%lu", GetCurrentProcessId());
    HANDLE one = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, 0, 1, 0, 0, 0, NULL), other = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    HANDLE port = CreateIoCompletionPort(one, NULL, 5, 0);
    static OVERLAPPED o[4];
    static char b[4][100000], back[100000];
    DWORD n, sum;
    ULONG_PTR key;
    OVERLAPPED *which;
    for (int i = 0; i < 4; i++) { memset(b[i], 'a' + i, sizeof b[i]); BOOL r = WriteFile(one, b[i], sizeof b[i], NULL, &o[i]); CHECK(!r && GetLastError() == ERROR_IO_PENDING); }
    CHECK(CancelIoEx(one, &o[2]));
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &which, 3000) && which == &o[2] && key == 5 && GetLastError() == ERROR_OPERATION_ABORTED && n == 0);
    for (int i = 0; i < 4; i++) {
        if (i == 2) continue;
        for (sum = 0; sum < sizeof back && ReadFile(other, back + sum, sizeof back - sum, &n, NULL); sum += n) { }
        CHECK(sum == sizeof back && !memcmp(back, b[i], sizeof back));
        CHECK(GetQueuedCompletionStatus(port, &n, &key, &which, 3000) && which == &o[i] && n == sizeof b[i]);
    }
    char c;
    CHECK(!ReadFile(one, &c, 1, NULL, &o[0]) && GetLastError() == ERROR_IO_PENDING);
    CHECK(!CancelIoEx(one, &o[1]) && GetLastError() == ERROR_NOT_FOUND);
    CloseHandle(one);
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &which, 3000) && which == &o[0]);
    CHECK(!ReadFile(other, &c, 1, &n, NULL) && GetLastError() == ERROR_BROKEN_PIPE);
    CloseHandle(other);
    CloseHandle(port);
}

// Wait completion packets: NtCreateWaitCompletionPacket and its two, as Microsoft's pages have them.
static NTSTATUS(NTAPI *create)(HANDLE *, ULONG, void *);
static NTSTATUS(NTAPI *associate)(HANDLE, HANDLE, HANDLE, void *, void *, NTSTATUS, ULONG_PTR, BOOLEAN *);
static NTSTATUS(NTAPI *cancel)(HANDLE, BOOLEAN);
static DWORD WINAPI sets(void *e) { Sleep(50); SetEvent(e); return 0; }
static void packets(void) {
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    create = (void *)GetProcAddress(nt, "NtCreateWaitCompletionPacket");
    associate = (void *)GetProcAddress(nt, "NtAssociateWaitCompletionPacket");
    cancel = (void *)GetProcAddress(nt, "NtCancelWaitCompletionPacket");
    CHECK(create && associate && cancel);
    if (!create || !associate || !cancel) return;
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1), p = NULL, e = CreateEventA(NULL, FALSE, FALSE, NULL), t;
    DWORD n = 0, was;
    ULONG_PTR key = 0;
    OVERLAPPED *o = NULL;
    BOOLEAN already = 7;
    CHECK(create(&p, 1, NULL) == 0 && p);
    CHECK(associate(p, port, e, (void *)11, (void *)22, 0, 33, &already) == 0 && already == 0);
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &o, 0) && !o && GetLastError() == WAIT_TIMEOUT);
    // One that waits already can't wait for another.
    CHECK(associate(p, port, e, (void *)11, (void *)22, 0, 33, NULL) < 0);
    t = CreateThread(NULL, 0, sets, e, 0, NULL);
    CHECK(GetQueuedCompletionStatus(port, &n, &key, &o, 5000) && key == 11 && o == (void *)22 && n == 33);
    // The packet took the signal of an event that resets itself, and serves again.
    CHECK(WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
    WaitForSingleObject(t, 5000);
    CloseHandle(t);
    SetEvent(e);
    CHECK(associate(p, port, e, (void *)1, (void *)2, 0, 3, &already) == 0 && already == 1);
    CHECK((ULONG)cancel(p, FALSE) == 0x103 && cancel(p, TRUE) == 0 && (ULONG)cancel(p, TRUE) == 0xC0000120);
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &o, 0) && !o);
    CHECK(associate(p, port, e, (void *)1, (void *)2, 0, 3, NULL) == 0 && cancel(p, FALSE) == 0);
    SetEvent(e);
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &o, 20) && !o && WaitForSingleObject(e, 0) == WAIT_OBJECT_0);
    // A timer, with a thread that sleeps in the port already, which has to wake for it.
    HANDLE timer = CreateWaitableTimerA(NULL, FALSE, NULL);
    LARGE_INTEGER due = { .QuadPart = -500000 };
    for (int i = 0; i < 5; i++) {
        SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
        CHECK(associate(p, port, timer, (void *)4, (void *)5, 0, 6, NULL) == 0);
        was = GetTickCount();
        CHECK(GetQueuedCompletionStatus(port, &n, &key, &o, 5000) && key == 4 && GetTickCount() - was < 1000);
    }
    // The timer's and the event's handles may go while it waits. A handle to the packet that closes ends its wait.
    CHECK(associate(p, port, timer, (void *)4, (void *)5, 0, 6, NULL) == 0);
    CloseHandle(timer);
    CHECK(cancel(p, TRUE) == 0);
    CHECK(associate(p, port, e, (void *)4, (void *)5, 0, 6, NULL) == 0);
    CloseHandle(p);
    SetEvent(e);
    CHECK(!GetQueuedCompletionStatus(port, &n, &key, &o, 20) && !o && WaitForSingleObject(e, 0) == WAIT_OBJECT_0);
    // Port and packet closed in either order, with a wait and with a packet in the port.
    for (int i = 0; i < 4; i++) {
        HANDLE q = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
        CHECK(create(&p, 1, NULL) == 0);
        if (i & 1) SetEvent(e);
        CHECK(associate(p, q, e, NULL, NULL, 0, 0, NULL) == 0);
        CloseHandle(i & 2 ? p : q);
        SetEvent(e);
        CloseHandle(i & 2 ? q : p);
        ResetEvent(e);
    }
    CloseHandle(e);
    CloseHandle(port);
}

// A thread that is ended just as it begins to wait, or while it has what others wait for.
static HANDLE never;
static CRITICAL_SECTION section;
static CONDITION_VARIABLE condition;
static DWORD WINAPI waits(void *p) {
    INT_PTR how = (INT_PTR)p;
    for (;;) {
        if (how == 0) WaitForSingleObject(never, 1);
        if (how == 1) Sleep(1);
        if (how == 2) WaitForSingleObject(never, INFINITE);
        if (how == 3) Sleep(INFINITE);
        if (how == 4) { EnterCriticalSection(&section); SleepConditionVariableCS(&condition, &section, INFINITE); LeaveCriticalSection(&section); }
    }
    return 0;
}
static void ended(void) {
    never = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < 15 * rounds; i++) {
        if (i % 5 == 4) InitializeCriticalSection(&section);
        HANDLE t = CreateThread(NULL, 0, waits, (void *)(INT_PTR)(i % 5), 0, NULL);
        if (i % 3 == 0) Sleep(1); else for (volatile int k = 0; k < i * 137 % 60000; k++) { }
        CHECK(TerminateThread(t, 5));
        if (WaitForSingleObject(t, 5000) != WAIT_OBJECT_0) { printf("  failed: a thread goes on that was ended, way %d, round %d\n", i % 5, i); exit(1); }
        CloseHandle(t);
    }
    CloseHandle(never);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1) rounds = atoi(argv[1]);
    for (int kind = 0; kind < KINDS; kind++) for (int way = 0; way < WAYS; way++) for (int named = kind == CONNECTS; named < 3; named++) {
        if (way == BY_DISCONNECT && (!named || kind == CONNECTS)) continue;
        // A message that went in part goes on to its end, or the reader would take what follows for the rest of it.
        if (kind == WRITES && named == 2 && way != BY_DISCONNECT && way != BY_CLOSE) continue;
        for (int i = 0; i < rounds; i++) ends(kind, way, named, i);
    }
    printf("waits that end: %d wrong\n", wrong);
    without_wait();
    printf("without a wait: %d wrong\n", wrong);
    in_order();
    later();
    printf("in order: %d wrong\n", wrong);
    packets();
    printf("packets: %d wrong\n", wrong);
    ended();
    printf("stops: %d wrong\n", wrong);
    return wrong != 0;
}
