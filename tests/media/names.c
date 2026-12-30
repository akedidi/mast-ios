// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The system's folder has more than one name, above all for 32-bit programs, whose System32 is SysWOW64. A DLL is the same one by each, and
// its functions do what they do: libcef, the browser in Battle.net, takes the decoder from SysWOW64.
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

DEFINE_GUID(CLSID_Decoder, 0x62CE7E72, 0x4C71, 0x4D20, 0xB1, 0x5D, 0x45, 0x28, 0x31, 0xA8, 0x7D, 0x9D);

int main(void) {
    static const char *const folders[] = { "C:\\Windows\\System32\\", "c:/windows/system32/", "C:\\Windows\\\\System32\\", "\\\\?\\C:\\Windows\\System32\\", "C:\\Windows\\SysWOW64\\", "C:\\WINDOWS\\Fonts\\..\\syswow64\\", "\\\\?\\C:\\Windows\\SysWOW64\\" };
    static const char *const names[] = { "msmpeg2vdec.dll", "mfreadwrite.dll", "version.dll" };
    int bad = 0, count = sizeof(void *) == 4 ? 7 : 4;
    char path[MAX_PATH];
    // Each spelling as the first that loads the decoder.
    for (int i = 0; i < count; i++) {
        snprintf(path, sizeof path, "%s%s", folders[i], names[0]);
        HMODULE m = LoadLibraryA(path);
        HRESULT (WINAPI *get)(REFCLSID, REFIID, void **) = m ? (void *)GetProcAddress(m, "DllGetClassObject") : NULL;
        IClassFactory *f = NULL;
        HRESULT r = get ? get(&CLSID_Decoder, &IID_IClassFactory, (void **)&f) : E_FAIL;
        if (r || !f) { printf("names: %s: %p %08lx %p\n", path, (void *)m, r, (void *)f); bad++; } else IClassFactory_Release(f);
        for (int k = 0; m && k < 9 && GetModuleHandleA(names[0]); k++) FreeLibrary(m);
    }
    for (int k = 0; k < 3; k++) {
        HMODULE m = LoadLibraryA(names[k]);
        if (!m) { printf("names: no %s\n", names[k]); bad++; }
        for (int i = 0; i < count; i++) {
            snprintf(path, sizeof path, "%s%s", folders[i], names[k]);
            if (GetModuleHandleA(path) != m || LoadLibraryA(path) != m) { printf("names: %s is another\n", path); bad++; }
        }
    }
    printf("names: done, %d failed\n", bad);
    return bad;
}
