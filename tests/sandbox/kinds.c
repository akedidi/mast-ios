// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/sandbox/kinds.c: starts each program that it is given, and by itself is one that says it ran. files.sh builds it as a program, as
// one that is taken for a game, and both as ARM64 programs: each has a mast-host of its own.

#include <windows.h>
#include <stdio.h>

int main(int count, char **words) {
    int failed = 0;
    if (count == 1) return 7;
    for (int i = 0; i < count; i++) {
        char path[MAX_PATH], line[MAX_PATH + 3];
        STARTUPINFOA si = { sizeof si };
        PROCESS_INFORMATION pi;
        DWORD code = 99;
        // Itself too, as a plain one.
        if (i) snprintf(path, sizeof path, "%s", words[i]); else GetModuleFileNameA(NULL, path, sizeof path);
        snprintf(line, sizeof line, "\"%s\"", path);
        if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("FAIL: %s, error %lu\n", path, GetLastError()); failed++; continue; }
        WaitForSingleObject(pi.hProcess, 60000);
        GetExitCodeProcess(pi.hProcess, &code);
        if (code != 7) { printf("FAIL: %s ended with %lu\n", path, code); failed++; }
    }
    printf("kinds: %d programs started, %d failed\n", count, failed);
    return failed;
}
