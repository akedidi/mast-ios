// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The priorities of a game's threads, while twice as many threads as the Mac has processors are busy at the usual one: the one that is
// THREAD_PRIORITY_TIME_CRITICAL has more of the processors' time than those, and the ones below the usual still get on. The time
// that each thread had says so, on any number of processors of any kind.
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>

// What draws is a game to Mast, see `game` in host/priority.c.
void *volatile a_game = (void *)D3D11CreateDevice;
static volatile LONG stop, ready;
static HANDLE go;

// Works for some milliseconds and rests for a moment, as a thread that makes a frame does.
static DWORD WINAPI work(void *unused) {
    (void)unused;
    volatile unsigned x = 1;
    InterlockedIncrement(&ready);
    WaitForSingleObject(go, INFINITE);
    while (!stop) {
        for (int i = 0; i < 2000000; i++) x = x * 3 + 1;
        Sleep(1);
    }
    return 0;
}
static double had(HANDLE t) {
    FILETIME made, ended, kernel, user;
    if (!GetThreadTimes(t, &made, &ended, &kernel, &user)) return -1;
    return (((ULONGLONG)user.dwHighDateTime << 32 | user.dwLowDateTime) + ((ULONGLONG)kernel.dwHighDateTime << 32 | kernel.dwLowDateTime)) / 1e7;
}

int main(void) {
    static const int levels[] = { THREAD_PRIORITY_LOWEST, THREAD_PRIORITY_BELOW_NORMAL, THREAD_PRIORITY_ABOVE_NORMAL, THREAD_PRIORITY_HIGHEST, THREAD_PRIORITY_TIME_CRITICAL };
    enum { LEVELS = sizeof levels / sizeof *levels, MOST = 256 };
    HANDLE raised[LEVELS], usual[MOST];
    double part[LEVELS], middle = 0, least = 1;
    SYSTEM_INFO s;
    GetSystemInfo(&s);
    int count = s.dwNumberOfProcessors * 2, failed = 0;
    if (count > MOST) count = MOST;
    go = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < count; i++) usual[i] = CreateThread(NULL, 0, work, NULL, 0, NULL);
    for (int i = 0; i < LEVELS; i++) {
        raised[i] = CreateThread(NULL, 0, work, NULL, CREATE_SUSPENDED, NULL);
        SetThreadPriority(raised[i], levels[i]);
        ResumeThread(raised[i]);
    }
    while (ready < count + LEVELS) Sleep(1);
    ULONGLONG from = GetTickCount64();
    SetEvent(go);
    Sleep(4000);
    double took = (GetTickCount64() - from) / 1e3;
    for (int i = 0; i < LEVELS; i++) part[i] = had(raised[i]) / took;
    for (int i = 0; i < count; i++) { double p = had(usual[i]) / took; middle += p / count; if (p < least) least = p; }
    stop = 1;
    printf("  of a processor's time: lowest %.2f, below %.2f, usual %.2f (least %.2f), above %.2f, highest %.2f, time critical %.2f\n",
        part[0], part[1], middle, least, part[2], part[3], part[4]);
    if (part[4] < middle * 1.2) { printf("  FAILED: the time critical thread had no more than the usual ones\n"); failed++; }
    if (part[0] < middle * 0.2 || part[1] < middle * 0.2 || least < middle * 0.2) { printf("  FAILED: a thread hardly ran\n"); failed++; }
    for (int i = 0; i < LEVELS; i++) WaitForSingleObject(raised[i], 5000);
    for (int i = 0; i < count; i++) WaitForSingleObject(usual[i], 5000);
    printf("levels: %s\n", failed ? "FAILED" : "passed");
    return failed;
}
