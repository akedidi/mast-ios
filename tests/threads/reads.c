// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// What programs read all the time and other threads change meanwhile: variables, fiber-local values, the time of day, text in other code
// pages. Mast's DLLs do the usual case by themselves, signatures/guest.s, and the runtime the rest: both have to say the same, also at the
// end of a page, and nobody may see half a value. Run as it is and, with MAST_TRACE set, by the runtime alone.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <synchapi.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("reads.c:%d: %s (last error %lu)\n", __LINE__, #x, GetLastError()); } } while (0)
#define THREADS 8
static volatile LONG stop, wrong;
static char *end_of_page; // behind it nothing can be read or written

static void together(const char *what, LPTHREAD_START_ROUTINE f, DWORD time) {
    HANDLE t[THREADS]; stop = wrong = 0;
    for (INT_PTR i = 0; i < THREADS; i++) t[i] = CreateThread(NULL, 0, f, (void *)i, 0, NULL);
    Sleep(time); stop = 1;
    CHECK(WaitForMultipleObjects(THREADS, t, TRUE, 60000) == WAIT_OBJECT_0);
    for (int i = 0; i < THREADS; i++) CloseHandle(t[i]);
    checks++; if (wrong) { failures++; printf("%s: %ld times wrong\n", what, wrong); }
}

