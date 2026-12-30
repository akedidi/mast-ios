// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// A 32-bit program whose addresses are all taken asks for a decoder. It hears that there is no memory for it, never of a success without
// an object: libcef, the browser in Battle.net, looks into what it got without another question.
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

DEFINE_GUID(CLSID_Decoder, 0x62CE7E72, 0x4C71, 0x4D20, 0xB1, 0x5D, 0x45, 0x28, 0x31, 0xA8, 0x7D, 0x9D);
DEFINE_GUID(IID_Transform, 0xbf94c121, 0x5b05, 0x4e6f, 0x80, 0x00, 0xba, 0x59, 0x89, 0x61, 0x41, 0x4d);

int main(void) {
    HRESULT (WINAPI *get)(REFCLSID, REFIID, void **) = (void *)GetProcAddress(LoadLibraryA("msmpeg2vdec.dll"), "DllGetClassObject");
    if (!get) { printf("full: 1 failed, no decoder\n"); return 1; }
    static void *taken[70000]; int n = 0, bad = 0;
    for (SIZE_T size = 1u << 30; size >= 0x10000; size /= 2) while (n < 70000 && (taken[n] = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS))) n++;
    IClassFactory *f = (void *)1; HRESULT r = get(&CLSID_Decoder, &IID_IClassFactory, (void **)&f);
    if (r != E_OUTOFMEMORY || f) { printf("full: a class: %08lx %p\n", r, (void *)f); bad++; }
    // And with room again it has one.
    while (n) VirtualFree(taken[--n], 0, MEM_RELEASE);
    IUnknown *t = NULL; f = NULL; r = get(&CLSID_Decoder, &IID_IClassFactory, (void **)&f);
    if (r || !f || (r = IClassFactory_CreateInstance(f, NULL, &IID_Transform, (void **)&t)) || !t) { printf("full: with room: %08lx %p %p\n", r, (void *)f, (void *)t); bad++; }
    printf("full: done, %d failed\n", bad);
    return bad;
}
