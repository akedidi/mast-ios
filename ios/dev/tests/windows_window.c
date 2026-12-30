// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include <stdio.h>

static int clicked;
static LRESULT CALLBACK events(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        RECT area;
        BeginPaint(window, &paint);
        GetClientRect(window, &area);
        HBRUSH brush = CreateSolidBrush(clicked ? RGB(20, 150, 80) : RGB(25, 70, 150));
        FillRect(paint.hdc, &area, brush);
        DeleteObject(brush);
        SetBkMode(paint.hdc, TRANSPARENT);
        SetTextColor(paint.hdc, RGB(255, 255, 255));
        static const char title[] = "Mast iOS - Windows x86-64 on iPhone Duo";
        static const char prompt[] = "Tap to verify Windows input";
        TextOutA(paint.hdc, 30, 30, title, sizeof title - 1);
        TextOutA(paint.hdc, 30, 80, prompt, sizeof prompt - 1);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_LBUTTONUP) {
        clicked = 1;
        puts("MAST_IOS_WINDOW: touch received");
        fflush(stdout);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    }
    if (message == WM_TIMER) { DestroyWindow(window); return 0; }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcA(window, message, w, l);
}

int main(void) {
    WNDCLASSA kind = {0};
    kind.lpfnWndProc = events;
    kind.hInstance = GetModuleHandleA(NULL);
    kind.lpszClassName = "MastIOSValidation";
    if (!RegisterClassA(&kind)) return 1;
    HWND window = CreateWindowA(kind.lpszClassName, "Mast iOS validation", WS_OVERLAPPEDWINDOW, 10, 10, 800, 460, NULL, NULL, kind.hInstance, NULL);
    if (!window) return 2;
    printf("MAST_IOS_WINDOW: screen=%dx%d; window=created\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    fflush(stdout);
    ShowWindow(window, SW_SHOW);
    SetTimer(window, 1, 20000, NULL);
    MSG message;
    while (GetMessageA(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
    puts("MAST_IOS_WINDOW: passed");
    return 0;
}
