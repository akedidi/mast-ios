// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// mferror.dll, whose messages FormatMessage gives, and the DLLs whose functions are elsewhere: sfc_os, softpub, mssip32.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("  %d: %s\n", __LINE__, #x); } } while (0)
static int checks, failed;

int main(void) {
    HMODULE m = LoadLibraryA("mferror.dll"); WCHAR w[300]; char a[300], *made = 0;
    CHECK(m);
    CHECK(FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE, m, 0xC00D36B2, 0, w, 300, 0) == 48 && !lstrcmpW(w, L"The request is not valid in the current state.\r\n"));
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_ALLOCATE_BUFFER, m, 0xC00D3E84, 0x409, (char *)&made, 0, 0) && made && !strcmp(made, "The end of the stream was reached.\r\n")); LocalFree(made);
    // The first, the last and a success, and what is in none of the blocks; with the system's as the second choice.
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE, m, 0x000D36D8, 0, a, 300, 0) && FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE, m, 0x80041000, 0, a, 300, 0) && FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE, m, 0xC00D6D72, 0, a, 300, 0));
    SetLastError(0); CHECK(!FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE, m, 5, 0, a, 300, 0) && GetLastError() == ERROR_MR_MID_NOT_FOUND);
    CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM, m, 5, 0, a, 300, 0));
    // Both resources are found, by their types, and the version's data as before.
    CHECK(FindResourceA(m, MAKEINTRESOURCEA(1), (char *)RT_MESSAGETABLE) && FindResourceA(m, MAKEINTRESOURCEA(1), (char *)RT_VERSION) && !FindResourceA(m, MAKEINTRESOURCEA(1), (char *)RT_ICON));
    HRSRC v = FindResourceA(m, MAKEINTRESOURCEA(1), (char *)RT_VERSION); CHECK(v && !memcmp((char *)LoadResource(m, v) + 6, L"VS_VERSION_INFO", 32));
    HMODULE s = LoadLibraryA("sfc_os.dll"); BOOL (WINAPI *is)(HANDLE, const WCHAR *) = (void *)GetProcAddress(s, "SfcIsFileProtected"); DWORD (WINAPI *on)(void *) = (void *)GetProcAddress(s, "SfcWLEventLogon");
    CHECK(is && !is(0, L"C:\\Windows\\System32\\kernel32.dll") && GetLastError() == ERROR_FILE_NOT_FOUND && on && !on(0));
    HMODULE p = LoadLibraryA("mssip32.dll"), t = LoadLibraryA("wintrust.dll"); CHECK(p && GetProcAddress(p, "CryptSIPGetSignedDataMsg") && GetProcAddress(p, "CryptSIPGetSignedDataMsg") == GetProcAddress(t, "CryptSIPGetSignedDataMsg"));
    HMODULE f = LoadLibraryA("softpub.dll"); HRESULT (WINAPI *init)(void *) = (void *)GetProcAddress(f, "SoftpubInitialize"), (WINAPI *reg)(void) = (void *)GetProcAddress(f, "DllRegisterServer");
    char data[64] = {sizeof data}; CHECK(init && init(data) == TRUST_E_PROVIDER_UNKNOWN && reg && reg() == S_OK);
    printf("tables: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
