// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    char work[MAX_PATH];
    DWORD size = GetCurrentDirectoryA(sizeof work, work);
    if (!size || size >= sizeof work) return 1;
    if (argc == 2 && !strcmp(argv[1], "--explicit")) {
        if (_stricmp(work, "D:\\bin")) return 2;
        puts("FOLDER explicit root and arguments");
        return 0;
    }
    if (argc != 4 || strcmp(argv[1], "-first") || strcmp(argv[2], "two words ") || strcmp(argv[3], "--caller")) return 3;
    if (_stricmp(work, "D:\\tools")) return 4;
    if (GetFileAttributesA("D:\\marker.txt") == INVALID_FILE_ATTRIBUTES) return 5;
    puts("FOLDER catalog root, working directory and arguments");
    return 0;
}
