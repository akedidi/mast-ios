// SPDX-License-Identifier: AGPL-3.0-only
// A small real Windows document editor for local keyboard/pointer validation.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>

static HWND editor;
static void save(HWND window) {
    WCHAR text[8193];
    int count = GetWindowTextW(editor, text, 8193);
    char bytes[32772];
    int size = WideCharToMultiByte(CP_UTF8, 0, text, count, bytes, sizeof bytes, NULL, NULL);
    HANDLE file = CreateFileW(L"mast-desktop-validation.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written = 0;
    if (file != INVALID_HANDLE_VALUE && WriteFile(file, bytes, size, &written, NULL) && written == (DWORD)size) {
        SetWindowTextW(window, L"Notes Mast — document enregistré");
        printf("MAST_DESKTOP: saved %lu UTF-8 bytes\n", written); fflush(stdout);
    }
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
}
static LRESULT CALLBACK events(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_CREATE) {
        editor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"Sélectionnez ce texte, puis saisissez votre note.", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                                 12, 12, 600, 400, window, (HMENU)100, GetModuleHandleW(NULL), NULL);
        SetTimer(window, 1, 180000, NULL);
        return editor ? 0 : -1;
    }
    if (message == WM_SIZE) { MoveWindow(editor, 12, 12, LOWORD(l) - 24, HIWORD(l) - 24, TRUE); return 0; }
    if (message == WM_SETFOCUS) { SetFocus(editor); return 0; }
    if (message == WM_COMMAND && LOWORD(w) == 101) { save(window); return 0; }
    if (message == WM_COMMAND && LOWORD(w) == 102) { SendMessageW(editor, EM_SETSEL, 0, -1); return 0; }
    if (message == WM_TIMER) { DestroyWindow(window); return 0; }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, w, l);
}
int main(int argc, char **argv) {
    printf("MAST_DESKTOP: argc=%d\n", argc);
    for (int i = 1; i < argc; i++) printf("MAST_DESKTOP: arg%d=%s\n", i, argv[i]);
    fflush(stdout);
    WNDCLASSW kind = {0}; kind.lpfnWndProc = events; kind.hInstance = GetModuleHandleW(NULL); kind.lpszClassName = L"MastDesktopValidation";
    kind.hCursor = LoadCursorW(NULL, IDC_ARROW); kind.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&kind)) return 1;
    HMENU menu = CreateMenu(); AppendMenuW(menu, MF_STRING, 101, L"Enregistrer (Ctrl+S)");
    int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
    HWND window = CreateWindowW(kind.lpszClassName, L"Notes Mast — application Windows de validation", WS_OVERLAPPEDWINDOW,
                                 10, 10, width - 20, height - 20, NULL, menu, kind.hInstance, NULL);
    if (!window) return 2;
    ACCEL shortcuts[] = {{FCONTROL | FVIRTKEY, 'S', 101}, {FCONTROL | FVIRTKEY, 'A', 102}};
    HACCEL accelerator = CreateAcceleratorTableW(shortcuts, 2);
    ShowWindow(window, SW_SHOW); SetFocus(editor);
    MSG message;
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        if (!TranslateAcceleratorW(window, accelerator, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    }
    DestroyAcceleratorTable(accelerator);
    puts("MAST_DESKTOP: completed");
    return 0;
}