// Where the program finds the block of its variables.
static WCHAR **block_place(void) {
#ifdef _WIN64
    char *peb = *(char **)((char *)NtCurrentTeb() + 0x60); return (WCHAR **)(*(char **)(peb + 0x20) + 0x80);
#else
    char *peb = *(char **)((char *)NtCurrentTeb() + 0x30); return (WCHAR **)(*(char **)(peb + 0x10) + 0x48);
#endif
}
static void variables(void) {
    char a[300]; WCHAR w[300];
    CHECK(SetEnvironmentVariableW(L"Reads_One", L"value") && SetEnvironmentVariableW(L"READS_EMPTY", L"") && SetEnvironmentVariableW(L"READS_ONE_MORE", L"other"));
    SetLastError(7); CHECK(GetEnvironmentVariableW(L"reads_ONE", w, 300) == 5 && !wcscmp(w, L"value") && GetLastError() == 0);
    SetLastError(7); CHECK(GetEnvironmentVariableA("READS_one", a, 300) == 5 && !strcmp(a, "value") && GetLastError() == 0);
    SetLastError(7); CHECK(!GetEnvironmentVariableW(L"READS_ON", w, 300) && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    SetLastError(7); CHECK(!GetEnvironmentVariableA("READS_ONE_", a, 300) && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    // An empty one is there, and says so by the last error alone.
    a[0] = 'x'; SetLastError(7); CHECK(!GetEnvironmentVariableA("READS_EMPTY", a, 300) && GetLastError() == 0 && !a[0]);
    w[0] = 'x'; SetLastError(7); CHECK(!GetEnvironmentVariableW(L"READS_EMPTY", w, 300) && GetLastError() == 0 && !w[0]);
    // How much room it needs, with its zero, and nothing written.
    memset(a, 'x', sizeof a); memset(w, 'x', sizeof w);
    CHECK(GetEnvironmentVariableA("READS_ONE", a, 5) == 6 && GetEnvironmentVariableA("READS_ONE", NULL, 0) == 6 && GetEnvironmentVariableA("READS_ONE", a, 0) == 6);
    CHECK(GetEnvironmentVariableW(L"READS_ONE", w, 5) == 6 && GetEnvironmentVariableW(L"READS_ONE", NULL, 0) == 6);
    CHECK(GetEnvironmentVariableA("READS_ONE", a, 6) == 5 && a[5] == 0 && a[6] == 'x' && GetEnvironmentVariableW(L"READS_ONE", w, 6) == 5 && w[5] == 0 && w[6] == 0x7878);
    // Every length, right up to the end of a page.
    char value[200]; WCHAR wide[200]; wrong = 0;
    for (int n = 0; n < 90; n++) {
        for (int i = 0; i < n; i++) wide[i] = value[i] = (char)('a' + (i + n) % 26);
        wide[n] = value[n] = 0;
        SetEnvironmentVariableA("READS_LONG", value);
        char *to = end_of_page - n - 1; WCHAR *wto = (WCHAR *)end_of_page - n - 1;
        to[-1] = '!'; if (GetEnvironmentVariableA("READS_LONG", to, n + 1) != (DWORD)n || strcmp(to, value) || to[-1] != '!') wrong++;
        wto[-1] = '!'; if (GetEnvironmentVariableW(L"READS_LONG", wto, n + 1) != (DWORD)n || wcscmp(wto, wide) || wto[-1] != '!') wrong++;
        if (GetEnvironmentVariableA("READS_LONG", NULL, 0) != (DWORD)n + 1) wrong++;
    }
    CHECK(!wrong);
    strcpy(end_of_page - 10, "READS_ONE"); CHECK(GetEnvironmentVariableA(end_of_page - 10, a, 300) == 5);
    wcscpy((WCHAR *)end_of_page - 10, L"READS_ONE"); CHECK(GetEnvironmentVariableW((WCHAR *)end_of_page - 10, w, 300) == 5);
    // Letters past ASCII, in the value and in the name, and what no name can have.
    CHECK(SetEnvironmentVariableW(L"READS_\xDC", L"\xFC" L"ber") && GetEnvironmentVariableW(L"reads_\xFC", w, 300) == 4 && w[0] == 0xFC);
    CHECK(GetEnvironmentVariableA("reads_\xFC", a, 300) == 4 && !strcmp(a, "\xFC" "ber") && GetEnvironmentVariableA("reads_\xDC", NULL, 0) == 5);
    CHECK(SetEnvironmentVariableW(L"READS_VALUE", L"0123456789\xFC\x3B1") && GetEnvironmentVariableA("READS_VALUE", a, 300) == 12 && !memcmp(a, "0123456789\xFC", 11));
    CHECK(!GetEnvironmentVariableW(L"READS_ONE=value", w, 300) && !GetEnvironmentVariableA("", a, 300) && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    CHECK(SetEnvironmentVariableW(L"READS_VALUE", NULL) && !GetEnvironmentVariableW(L"READS_VALUE", w, 300) && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    CHECK(SetEnvironmentVariableW(L"READS_\xDC", NULL));
    // A block of the program's own.
    static WCHAR mine[] = L"=C:=C:\\\0MINE=one\0second=2\0"; WCHAR **place = block_place(), *before = *place;
    *place = mine;
    CHECK(GetEnvironmentVariableW(L"MINE", w, 300) == 3 && !wcscmp(w, L"one") && GetEnvironmentVariableA("SECOND", a, 300) == 1 && !GetEnvironmentVariableA("READS_ONE", a, 300));
    CHECK(GetEnvironmentVariableW(L"=C:", w, 300) == 3 && !wcscmp(w, L"C:\\"));
    *place = before; CHECK(GetEnvironmentVariableA("READS_ONE", a, 300) == 5);
    // What changed is there for a program that looks for itself.
    CHECK(SetEnvironmentVariableW(L"READS_ONE", L"changed")); int found = 0;
    for (WCHAR *p = *place; *p; p += wcslen(p) + 1) if (!wcscmp(p, L"READS_ONE=changed") || !wcscmp(p, L"Reads_One=changed")) found++;
    CHECK(found == 1);
}
// Two threads change what the others read: the value is one or the other, or not there.
static const char *const first_value = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static char second_value[260];
static DWORD WINAPI changing(void *me) {
    char a[300]; WCHAR w[300]; unsigned n = 0;
    while (!stop) {
        n++;
        if ((INT_PTR)me < 2) {
            SetEnvironmentVariableA("READS_CHANGES", n % 3 == 0 ? NULL : n % 3 == 1 ? first_value : second_value);
            if (n % 5 == 0) SetEnvironmentVariableA("A_BEFORE", n & 1 ? "some text that moves what is behind it" : NULL);
            continue;
        }
        DWORD got = GetEnvironmentVariableA("READS_CHANGES", a, 300);
        if (got && (got != strlen(a) || (strcmp(a, first_value) && strcmp(a, second_value)))) InterlockedIncrement(&wrong);
        got = GetEnvironmentVariableW(L"READS_CHANGES", w, 300);
        if (got && (got != wcslen(w) || (got != 40 && got != 250) || w[0] != w[got - 1])) InterlockedIncrement(&wrong);
        if (!GetEnvironmentVariableW(L"PATH", w, 300) || GetEnvironmentVariableA("READS_NEVER", a, 300)) InterlockedIncrement(&wrong);
    }
    return 0;
}
// A program that writes into the block itself may read anything there, but no more than there is room for.
static WCHAR *in_place;
static DWORD WINAPI cutting(void *me) {
    unsigned n = 0;
    while (!stop) {
        n++;
        if (!me) { in_place[4 + n % 12] = 0; in_place[4 + n % 12] = 'v'; continue; }
        char a[17]; memset(a, '#', sizeof a); DWORD got = GetEnvironmentVariableA("CUT", a, 16);
        if (a[16] != '#' || (got < 16 && got && !memchr(a, 0, 16))) InterlockedIncrement(&wrong);
        WCHAR w[17]; w[16] = '#'; GetEnvironmentVariableW(L"CUT", w, 16); if (w[16] != '#') InterlockedIncrement(&wrong);
    }
    return 0;
}

static volatile LONG heard; static VOID WINAPI hears(void *v) { InterlockedExchangeAdd(&heard, (LONG)(INT_PTR)v); }
static DWORD local; static void *main_fiber;
static VOID WINAPI fiber(void *p) { *(int *)p = FlsGetValue(local) == NULL; FlsSetValue(local, (void *)100); FlsSetValue(local, (void *)200); *(int *)p += FlsGetValue(local) == (void *)200; SwitchToFiber(main_fiber); }
static DWORD WINAPI values(void *me) {
    if (FlsGetValue(local)) return 1;
    // As Windows' C runtime does it: -1 until it has the thread's block. The callback gets what is there at the end, and no bit of it.
    if (!FlsSetValue(local, (void *)-1) || FlsGetValue(local) != (void *)-1) InterlockedIncrement(&wrong);
    for (INT_PTR i = 1; i < 2000; i++) { if (!FlsSetValue(local, (void *)(i << 4 | (INT_PTR)me)) || FlsGetValue(local) != (void *)(i << 4 | (INT_PTR)me)) InterlockedIncrement(&wrong); }
    errno = 5 + (int)(INT_PTR)me; Sleep(1); if (errno != 5 + (int)(INT_PTR)me) InterlockedIncrement(&wrong);
    FlsSetValue(local, (void *)1); return 0;
}
static void fiber_local(void) {
    local = FlsAlloc(hears); CHECK(local != FLS_OUT_OF_INDEXES && local);
    SetLastError(5); CHECK(!FlsGetValue(local) && GetLastError() == 0);
    CHECK(FlsSetValue(local, (void *)7) && FlsSetValue(local, NULL) && !FlsGetValue(local) && FlsSetValue(local, (void *)9) && FlsGetValue(local) == (void *)9);
    SetLastError(0); CHECK(!FlsGetValue(0) && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0); CHECK(!FlsGetValue(100000) && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0); CHECK(!FlsSetValue(4000, (void *)1) && GetLastError() == ERROR_INVALID_PARAMETER);
    together("values", values, 1); CHECK(heard == THREADS);
    // Each fiber has its own.
    int seen = 0; heard = 0; main_fiber = ConvertThreadToFiber(NULL); void *other = CreateFiber(0, fiber, &seen);
    SwitchToFiber(other); CHECK(seen == 2 && FlsGetValue(local) == (void *)9);
    DeleteFiber(other); CHECK(heard == 200 && FlsGetValue(local) == (void *)9);
    ConvertFiberToThread(); heard = 0;
    CHECK(FlsFree(local) && heard == 9); SetLastError(0); CHECK(!FlsSetValue(local, (void *)3) && GetLastError() == ERROR_INVALID_PARAMETER);
}

static VOID (WINAPI *precise)(FILETIME *);
static volatile LONG64 newest;
static ULONGLONG number(FILETIME t) { return (ULONGLONG)t.dwHighDateTime << 32 | t.dwLowDateTime; }
static DWORD WINAPI times(void *me) {
    ULONGLONG last = 0; (void)me;
    while (!stop) for (int i = 0; i < 1000; i++) {
        LONG64 known = InterlockedCompareExchange64(&newest, 0, 0); FILETIME t; if (i & 1) precise(&t); else GetSystemTimeAsFileTime(&t);
        ULONGLONG n = number(t);
        if (n < last || (LONG64)n < known) InterlockedIncrement(&wrong);
        last = n; if (i % 50 == 0) while (known < (LONG64)n) { LONG64 was = InterlockedCompareExchange64(&newest, n, known); if (was == known) break; known = was; }
    }
    return 0;
}
static void clocks(void) {
    precise = (void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemTimePreciseAsFileTime");
    together("times", times, 300);
    // It is the same clock as the others', and goes on as the counter does.
    LONG64 far_off = 0; FILETIME a, b; SYSTEMTIME s; LARGE_INTEGER p, q;
    for (int i = 0; i < 200; i++) { GetSystemTime(&s); SystemTimeToFileTime(&s, &a); GetSystemTimeAsFileTime(&b); LONG64 d = number(b) - number(a); if (d < -100000 || d > 1000000) far_off++; if (i % 40 == 0) Sleep(3); }
    CHECK(far_off < 5);
    GetSystemTimeAsFileTime(&a); QueryPerformanceCounter(&p); Sleep(60); GetSystemTimeAsFileTime(&b); QueryPerformanceCounter(&q);
    LONG64 d = (LONG64)(number(b) - number(a)) - (q.QuadPart - p.QuadPart); CHECK(d > -50000 && d < 50000);
}

static void texts(void) {
    char a[200], from[200]; WCHAR w[200], wide[200]; wrong = 0;
    for (int n = 1; n < 70; n++) for (int page = 0; page < 3; page++) {
        UINT cp = page == 0 ? CP_ACP : page == 1 ? CP_UTF8 : 1252;
        char *s = end_of_page - n; WCHAR *ws = (WCHAR *)end_of_page - n;
        for (int i = 0; i < n - 1; i++) s[i] = (char)(1 + (i * 7 + n) % 127);
        s[n - 1] = 0; memcpy(from, s, n);
        memset(w, '#', sizeof w);
        if (MultiByteToWideChar(cp, 0, s, -1, w, n) != n || w[n] != 0x2323 || MultiByteToWideChar(cp, 0, s, -1, NULL, 0) != n || MultiByteToWideChar(cp, 0, s, n, NULL, 0) != n) wrong++;
        for (int i = 0; i < n; i++) if (w[i] != (WCHAR)from[i]) { wrong++; break; }
        SetLastError(0); if (n > 1 && (MultiByteToWideChar(cp, 0, s, -1, w, n - 1) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)) wrong++;
        for (int i = 0; i < n; i++) ws[i] = wide[i] = (WCHAR)from[i];
        memset(a, '#', sizeof a);
        if (WideCharToMultiByte(cp, 0, ws, -1, a, n, NULL, NULL) != n || a[n] != '#' || memcmp(a, from, n) || WideCharToMultiByte(cp, 0, ws, n, NULL, 0, NULL, NULL) != n) wrong++;
        if (WideCharToMultiByte(cp, 0, wide, -1, end_of_page - n, n, NULL, NULL) != n || memcmp(end_of_page - n, from, n)) wrong++;
        if (MultiByteToWideChar(cp, 0, from, n, (WCHAR *)end_of_page - n, n) != n || memcmp((WCHAR *)end_of_page - n, wide, 2 * n)) wrong++;
        // One letter that isn't ASCII, wherever it is.
        int at = n * 5 % n; wide[at] = 0xE4; int size = WideCharToMultiByte(cp, 0, wide, n, a, 200, NULL, NULL);
        if (size != n + (page == 1) || (page == 1 ? (unsigned char)a[at] != 0xC3 || (unsigned char)a[at + 1] != 0xA4 : (unsigned char)a[at] != 0xE4)) wrong++;
        memset(w, 0, sizeof w); if (MultiByteToWideChar(cp, 0, a, size, w, 200) != n || memcmp(w, wide, 2 * n) || MultiByteToWideChar(cp, 0, a, size, NULL, 0) != n) wrong++;
    }
    CHECK(!wrong);
    SetLastError(0); CHECK(!MultiByteToWideChar(CP_UTF8, 0, "a", 0, w, 9) && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0); CHECK(!MultiByteToWideChar(CP_UTF8, 0, (char *)w, 1, w, 9) && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0); CHECK(!MultiByteToWideChar(CP_UTF8, 1, "a", 1, w, 9) && GetLastError() == ERROR_INVALID_FLAGS);
    SetLastError(0); CHECK(!WideCharToMultiByte(CP_UTF8, 0, L"a", 1, a, 9, "?", NULL) && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0); CHECK(!MultiByteToWideChar(4711, 0, "a", 1, w, 9) && GetLastError() == ERROR_INVALID_PARAMETER);
    BOOL used = TRUE; CHECK(WideCharToMultiByte(CP_ACP, 0, L"abc", 3, a, 9, NULL, &used) == 3 && !used);
    // Into the text itself, a little before it.
    strcpy(a + 8, "0123456789"); CHECK(MultiByteToWideChar(CP_ACP, 0, a + 8, 11, (WCHAR *)a, 11) == 11 && !wcscmp((WCHAR *)a, L"0123456789"));
}

static void small_ones(void) {
    HMODULE k = GetModuleHandleW(L"kernel32.dll"), m = NULL;
    CHECK(GetModuleHandleW(NULL) == GetModuleHandleA(NULL) && *(WORD *)GetModuleHandleW(NULL) == IMAGE_DOS_SIGNATURE && GetModuleHandleExW(0, NULL, &m) && m == GetModuleHandleA(NULL));
    CHECK(k && GetModuleHandleA("KERNEL32") == k); SetLastError(0); CHECK(!GetModuleHandleA("not_there.dll") && GetLastError() == ERROR_MOD_NOT_FOUND);
    // Each name of a DLL leads to its function, and one between two of them to none.
    IMAGE_NT_HEADERS *nt = (void *)((char *)k + ((IMAGE_DOS_HEADER *)k)->e_lfanew); IMAGE_EXPORT_DIRECTORY *d = (void *)((char *)k + nt->OptionalHeader.DataDirectory[0].VirtualAddress);
    DWORD *names = (void *)((char *)k + d->AddressOfNames), *places = (void *)((char *)k + d->AddressOfFunctions), size = nt->OptionalHeader.DataDirectory[0].Size, start = nt->OptionalHeader.DataDirectory[0].VirtualAddress;
    WORD *numbers = (void *)((char *)k + d->AddressOfNameOrdinals); wrong = 0;
    for (DWORD i = 0; i < d->NumberOfNames; i++) {
        char *name = (char *)k + names[i], other[300]; DWORD place = places[numbers[i]]; FARPROC f = GetProcAddress(k, name);
        // In a 32-bit DLL a few names lead to another DLL that has them for 64-bit programs alone.
        BOOL there = f || (sizeof(void *) == 4 && place - start < size);
        if (!there || (place - start >= size && (char *)f != (char *)k + place) || f != GetProcAddress(k, (char *)(ULONG_PTR)(d->Base + numbers[i]))) wrong++;
        snprintf(other, sizeof other, "%s!", name); if (GetProcAddress(k, other)) wrong++;
    }
    CHECK(!wrong && d->NumberOfNames > 500);
    SetLastError(0); CHECK(!GetProcAddress(k, "zzz") && GetLastError() == ERROR_PROC_NOT_FOUND && !GetProcAddress(k, "A") && !GetProcAddress(k, ""));

    SYSTEM_INFO info; GetSystemInfo(&info); DWORD n = info.dwNumberOfProcessors;
    CHECK(n && GetActiveProcessorCount(0) == n && GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) == n); SetLastError(0); CHECK(!GetActiveProcessorCount(3) && GetLastError() == ERROR_INVALID_PARAMETER);
    wrong = 0; for (int i = 0; i < 2000; i++) { if (GetCurrentProcessorNumber() >= n) wrong++; if (i % 100 == 0) Sleep(0); }
    CHECK(!wrong);
    DWORD_PTR all = SetThreadAffinityMask(GetCurrentThread(), 1); CHECK(all && GetCurrentProcessorNumber() == 0);
    if (n > 1) { CHECK(SetThreadAffinityMask(GetCurrentThread(), 2) && GetCurrentProcessorNumber() == 1); }
    CHECK(SetThreadAffinityMask(GetCurrentThread(), all));
    CHECK(!IsDebuggerPresent() && GetACP() == 1252 && GetOEMCP() == 437);
    wrong = 0; for (DWORD i = 0; i < 64; i++) if (!IsProcessorFeaturePresent(i) != !*(volatile BYTE *)(ULONG_PTR)(0x7FFE0274 + i)) wrong++;
    CHECK(!wrong && !IsProcessorFeaturePresent(64) && !IsProcessorFeaturePresent(0xFFFFFFFF) && IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE));
    wrong = 0; for (int i = 0; i < 100; i++) { void *p = (char *)&info + i, *e = EncodePointer(p); if (DecodePointer(e) != p || e == p) wrong++; }
    CHECK(!wrong && DecodePointer(EncodePointer(NULL)) == NULL);
    // The value is another: at once, whatever the time. The same: not before the time.
    BYTE x[16] __attribute__((aligned(8))), y[16] __attribute__((aligned(8))); memset(x, 1, 16); memset(y, 1, 16);
    for (int size = 1; size <= 8; size *= 2) {
        y[size - 1] = 2; CHECK(WaitOnAddress(x, y, size, INFINITE)); y[size - 1] = 1; y[size] = 2;
        SetLastError(0); CHECK(!WaitOnAddress(x, y, size, 0) && GetLastError() == ERROR_TIMEOUT); y[size] = 1;
    }
    SetLastError(0); CHECK(!WaitOnAddress(x, y, 3, 0) && GetLastError() == ERROR_INVALID_PARAMETER);
}

int main(int argc, char **argv) {
    SYSTEM_INFO i; GetSystemInfo(&i); DWORD old, time = argc > 1 ? atoi(argv[1]) : 400;
    char *pages = VirtualAlloc(NULL, 2 * i.dwPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    end_of_page = pages + i.dwPageSize; CHECK(VirtualProtect(end_of_page, i.dwPageSize, PAGE_NOACCESS, &old));
    small_ones(); variables();
    memset(second_value, 'b', 250); together("changing", changing, time);
    in_place = calloc(64, 2); wcscpy(in_place, L"CUT=vvvvvvvvvvvvvvvvvvvvvvvv"); WCHAR **place = block_place(), *before = *place;
    *place = in_place; together("cutting", cutting, time / 4); *place = before;
    fiber_local(); clocks(); texts();
    CHECK(HeapValidate(GetProcessHeap(), 0, NULL));
    printf("reads: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
