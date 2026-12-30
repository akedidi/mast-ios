// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// What GetWindowLongPtr(GWLP_HWNDPARENT) says: the parent of a child window, also while it is made, and the owner of one that has none.
// Delphi's controls turn their place on the screen into one in that window, so the pages of an Inno Setup wizard lie wrong without it.
#include <windows.h>
#include <stdio.h>

static int bad, asked;
static HWND parent;

static void is(const char *what, HWND a, HWND b) { if (a != b) { bad++; printf("%s: %p, not %p\n", what, (void *)a, (void *)b); } }
static HWND above(HWND h) { return (HWND)GetWindowLongPtrW(h, GWLP_HWNDPARENT); }

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (GetWindowLongW(h, GWL_STYLE) & WS_CHILD && parent && (m == WM_CREATE || m == WM_SIZE || m == WM_MOVE || m == WM_WINDOWPOSCHANGED)) {
        asked++;
        is("a child as it is made or moved", above(h), GetParent(h));
        // As Delphi does it.
        RECT r; POINT p, wanted = { 0, 0 };
        GetWindowRect(h, &r); p.x = r.left; p.y = r.top;
        ScreenToClient(above(h), &p); MapWindowPoints(h, GetParent(h), &wanted, 1);
        if (p.x != wanted.x || p.y != wanted.y) { bad++; printf("message %x: at %ld, %ld, not %ld, %ld\n", m, p.x, p.y, wanted.x, wanted.y); }
    }
    return DefWindowProcW(h, m, w, l);
}

int main(void) {
    WNDCLASSW c = { .lpfnWndProc = proc, .hInstance = GetModuleHandleW(0), .lpszClassName = L"parents" };
    RegisterClassW(&c);
    // None is shown.
    parent = CreateWindowW(L"parents", L"", WS_OVERLAPPEDWINDOW, 60, 93, 400, 300, 0, 0, 0, 0);
    HWND other = CreateWindowW(L"parents", L"", WS_OVERLAPPEDWINDOW, 200, 150, 400, 300, 0, 0, 0, 0);
    HWND owned = CreateWindowW(L"parents", L"", WS_POPUP, 10, 10, 50, 50, parent, 0, 0, 0);
    HWND child = CreateWindowW(L"parents", L"", WS_CHILD, 0, 0, 200, 100, parent, 0, 0, 0);
    HWND inner = CreateWindowW(L"parents", L"", WS_CHILD, 5, 6, 20, 10, child, 0, 0, 0);
    HWND button = CreateWindowW(L"BUTTON", L"", WS_CHILD, 5, 6, 20, 10, child, (HMENU)7, 0, 0);
    HWND message = CreateWindowW(L"parents", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, 0, 0, 0);
    is("a window with no owner", above(parent), 0);
    is("a window with an owner", above(owned), parent);
    is("a child", above(child), parent);
    is("a child's child", above(inner), child);
    is("a button", above(button), child);
    is("the ANSI function", (HWND)GetWindowLongPtrA(child, GWLP_HWNDPARENT), parent);
    if (GetWindowLongW(child, GWLP_HWNDPARENT) != (LONG)(LONG_PTR)parent) { bad++; puts("GetWindowLong says another one"); }
    MoveWindow(child, 30, 40, 200, 100, FALSE);
    SetParent(child, other);
    is("a child that moved to another window", above(child), other);
    is("its child", above(inner), child);
    SetWindowLongPtrW(owned, GWLP_HWNDPARENT, (LONG_PTR)other);
    is("a window with a new owner", above(owned), other);
    if (GetWindow(child, GW_OWNER)) { bad++; puts("a child has an owner"); }
    if (!message) { bad++; puts("no window for messages alone"); }
    if (asked < 6) { bad++; printf("asked %d times\n", asked); }
    printf("parents: %d wrong\n", bad);
    return bad;
}
