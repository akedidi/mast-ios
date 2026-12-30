// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// One of a game's programs, see folders.sh. It says where it is, which folder it
// started in and what it got, and does what its words ask for: `put NAME` and `get NAME` with the registry, `read FILE`, `write FILE`,
// and `start PROGRAM WORDS`.

#include <stdio.h>
#include <string.h>
#include <windows.h>

static const char KEY[] = "Software\\Mast Tests\\Folders";

int main(int argc, char **argv) {
    char text[1024];
    setvbuf(stdout, 0, _IONBF, 0);
    GetModuleFileNameA(0, text, sizeof text);
    printf("is %s\n", text);
    GetCurrentDirectoryA(sizeof text, text);
    printf("in %s\n", text);
    for (int i = 1; i < argc; i++) {
        const char *what = argv[i], *it = i + 1 < argc ? argv[i + 1] : "";
        DWORD n = 0, size = sizeof text;
        if (!strcmp(what, "put")) {
            HKEY k;
            RegCreateKeyExA(HKEY_CURRENT_USER, KEY, 0, 0, 0, KEY_ALL_ACCESS, 0, &k, 0);
            printf("put %s: %s\n", it, RegSetValueExA(k, it, 0, REG_SZ, (const BYTE *)"yes", 4) ? "no" : "yes");
            RegCloseKey(k);
        } else if (!strcmp(what, "get")) {
            printf("get %s: %s\n", it, RegGetValueA(HKEY_CURRENT_USER, KEY, it, RRF_RT_REG_SZ, 0, text, &size) ? "no" : text);
        } else if (!strcmp(what, "read") || !strcmp(what, "write")) {
            int writes = *what == 'w';
            HANDLE f = CreateFileA(it, writes ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ, 0, writes ? CREATE_ALWAYS : OPEN_EXISTING, 0, 0);
            BOOL did = f != INVALID_HANDLE_VALUE && (writes ? WriteFile(f, "x", 1, &n, 0) : ReadFile(f, text, 8, &n, 0));
            if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
            printf("%s %s: %s\n", what, it, did ? "yes" : "no");
        } else if (!strcmp(what, "start")) {
            STARTUPINFOA s = { .cb = sizeof s };
            PROCESS_INFORMATION p;
            sprintf(text, "\"%s\"", it);
            for (i += 2; i < argc; i++) { strcat(text, " "); strcat(text, argv[i]); }
            if (!CreateProcessA(it, text, 0, 0, 1, 0, 0, 0, &s, &p)) { printf("start: no %lu\n", GetLastError()); return 1; }
            WaitForSingleObject(p.hProcess, INFINITE);
            return 0;
        } else { printf("word %s\n", what); continue; }
        i++;
    }
    return 0;
}
