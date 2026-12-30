// SPDX-License-Identifier: AGPL-3.0-only
// A real Windows x86-64 program; verifies execution, files, threads and cleanup.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static DWORD WINAPI worker(void *arg) { return (DWORD)(ULONG_PTR)arg + 1; }

int main(void) {
    puts("MAST_IOS_SMOKE: start");
    HANDLE thread = CreateThread(NULL, 0, worker, (void *)41, 0, NULL);
    DWORD result = 0;
    if (!thread || WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0 ||
        !GetExitCodeThread(thread, &result) || result != 42) return 1;
    CloseHandle(thread);
    char path[MAX_PATH], root[MAX_PATH], got[16] = {0};
    if (!GetTempPathA(sizeof root, root)) return 2;
    snprintf(path, sizeof path, "%smast-smoke.txt", root);
    FILE *f = fopen(path, "wb");
    if (!f) return 3;
    if (fwrite("Mast iOS", 1, 8, f) != 8 || fclose(f)) return 4;
    f = fopen(path, "rb");
    if (!f || fread(got, 1, 8, f) != 8 || fclose(f) || memcmp(got, "Mast iOS", 8)) return 5;
    DeleteFileA(path);
    printf("MAST_IOS_SMOKE: passed; thread=%lu; file=ok; pointer=%u-bit\n", result, (unsigned)(8 * sizeof(void *)));
    return 0;
}
