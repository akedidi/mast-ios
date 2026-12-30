// SPDX-License-Identifier: AGPL-3.0-only
// Exercise the packaged providers using the Windows loader on the simulator.
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string.h>

static BOOL WINAPI adapter(GUID *guid, LPSTR description, LPSTR driver, LPVOID context) {
    int *seen = context;
    ++*seen;
    return TRUE;
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    if (!strcmp(argv[1], "child")) {
        if (LoadLibraryA("vulkan-1.dll")) return 2;
        puts("LEGACY: Vulkan correctly reserved by the other process");
        return 0;
    }

    int seen = 0;
    if (DirectDrawEnumerateA(adapter, &seen) != DD_OK || seen != 1) return 3;
    IDirectDraw7 *draw = NULL;
    HRESULT hr = DirectDrawCreateEx(NULL, (void **)&draw, &IID_IDirectDraw7, NULL);
    if (!strcmp(argv[1], "default")) {
        if (hr != DD_OK || !draw) return 4;
        IDirectDraw7_Release(draw);
        puts("LEGACY: regular DirectDraw remains available");
        return 0;
    }
    if (hr != DDERR_GENERIC || draw) return 5;

    HMODULE d3d8 = LoadLibraryA("d3d8.dll");
    void *(WINAPI *create8)(UINT) = NULL;
    FARPROC entry = d3d8 ? GetProcAddress(d3d8, "Direct3DCreate8") : NULL;
    if (!entry) return 6;
    memcpy(&create8, &entry, sizeof create8);
    if (create8(220)) return 7;
    printf("LEGACY: DirectDraw proxy enumerated %d adapter, Direct3D 8 reported an unsupported GPU\n", seen);

    char file[MAX_PATH], command[MAX_PATH + 16];
    DWORD length = GetModuleFileNameA(NULL, file, MAX_PATH);
    if (!length || length >= MAX_PATH) return 8;
    snprintf(command, sizeof command, "\"%s\" child", file);
    STARTUPINFOA start = {.cb = sizeof start};
    PROCESS_INFORMATION child;
    if (!CreateProcessA(file, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &child)) return 9;
    DWORD status = 10;
    if (WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return status;
}
