// SPDX-License-Identifier: AGPL-3.0-only
// Launch repeatedly in the same iOS host. "abandon" leaves an object held;
// "present" exercises the lifetime of the exclusive-mode presentation worker.
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string.h>

static int clean_child(void) {
    char file[MAX_PATH], command[MAX_PATH + 3];
    DWORD length = GetModuleFileNameA(NULL, file, MAX_PATH);
    if (!length || length >= MAX_PATH) return 0;
    snprintf(command, sizeof(command), "\"%s\"", file);
    STARTUPINFOA startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION child;
    if (!CreateProcessA(file, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child)) return 0;
    DWORD status = 1;
    if (WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return status == 0;
}

static int present(IDirectDraw7 *draw) {
    HWND window = CreateWindowA("STATIC", "DirectDraw fixture", WS_POPUP | WS_VISIBLE,
                                0, 0, 320, 200, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window || IDirectDraw7_SetCooperativeLevel(draw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN) != DD_OK)
        return 8;
    DDSURFACEDESC2 desc = {.dwSize = sizeof(desc), .dwFlags = DDSD_CAPS,
                           .ddsCaps = {.dwCaps = DDSCAPS_PRIMARYSURFACE}};
    IDirectDrawSurface7 *surface;
    if (IDirectDraw7_CreateSurface(draw, &desc, &surface, NULL) != DD_OK)
        return 9;
    DDBLTFX fill = {.dwSize = sizeof(fill), .dwFillColor = 0x123456};
    if (IDirectDrawSurface7_Blt(surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fill) != DD_OK)
        return 10;
    IDirectDrawSurface7_Release(surface);
    IDirectDraw7_Release(draw);
    DestroyWindow(window);
    puts("DDRAW: primary surface filled and released");
    return 0;
}

int main(int argc, char **argv) {
    IDirectDraw7 *draw = NULL;
    if (DirectDrawCreateEx(NULL, (void **)&draw, &IID_IDirectDraw7, NULL) != DD_OK)
        return 1;
    if (argc == 2 && !strcmp(argv[1], "abandon")) {
        puts("DDRAW: guest exited with a live DirectDraw object");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "pair") && !clean_child())
        return 7;
    if (argc == 2 && !strcmp(argv[1], "present"))
        return present(draw);
    if (IDirectDraw7_SetCooperativeLevel(draw, NULL, DDSCL_NORMAL) != DD_OK)
        return 2;

    DDSURFACEDESC2 desc = {
        .dwSize = sizeof(desc),
        .dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT,
        .dwWidth = 16,
        .dwHeight = 16,
        .ddpfPixelFormat = {.dwSize = sizeof(DDPIXELFORMAT), .dwFlags = DDPF_RGB,
                            .dwRGBBitCount = 32, .dwRBitMask = 0xff0000,
                            .dwGBitMask = 0xff00, .dwBBitMask = 0xff},
        .ddsCaps = {.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY},
    };
    IDirectDrawSurface7 *surface = NULL;
    if (IDirectDraw7_CreateSurface(draw, &desc, &surface, NULL) != DD_OK)
        return 3;
    DDBLTFX fill = {.dwSize = sizeof(fill), .dwFillColor = 0x123456};
    if (IDirectDrawSurface7_Blt(surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fill) != DD_OK)
        return 4;
    DDSURFACEDESC2 mapped = {.dwSize = sizeof(mapped)};
    if (IDirectDrawSurface7_Lock(surface, NULL, &mapped, DDLOCK_WAIT | DDLOCK_READONLY, NULL) != DD_OK)
        return 5;
    DWORD pixel = *(const DWORD *)mapped.lpSurface;
    if (IDirectDrawSurface7_Unlock(surface, NULL) != DD_OK || (pixel & 0xffffff) != 0x123456)
        return 6;

    IDirectDrawSurface7_Release(surface);
    IDirectDraw7_Release(draw);
    puts("DDRAW: pixel verified and objects released");
    return 0;
}
