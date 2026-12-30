// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int reads(const char *path, char value) {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    char byte = 0;
    DWORD count;
    int good = ReadFile(file, &byte, 1, &count, NULL) && count == 1 && byte == value;
    CloseHandle(file);
    return good;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--isolated")) {
        if (reads("D:\\shared.txt", 'D')) return 40;
        puts("FOLDER isolated");
        return 0;
    }
    if (!reads("D:\\shared.txt", 'D')) return 41;
    if (argc > 1 && !strcmp(argv[1], "--child")) {
        if (!reads("C:\\Temp\\mast-shared-folder.txt", 'C')) return 42;
        return 0;
    }

    CreateDirectoryA("C:\\Temp", NULL);
    HANDLE file = CreateFileA("C:\\Temp\\mast-shared-folder.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 43;
    DWORD count;
    int written = WriteFile(file, "C", 1, &count, NULL) && count == 1;
    CloseHandle(file);
    if (!written) return 44;

    STARTUPINFOA start = {.cb = sizeof start};
    PROCESS_INFORMATION child = {0};
    char command[] = "D:\\Tools\\Nested\\folder-child.exe --child";
    if (!CreateProcessA("D:\\Tools\\Nested\\folder-child.exe", command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &child)) {
        fprintf(stderr, "FOLDER CreateProcess error %lu\n", GetLastError());
        return 45;
    }
    DWORD status = 46;
    if (WaitForSingleObject(child.hProcess, 15000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    DeleteFileA("C:\\Temp\\mast-shared-folder.txt");
    if (status) { fprintf(stderr, "FOLDER child exit %lu\n", status); return status; }
    puts("FOLDER shared parent and child");
    return 0;
}
