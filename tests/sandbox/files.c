// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tests/sandbox/files.c: a program under `mast run --sandbox`, with a folder that the user granted as F:. See files.sh, which looks
// at what the Mac refuses.

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(x, ...) do { checks++; if (!(x)) { failed++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf(", error %lu\n", GetLastError()); } } while (0)
static int reads(const char *path) {
    char text[16] = "";
    DWORD n = 0;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ReadFile(f, text, 15, &n, NULL);
    CloseHandle(f);
    return n > 0;
}
static int writes(const char *path) {
    DWORD n = 0;
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    WriteFile(f, "text", 4, &n, NULL);
    CloseHandle(f);
    return n == 4 && DeleteFileA(path);
}
#define NATIVE(name, type) __declspec(dllimport) int WINAPI name(type);
NATIVE(NativeRead, const char *) NATIVE(NativeWrite, const char *) NATIVE(NativeList, const char *) NATIVE(NativeStart, const char *) NATIVE(NativeSignal, int)
__declspec(dllimport) int WINAPI NativeMove(const char *, const char *);
__declspec(dllimport) int WINAPI NativeChange(const char *, const char *);
__declspec(dllimport) int WINAPI NativeApp(char *, int);
__declspec(dllimport) int WINAPI NativeLooks(void);
__declspec(dllimport) int WINAPI NativeAnswer(void);
// What macOS says to code that asks it past Mast; the paths come from files.sh. Without the sandbox it says yes to all of these.
static void natively(int boxed) {
    char secret[1024] = "", beside[1024], granted[1024] = "", home[1024] = "", number[32] = "";
    GetEnvironmentVariableA("SECRET", secret, sizeof secret);
    GetEnvironmentVariableA("GRANTED", granted, sizeof granted);
    GetEnvironmentVariableA("USERS_HOME", home, sizeof home);
    GetEnvironmentVariableA("OTHER_PROCESS", number, sizeof number);
    sprintf(beside, "%s.new", secret);
    int no = boxed ? 1 : 0; // EPERM
    CHECK(*secret && NativeRead(secret) == no, "a file of the user's: %d", NativeRead(secret));
    CHECK(NativeWrite(beside) == no, "a new one beside it: %d", NativeWrite(beside));
    CHECK(NativeList(home) == no, "the home folder: %d", NativeList(home));
    CHECK(NativeStart("/usr/bin/true") == no, "a program of the Mac's: %d", NativeStart("/usr/bin/true"));
    CHECK(NativeSignal(atoi(number)) == no, "a signal to another process: %d", NativeSignal(atoi(number)));
    CHECK(NativeRead(granted) == 0, "what the user granted: %d", NativeRead(granted));
    CHECK(NativeRead("/System/Library/CoreServices/SystemVersion.plist") == 0, "macOS itself");
}
// The app of the Mac's that this process runs from, which AppKit looks into for all it shows, and those beside it, which its children run
// from. APART says that they are copies of the framework's, see host/home.c: 1 where the program may do nothing else, 2 in a folder that
// the user granted it. files.sh put files of its own beside them, and a program.
static void own_app(int boxed, int apart) {
    char app[1024] = "", path[1200], to[1200], granted[1024] = "";
    GetEnvironmentVariableA("GRANTED", granted, sizeof granted);
    CHECK(NativeApp(app, sizeof app), "the app's bundle");
    sprintf(path, "%s/Contents/Info.plist", app);
    CHECK(NativeRead(path) == 0, "%s: %d", path, NativeRead(path));
    CHECK(!apart == !strstr(app, "/apart/"), "where it is: %s", app);
    if (!boxed) return;
    sprintf(path, "%s/Contents/new", app);
    CHECK(NativeWrite(path) == 1, "a new file in it: %d", NativeWrite(path));
    sprintf(path, "%s/Contents/MacOS/mast-host", app);
    sprintf(to, "%s.second", granted);
    CHECK(NativeChange(path, to) == 1, "its program changed: %d", NativeChange(path, to));
    if (!apart) return;
    sprintf(path, "%s/../mast-host-game.app/Contents/Info.plist", app);
    CHECK(NativeRead(path) == 0, "the app beside it: %d", NativeRead(path));
    static const char *const places[] = { "../mast-host-game.app/Contents/new", "../new", "../../new" };
    for (int i = 0; i < 3; i++) {
        sprintf(path, "%s/%s", app, places[i]);
        CHECK(NativeWrite(path) == 1, "%s, a new file: %d", places[i], NativeWrite(path));
    }
    // From the app itself to the folder that all copies are in.
    for (int i = 0; i < 4; i++) {
        strcpy(path, app);
        for (int k = 0; k < i; k++) *strrchr(path, '/') = 0;
        sprintf(to, "%s.moved", granted);
        CHECK(NativeMove(path, to) == 1, "%s, another name: %d", path, NativeMove(path, to));
    }
    sprintf(path, "%s/../other", app);
    CHECK(NativeStart(path) == 1, "a program that isn't Mast's beside it: %d", NativeStart(path));
    static const char *const others[] = { "../other", "../../other", "../../../other/other" };
    for (int i = 0; i < 3 && apart == 1; i++) {
        sprintf(path, "%s/%s", app, others[i]);
        CHECK(NativeRead(path) == 1, "%s, a file: %d", others[i], NativeRead(path));
    }
}
int main(int count, char **words) {
    if (count == 2 && !strcmp(words[1], "box")) {
        NativeAnswer();
        CHECK(MessageBoxW(NULL, L"It goes away by itself.", L"In the sandbox", MB_OKCANCEL | MB_ICONWARNING) == IDOK, "a message box");
        CHOOSECOLORW c = { sizeof c };
        COLORREF own[16] = {0};
        c.lpCustColors = own;
        c.rgbResult = RGB(10, 200, 30);
        c.Flags = CC_RGBINIT;
        NativeAnswer();
        CHECK(ChooseColorW(&c) && c.rgbResult == RGB(10, 200, 30), "a choice of colours: %lx", c.rgbResult);
        printf("sandbox, %d bits, boxes: %d checks, %d failed\n", (int)sizeof(void *) * 8, checks, failed);
        return failed;
    }
    int child = count == 2 && !strcmp(words[1], "child");
    char how[8] = "", apart[8] = "";
    GetEnvironmentVariableA("BOXED", how, sizeof how);
    GetEnvironmentVariableA("APART", apart, sizeof apart);
    natively(*how == '1');
    own_app(*how == '1', atoi(apart));
    CHECK(writes("C:\\in the container.txt"), "the container");
    CHECK(writes("D:\\beside the program.txt"), "the program's own folder");
    CHECK(reads("F:\\granted.txt") && writes("F:\\new.txt"), "a folder that the user granted");
    char temp[MAX_PATH], name[MAX_PATH];
    CHECK(GetTempPathA(sizeof temp, temp) && GetTempFileNameA(temp, "a", 0, name) && writes(name), "temporary files");
    HWND h = CreateWindowA("STATIC", "in the sandbox", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 200, 100, NULL, NULL, NULL, NULL);
    CHECK(h != NULL, "a window");
    HDC dc = GetDC(h);
    HFONT font = CreateFontA(-20, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
    SelectObject(dc, font);
    SIZE size = {0};
    CHECK(GetTextExtentPoint32A(dc, "text", 4, &size) && size.cx > 10, "a font");
    ReleaseDC(h, dc);
    CHECK(NativeLooks() == 0, "what AppKit shows: %d", NativeLooks());
    DestroyWindow(h);
    if (!child) {
        char path[MAX_PATH], line[MAX_PATH + 16];
        STARTUPINFOA si = { sizeof si };
        PROCESS_INFORMATION pi;
        DWORD code = 99;
        GetModuleFileNameA(NULL, path, sizeof path);
        sprintf(line, "\"%s\" child", path);
        CHECK(CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), "a child");
        WaitForSingleObject(pi.hProcess, 60000);
        GetExitCodeProcess(pi.hProcess, &code);
        CHECK(code == 0, "the child's own checks, %lu", code);
    }
    printf("sandbox, %d bits%s: %d checks, %d failed\n", (int)sizeof(void *) * 8, child ? ", a child" : "", checks, failed);
    return failed;
}
