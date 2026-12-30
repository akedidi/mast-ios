// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The mouse's capture is a thread's own. A game's thread for input calls ReleaseCapture while the windows' thread waits for it,
// and Path of Exile 2 stood still there: Microsoft's pages of SetCapture, GetCapture and ReleaseCapture speak of the current thread's windows.
#include <windows.h>
#include <stdio.h>

static HWND window;
static int lost, failed;
static DWORD main_thread;
#define CHECK(x) do { if (!(x)) { printf("wrong: line %d: %s\n", __LINE__, #x); failed++; } } while (0)

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CAPTURECHANGED && h == window) lost++;
    return DefWindowProcW(h, m, w, l);
}
static DWORD WINAPI other(void *joined) {
    if (joined) {
        CHECK(AttachThreadInput(GetCurrentThreadId(), main_thread, TRUE));
        CHECK(GetCapture() == window);
        CHECK(AttachThreadInput(GetCurrentThreadId(), main_thread, FALSE));
    }
    CHECK(GetCapture() == NULL);
    CHECK(ReleaseCapture());
    CHECK(SetCapture(window) == NULL);
    CHECK(GetCapture() == NULL);
    // Its own window can have it, and this thread waits for nobody for that either.
    HWND mine = CreateWindowExW(0, L"capture", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CHECK(mine != NULL);
    if (joined) { CHECK(SetCapture(mine) == NULL); CHECK(GetCapture() == mine); CHECK(ReleaseCapture()); CHECK(GetCapture() == NULL); }
    DestroyWindow(mine);
    return 0;
}
static void wait_for(void *joined) {
    HANDLE t = CreateThread(NULL, 0, other, joined, 0, NULL);
    // This thread takes no messages meanwhile.
    if (WaitForSingleObject(t, 10000)) { printf("wrong: the thread waits for this one\n"); fflush(stdout); ExitProcess(1); }
    CloseHandle(t);
}
int main(void) {
    WNDCLASSW c = { .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"capture" };
    MSG m;
    main_thread = GetCurrentThreadId();
    RegisterClassW(&c);
    window = CreateWindowExW(0, L"capture", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, c.hInstance, NULL);
    CHECK(window != NULL);
    CHECK(SetCapture(window) == NULL);
    CHECK(GetCapture() == window);
    wait_for(NULL);
    CHECK(GetCapture() == window && lost == 0);
    CHECK(ReleaseCapture() && GetCapture() == NULL && lost == 1);
    CHECK(ReleaseCapture() && lost == 1);
    CHECK(SetCapture(window) == NULL);
    wait_for(&m);
    // The other thread's window took it, and this one hears of it with its next message.
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    CHECK(lost == 2);
    DestroyWindow(window);
    printf("capture: %s\n", failed ? "FAILED" : "passed");
    return failed;
}
