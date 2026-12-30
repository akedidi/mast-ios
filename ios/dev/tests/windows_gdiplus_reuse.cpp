// SPDX-License-Identifier: AGPL-3.0-only
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstring>

using namespace Gdiplus;

static bool child_run() {
    char file[MAX_PATH], command[MAX_PATH + 3];
    DWORD length = GetModuleFileNameA(nullptr, file, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    std::snprintf(command, sizeof command, "\"%s\"", file);
    STARTUPINFOA startup {};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION child {};
    if (!CreateProcessA(file, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) return false;
    DWORD status = 1;
    if (WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return status == 0;
}

static bool exercise_stream() {
    using Open = Status (WINAPI *)(const WCHAR *, UINT, IStream **);
    FARPROC address = GetProcAddress(GetModuleHandleW(L"gdiplus.dll"), "GdipCreateStreamOnFile");
    if (!address) return false;
    Open open = nullptr;
    static_assert(sizeof open == sizeof address);
    std::memcpy(&open, &address, sizeof open);
    const WCHAR path[] = L"C:\\mast-gdiplus-reuse.bin";
    IStream *stream = nullptr;
    if (open(path, GENERIC_READ | GENERIC_WRITE, &stream) != Ok || !stream) return false;
    ULONG count = 0;
    char value = 0;
    LARGE_INTEGER zero {};
    bool passed = stream->Write("M", 1, &count) == S_OK && count == 1 &&
        stream->Seek(zero, STREAM_SEEK_SET, nullptr) == S_OK &&
        stream->Read(&value, 1, &count) == S_OK && count == 1 && value == 'M';
    stream->Release();
    return DeleteFileW(path) && passed;
}

static bool exercise() {
    InstalledFontCollection fonts;
    if (!fonts.GetFamilyCount()) return false;
    GpStringFormat *format = nullptr;
    StringAlignment alignment {};
    if (DllExports::GdipStringFormatGetGenericDefault(&format) != Ok ||
        DllExports::GdipGetStringFormatAlign(format, &alignment) != Ok || alignment != StringAlignmentNear ||
        DllExports::GdipSetStringFormatAlign(format, StringAlignmentFar) != Ok) return false;

    Bitmap bitmap(64, 32, PixelFormat32bppARGB);
    Graphics graphics(&bitmap);
    if (graphics.Clear(Color(255, 18, 52, 86)) != Ok) return false;
    Color pixel;
    if (bitmap.GetPixel(63, 31, &pixel) != Ok || pixel.GetValue() != 0xff123456) return false;

    Font font(L"Arial", 12, FontStyleRegular, UnitPixel);
    SolidBrush white(Color(255, 255, 255, 255));
    if (graphics.DrawString(L"Mast", 4, &font, PointF(2, 2), &white) != Ok) return false;
    bool painted = false;
    for (INT y = 0; y < 24; ++y) for (INT x = 0; x < 40; ++x) {
        if (bitmap.GetPixel(x, y, &pixel) != Ok) return false;
        painted |= pixel.GetValue() != 0xff123456;
    }
    if (!painted) return false;

    HBITMAP gdi = nullptr;
    if (bitmap.GetHBITMAP(Color(255, 0, 0, 0), &gdi) != Ok || !gdi || !DeleteObject(gdi)) return false;
    Bitmap converted(16, 16, PixelFormat32bppARGB);
    BitmapData data {};
    Rect full(0, 0, 16, 16);
    if (converted.LockBits(&full, ImageLockModeRead, PixelFormat24bppRGB, &data) != Ok || !data.Scan0) return false;
    // Disposal returns the conversion buffer even if the caller omits UnlockBits.
    if (!exercise_stream()) return false;
    std::puts("GDIPLUS: pixels, text, fonts, string format and stream checked");
    return true;
}

int main(int argc, char **argv) {
    ULONG_PTR token = 0;
    GdiplusStartupInput startup;
    if (GdiplusStartup(&token, &startup, nullptr) != Ok) return 1;
    if (argc == 2 && !std::strcmp(argv[1], "abandon")) {
        // Use the flat API so this leaves one native bitmap, without a C++ wrapper.
        GpBitmap *bitmap = nullptr;
        if (DllExports::GdipCreateBitmapFromScan0(16, 16, 0, PixelFormat32bppARGB, nullptr, &bitmap) != Ok) return 2;
        GdiplusShutdown(token);
        std::puts("GDIPLUS: guest exited with a native bitmap held");
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "pair") && !child_run()) return 4;
    bool passed = exercise();
    GdiplusShutdown(token);
    return passed ? 0 : 3;
}
