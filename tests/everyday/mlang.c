// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// mlang.dll: its functions, and all interfaces of CMultiLanguage and of the conversion object, called through their tables.

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <stdio.h>
#include <stddef.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("line %d: %s (%08lx)\n", __LINE__, #x, (unsigned long)hr); } } while (0)
static HRESULT hr;

// Method `i` of an object with the types and then the arguments that follow the object.
#define M(o, i, types, ...) (((HRESULT (WINAPI *) types)(*(void ***)(o))[i])((void *)(o), ##__VA_ARGS__))

static const GUID CLASS_MULTI = {0x275C23E2, 0x3747, 0x11D0, {0x9F, 0xEA, 0x00, 0xAA, 0x00, 0x3F, 0x86, 0x46}};
static const GUID CLASS_CONVERT = {0xD66D6F99, 0xCDAA, 0x11D0, {0xB8, 0x22, 0x00, 0xC0, 0x4F, 0xC9, 0xB3, 0x1F}};
static const GUID I_MULTI = {0x275C23E1, 0x3747, 0x11D0, {0x9F, 0xEA, 0x00, 0xAA, 0x00, 0x3F, 0x86, 0x46}};
static const GUID I_MULTI2 = {0xDCCFC164, 0x2B38, 0x11D2, {0xB7, 0xEC, 0x00, 0xC0, 0x4F, 0x8F, 0x5D, 0x9A}};
static const GUID I_MULTI3 = {0x4E5868AB, 0xB157, 0x4623, {0x9A, 0xCC, 0x6A, 0x1D, 0x9C, 0xAE, 0xBE, 0x04}};
static const GUID I_BREAK = {0xF5BE2EE1, 0xBFD7, 0x11D0, {0xB1, 0x88, 0x00, 0xAA, 0x00, 0x38, 0xC9, 0x69}};
static const GUID I_CONVERT = {0xD66D6F98, 0xCDAA, 0x11D0, {0xB8, 0x22, 0x00, 0xC0, 0x4F, 0xC9, 0xB3, 0x1F}};
static const GUID I_PAGES = {0x359F3443, 0xBD4A, 0x11D0, {0xB1, 0x88, 0x00, 0xAA, 0x00, 0x38, 0xC9, 0x69}};
static const GUID I_LINK = {0x359F3441, 0xBD4A, 0x11D0, {0xB1, 0x88, 0x00, 0xAA, 0x00, 0x38, 0xC9, 0x69}};
static const GUID I_LINK2 = {0xDCCFC162, 0x2B38, 0x11D2, {0xB7, 0xEC, 0x00, 0xC0, 0x4F, 0x8F, 0x5D, 0x9A}};
static const GUID I_ENUM_PAGE = {0x275C23E3, 0x3747, 0x11D0, {0x9F, 0xEA, 0x00, 0xAA, 0x00, 0x3F, 0x86, 0x46}};

typedef struct { DWORD flags; UINT page, family; WCHAR title[64], web[50], header[50], body[50], fixed[32], other[32]; BYTE set; } PAGE_INFO;
typedef struct { UINT page, encoding; WCHAR name[50]; } SET_INFO;
typedef struct { LCID lcid; WCHAR tag[6], name[32]; } LANGUAGE_INFO;
typedef struct { BYTE id; UINT page; WCHAR title[48], fixed[32], other[32]; } SCRIPT;
typedef struct { LONGLONG scripts; WCHAR font[32]; } SCRIPT_FONT;
typedef struct { UINT language, page; INT percent, sure; } FOUND;

typedef HRESULT (WINAPI *CONVERT)(DWORD *, DWORD, DWORD, const char *, INT *, char *, INT *);
typedef HRESULT (WINAPI *TO_WIDE)(DWORD *, DWORD, const char *, INT *, WCHAR *, INT *);
typedef HRESULT (WINAPI *FROM_WIDE)(DWORD *, DWORD, const WCHAR *, INT *, char *, INT *);

static void functions(void)
{
    HMODULE m = LoadLibraryA("mlang.dll");
    CONVERT convert = (CONVERT)(void *)GetProcAddress(m, "ConvertINetString");
    TO_WIDE wide = (TO_WIDE)(void *)GetProcAddress(m, "ConvertINetMultiByteToUnicode");
    FROM_WIDE narrow = (FROM_WIDE)(void *)GetProcAddress(m, "ConvertINetUnicodeToMultiByte");
    HRESULT (WINAPI *available)(DWORD, DWORD) = (void *)GetProcAddress(m, "IsConvertINetStringAvailable");
    HRESULT (WINAPI *name_w)(LCID, WCHAR *, int) = (void *)GetProcAddress(m, "LcidToRfc1766W");
    HRESULT (WINAPI *name_a)(LCID, char *, int) = (void *)GetProcAddress(m, "LcidToRfc1766A");
    HRESULT (WINAPI *lcid_w)(LCID *, const WCHAR *) = (void *)GetProcAddress(m, "Rfc1766ToLcidW");
    HRESULT (WINAPI *lcid_a)(LCID *, const char *) = (void *)GetProcAddress(m, "Rfc1766ToLcidA");
    char a[100];
    WCHAR w[100];
    INT n, k;
    DWORD mode;
    LCID id;
    CHECK(m && convert && wide && narrow && available && name_w && name_a && lcid_w && lcid_a);

    hr = available(65001, 1252); CHECK(hr == S_OK);
    hr = available(1200, 65000); CHECK(hr == S_OK);
    hr = available(65001, 12345); CHECK(hr == S_FALSE);
    n = 5; k = 100;
    hr = convert(NULL, 65001, 1252, "caf\xC3\xA9", &n, a, &k); CHECK(hr == S_OK && n == 5 && k == 4 && !memcmp(a, "caf\xE9", 4));
    // The size alone, and with a source up to its zero.
    k = 0;
    hr = convert(NULL, 1252, 65001, "caf\xE9", NULL, NULL, &k); CHECK(hr == S_OK && k == 5);
    n = -1; k = 100;
    hr = convert(NULL, 1252, 65001, "caf\xE9", &n, a, &k); CHECK(hr == S_OK && k == 5 && n == 4 && !strcmp(a, "caf\xC3\xA9"));
    k = 2;
    hr = convert(NULL, 1252, 65001, "caf\xE9", NULL, a, &k); CHECK(hr == E_FAIL && k == 5);
    k = 100;
    hr = convert(NULL, 1252, 12345, "abc", NULL, a, &k); CHECK(hr == S_FALSE);
    n = 6; k = 100;
    hr = wide(NULL, 65001, "\xE2\x82\xAC" "abc", &n, w, &k); CHECK(hr == S_OK && k == 4 && w[0] == 0x20AC && w[3] == 'c');
    n = 4; k = 100;
    hr = narrow(NULL, 1251, L"\x43F\x440\x438\x20AC", &n, a, &k); CHECK(hr == S_OK && k == 4 && !memcmp(a, "\xEF\xF0\xE8\x88", 4));
    k = 100;
    hr = narrow(NULL, 1252, L"a\x43F" L"b", NULL, a, &k); CHECK(hr == S_OK && k == 3 && !strcmp(a, "a?b"));

    // A character in pieces over several calls: the start is kept in the context.
    mode = 0; n = 2; k = 100;
    hr = wide(&mode, 65001, "x\xF0", &n, w, &k); CHECK(hr == S_OK && k == 1 && n == 2 && w[0] == 'x' && mode != 0);
    n = 2; k = 100;
    hr = wide(&mode, 65001, "\x9F\x98", &n, w, &k); CHECK(hr == S_OK && k == 0 && mode != 0);
    n = 2; k = 100;
    hr = wide(&mode, 65001, "\x80y", &n, w, &k); CHECK(hr == S_OK && k == 3 && w[0] == 0xD83D && w[1] == 0xDE00 && w[2] == 'y' && mode == 0);
    n = 2; k = 100;
    hr = wide(NULL, 65001, "x\xC3", &n, w, &k); CHECK(hr == S_OK && k == 2 && w[1] == 0xFFFD);
    // Asking for the size doesn't move on.
    mode = 0; n = 1; k = 0;
    hr = wide(&mode, 65001, "\xC3", &n, NULL, &k); CHECK(hr == S_OK && k == 0 && mode == 0);
    mode = 0; n = 1; k = 100;
    hr = narrow(&mode, 65001, L"\xD83D", &n, a, &k); CHECK(hr == S_OK && k == 0 && mode != 0);
    n = 1; k = 100;
    hr = narrow(&mode, 65001, L"\xDE00", &n, a, &k); CHECK(hr == S_OK && k == 4 && !memcmp(a, "\xF0\x9F\x98\x80", 4) && mode == 0);

    // RFC 2152's own examples.
    k = 100;
    hr = narrow(NULL, 65000, L"A\x2262\x391.", NULL, a, &k); CHECK(hr == S_OK && !strcmp(a, "A+ImIDkQ-."));
    k = 100;
    hr = wide(NULL, 65000, "Hi Mom +Jjo--!", NULL, w, &k); CHECK(hr == S_OK && !lstrcmpW(w, L"Hi Mom \x263A-!"));
    k = 100;
    hr = wide(NULL, 65000, "+ZeVnLIqe", NULL, w, &k); CHECK(hr == S_OK && !lstrcmpW(w, L"\x65E5\x672C\x8A9E"));
    k = 100;
    hr = narrow(NULL, 65000, L"1+1", NULL, a, &k); CHECK(hr == S_OK && !strcmp(a, "1+-1"));
    mode = 0; n = 4; k = 100;
    hr = wide(&mode, 65000, "+ZeV", &n, w, &k); CHECK(hr == S_OK && k == 1 && w[0] == 0x65E5 && mode != 0);
    n = 5; k = 100;
    hr = wide(&mode, 65000, "nLIqe", &n, w, &k); CHECK(hr == S_OK && k == 2 && w[0] == 0x672C && w[1] == 0x8A9E);
    n = 2; k = 100;
    hr = wide(&mode, 65000, "-z", &n, w, &k); CHECK(hr == S_OK && k == 1 && w[0] == 'z' && mode == 0);

    // UTF-16 in both orders, cut in the middle of a unit.
    n = 4; k = 100;
    hr = convert(NULL, 1200, 1201, "a\0\x34\x12", &n, a, &k); CHECK(hr == S_OK && k == 4 && !memcmp(a, "\0a\x12\x34", 4));
    mode = 0; n = 3; k = 100;
    hr = convert(&mode, 1201, 65001, "\0a\x20", &n, a, &k); CHECK(hr == S_OK && k == 1 && a[0] == 'a');
    n = 1; k = 100;
    hr = convert(&mode, 1201, 65001, "\xAC", &n, a, &k); CHECK(hr == S_OK && k == 3 && !memcmp(a, "\xE2\x82\xAC", 3) && mode == 0);

    hr = name_w(0x409, w, 100); CHECK(hr == S_OK && !lstrcmpW(w, L"en-us"));
    hr = name_a(0x407, a, 100); CHECK(hr == S_OK && !strcmp(a, "de"));
    hr = name_a(0x807, a, 100); CHECK(hr == S_OK && !strcmp(a, "de-ch"));
    hr = name_a(0x416, a, 100); CHECK(hr == S_OK && !strcmp(a, "pt-br"));
    hr = name_a(0x9, a, 100); CHECK(hr == S_OK && !strcmp(a, "en"));
    hr = name_a(0x409, a, 5); CHECK(FAILED(hr));
    hr = name_a(0x409, a, 0); CHECK(hr == E_INVALIDARG);
    hr = lcid_w(&id, L"en-US"); CHECK(hr == S_OK && id == 0x409);
    hr = lcid_w(&id, L"de"); CHECK(hr == S_OK && id == 0x407);
    hr = lcid_a(&id, "fr-CA"); CHECK(hr == S_OK && id == 0xC0C);
    hr = lcid_a(&id, "de-DE"); CHECK(hr == S_OK && id == 0x407);
    hr = lcid_a(&id, "en"); CHECK(hr == S_OK && id == 0x9);
    hr = lcid_a(&id, "de-zz"); CHECK(hr == S_FALSE && (id & 0x3FF) == 7);
    hr = lcid_a(&id, "qq"); CHECK(hr == E_FAIL);
    hr = lcid_a(NULL, "de"); CHECK(hr == E_INVALIDARG);
}

static void pages(void *m)
{
    static PAGE_INFO info, many[80];
    SET_INFO set;
    void *e, *e2;
    WCHAR w[100];
    UINT n, k;
    ULONG got;
    BSTR b;
    CHECK(sizeof(PAGE_INFO) == 572 && sizeof(SET_INFO) == 108);
    hr = M(m, 3, (void *, UINT *), &n); CHECK(hr == S_OK && n > 30 && n < 80);
    hr = M(m, 4, (void *, UINT, LANGID, PAGE_INFO *), 65001, 0x409, &info);
    CHECK(hr == S_OK && info.page == 65001 && info.family == 1200 && !lstrcmpW(info.web, L"utf-8") && !lstrcmpW(info.title, L"Unicode (UTF-8)") && (info.flags & 0x60000) == 0x60000);
    hr = M(m, 4, (void *, UINT, LANGID, PAGE_INFO *), 1253, 0x409, &info);
    CHECK(hr == S_OK && info.set == GREEK_CHARSET && !lstrcmpW(info.body, L"iso-8859-7") && !lstrcmpW(info.header, L"windows-1253") && info.fixed[0] && info.other[0]);
    hr = M(m, 4, (void *, UINT, LANGID, PAGE_INFO *), 932, 0x409, &info); CHECK(hr == S_OK && info.set == SHIFTJIS_CHARSET && !lstrcmpW(info.web, L"shift_jis"));
    hr = M(m, 4, (void *, UINT, LANGID, PAGE_INFO *), 4711, 0x409, &info); CHECK(hr == E_FAIL);
    hr = M(m, 5, (void *, UINT, UINT *), 28591, &k); CHECK(hr == S_OK && k == 1252);
    hr = M(m, 5, (void *, UINT, UINT *), 4711, &k); CHECK(hr == E_FAIL);

    e = NULL;
    hr = M(m, 6, (void *, DWORD, LANGID, void **), 0, 0x409, &e); CHECK(hr == S_OK && e);
    got = 0;
    hr = M(e, 4, (void *, ULONG, PAGE_INFO *, ULONG *), 80, many, &got); CHECK(hr == S_FALSE && got == n);
    for (k = 1; k < got; k++) CHECK(many[k].page > many[k - 1].page && many[k].title[0] && many[k].web[0]);
    hr = M(e, 5, (void *)); CHECK(hr == S_OK);
    hr = M(e, 6, (void *, ULONG), 2); CHECK(hr == S_OK);
    e2 = NULL;
    hr = M(e, 3, (void *, void **), &e2); CHECK(hr == S_OK && e2);
    hr = M(e2, 4, (void *, ULONG, PAGE_INFO *, ULONG *), 1, &info, &got); CHECK(hr == S_OK && got == 1 && info.page == many[2].page);
    IUnknown_Release((IUnknown *)e2);
    hr = IUnknown_QueryInterface((IUnknown *)e, &I_ENUM_PAGE, &e2); CHECK(hr == S_OK);
    IUnknown_Release((IUnknown *)e2);
    CHECK(IUnknown_Release((IUnknown *)e) == 0);
    // Only those for a mail, which are fewer.
    hr = M(m, 6, (void *, DWORD, LANGID, void **), 1, 0x409, &e); CHECK(hr == S_OK);
    hr = M(e, 4, (void *, ULONG, PAGE_INFO *, ULONG *), 80, many, &got); CHECK(got > 10 && got < n);
    for (k = 0; k < got; k++) CHECK(many[k].flags & 1);
    IUnknown_Release((IUnknown *)e);

    b = SysAllocString(L"Latin1");
    hr = M(m, 7, (void *, BSTR, SET_INFO *), b, &set); CHECK(hr == S_OK && set.page == 1252 && set.encoding == 28591);
    SysFreeString(b);
    b = SysAllocString(L"UTF-8");
    hr = M(m, 7, (void *, BSTR, SET_INFO *), b, &set); CHECK(hr == S_OK && set.encoding == 65001 && !lstrcmpW(set.name, L"utf-8"));
    SysFreeString(b);
    b = SysAllocString(L"nothing");
    hr = M(m, 7, (void *, BSTR, SET_INFO *), b, &set); CHECK(hr == E_FAIL);
    SysFreeString(b);
    hr = M(m, 24, (void *, UINT, LCID, WCHAR *, int), 1252, 0x409, w, 100); CHECK(hr == S_OK && !lstrcmpW(w, L"Western European (Windows)"));
    hr = M(m, 24, (void *, UINT, LCID, WCHAR *, int), 4711, 0x409, w, 100); CHECK(hr == S_FALSE);
    hr = M(m, 24, (void *, UINT, LCID, WCHAR *, int), 1252, 0x409, w, 5); CHECK(hr == E_FAIL);
    hr = M(m, 23, (void *, UINT, HWND), 1252, NULL); CHECK(hr == S_OK);
    hr = M(m, 29, (void *, UINT, HWND, DWORD), 1252, NULL, 0x40000000); CHECK(hr == S_OK);
    hr = M(m, 25, (void *, UINT), 4711); CHECK(hr == S_FALSE);
    hr = M(m, 26, (void *, DWORD), 0x10000000); CHECK(hr == S_OK);
}

static IStream *stream_of(const void *data, ULONG size)
{
    IStream *st = NULL;
    LARGE_INTEGER zero = {{0, 0}};
    CreateStreamOnHGlobal(NULL, TRUE, &st);
    IStream_Write(st, data, size, NULL);
    IStream_Seek(st, zero, STREAM_SEEK_SET, NULL);
    return st;
}

static void conversions(void *m)
{
    void *c = NULL, *c2 = NULL;
    char a[200];
    WCHAR w[100];
    UINT n, k, page;
    DWORD mode = 0;
    IStream *in, *out;
    LARGE_INTEGER zero = {{0, 0}};
    ULONG got;
    hr = M(m, 8, (void *, DWORD, DWORD), 1252, 65001); CHECK(hr == S_OK);
    n = 3; k = 200;
    hr = M(m, 9, (void *, DWORD *, DWORD, DWORD, BYTE *, UINT *, BYTE *, UINT *), &mode, 1252, 65001, (BYTE *)"a\xFC" "b", &n, (BYTE *)a, &k); CHECK(hr == S_OK && k == 4);
    n = 3; k = 100;
    hr = M(m, 10, (void *, DWORD *, DWORD, char *, UINT *, WCHAR *, UINT *), &mode, 1252, "a\xFC" "b", &n, w, &k); CHECK(hr == S_OK && k == 3 && w[1] == 0xFC);
    n = 3; k = 100;
    hr = M(m, 19, (void *, DWORD *, DWORD, char *, UINT *, WCHAR *, UINT *, DWORD, WCHAR *), &mode, 1252, "a\xFC" "b", &n, w, &k, 0, NULL); CHECK(hr == S_OK && k == 3);
    n = 3; k = 200;
    hr = M(m, 11, (void *, DWORD *, DWORD, WCHAR *, UINT *, char *, UINT *), &mode, 1252, L"a\xFC" L"b", &n, a, &k); CHECK(hr == S_OK && k == 3 && !memcmp(a, "a\xFC" "b", 3));
    // What a character that isn't in the page becomes.
#define EX(flags, other) (memset(a, 0, sizeof a), n = 4, k = 200, M(m, 20, (void *, DWORD *, DWORD, WCHAR *, UINT *, char *, UINT *, DWORD, WCHAR *), &mode, 20127, L"a\xE9\x43F.", &n, a, &k, flags, other))
    hr = EX(0, NULL); CHECK(hr == S_OK && !strcmp(a, "a??."));
    hr = EX(2, NULL); CHECK(hr == S_OK && !strcmp(a, "a&#233;&#1087;."));
    hr = EX(4, NULL); CHECK(hr == S_OK && !strcmp(a, "a&eacute;&#1087;."));
    hr = EX(8, L"[x]"); CHECK(hr == S_OK && !strcmp(a, "a[x][x]."));
    n = 2; k = 200; memset(a, 0, sizeof a);
    hr = M(m, 20, (void *, DWORD *, DWORD, WCHAR *, UINT *, char *, UINT *, DWORD, WCHAR *), &mode, 1251, L"\xD83D\xDE00", &n, a, &k, 2, NULL); CHECK(hr == S_OK && !strcmp(a, "&#128512;"));
    hr = M(m, 12, (void *)); CHECK(hr == S_OK);

    in = stream_of("\xD0\x9F\xD1\x80 \xE2\x82\xAC", 8);
    out = stream_of("", 0);
    hr = M(m, 18, (void *, DWORD *, DWORD, WCHAR *, DWORD, DWORD, IStream *, IStream *), &mode, 2, NULL, 65001, 20866, in, out); CHECK(hr == S_OK);
    IStream_Seek(out, zero, STREAM_SEEK_SET, NULL);
    memset(a, 0, sizeof a);
    IStream_Read(out, a, 100, &got);
    CHECK(got == 10 && !strcmp(a, "\xF0\xD2 &#8364;"));
    IStream_Release(in);
    IStream_Release(out);

    hr = M(m, 17, (void *, UINT, UINT, DWORD, void **), 65001, 1251, 2, &c); CHECK(hr == S_OK && c);
    hr = M(c, 4, (void *, UINT *), &page); CHECK(hr == S_OK && page == 65001);
    hr = M(c, 5, (void *, UINT *), &page); CHECK(hr == S_OK && page == 1251);
    hr = M(c, 6, (void *, DWORD *), &mode); CHECK(hr == S_OK && mode == 2);
    n = 5; k = 200; memset(a, 0, sizeof a);
    hr = M(c, 7, (void *, BYTE *, UINT *, BYTE *, UINT *), (BYTE *)"\xD0\x9F\xE1\xBA\x80", &n, (BYTE *)a, &k); CHECK(hr == S_OK && !strcmp(a, "\xCF&#7808;"));
    n = 1; k = 200;
    hr = M(c, 9, (void *, WCHAR *, UINT *, char *, UINT *), L"\x41F", &n, a, &k); CHECK(hr == S_OK && k == 1 && (BYTE)a[0] == 0xCF);
    n = 2; k = 100;
    hr = M(c, 8, (void *, char *, UINT *, WCHAR *, UINT *), "\xD0\x9F", &n, w, &k); CHECK(hr == S_OK && k == 1 && w[0] == 0x41F);
    hr = M(c, 3, (void *, UINT, UINT, DWORD), 4711, 1252, 0); CHECK(hr == S_FALSE);
    // The page to be found out: CP_AUTO.
    hr = M(c, 3, (void *, UINT, UINT, DWORD), 50001, 1200, 0); CHECK(hr == S_OK);
    n = 24; k = 200;
    hr = M(c, 7, (void *, BYTE *, UINT *, BYTE *, UINT *), (BYTE *)"\xCF\xF0\xE8\xE2\xE5\xF2, \xEA\xE0\xEA \xF3 \xF2\xE5\xE1\xFF \xE4\xE5\xEB\xE0", &n, (BYTE *)a, &k); CHECK(hr == S_OK && *(WCHAR *)a == 0x41F);
    hr = M(c, 6, (void *, DWORD *), &mode); CHECK(hr == S_OK && (mode & 1));
    hr = M(c, 4, (void *, UINT *), &page); CHECK(hr == S_OK && page == 1251);
    CHECK(IUnknown_Release((IUnknown *)c) == 0);

    hr = CoCreateInstance(&CLASS_CONVERT, NULL, CLSCTX_INPROC_SERVER, &I_CONVERT, &c2); CHECK(hr == S_OK && c2);
    hr = M(c2, 4, (void *, UINT *), &page); CHECK(hr == S_OK && page == 0);
    IUnknown_Release((IUnknown *)c2);
}

static void languages(void *m, void *old)
{
    LANGUAGE_INFO info;
    BSTR b = NULL;
    LCID id;
    void *e = NULL;
    ULONG got;
    int n = 0, seen = 0;
    CHECK(sizeof(LANGUAGE_INFO) == 80);
    hr = M(m, 13, (void *, LCID, BSTR *), 0x41D, &b); CHECK(hr == S_OK && !lstrcmpW(b, L"sv") && SysStringLen(b) == 2);
    hr = M(m, 14, (void *, LCID *, BSTR), &id, b); CHECK(hr == S_OK && id == 0x41D);
    SysFreeString(b);
    hr = M(m, 16, (void *, LCID, LANGID, LANGUAGE_INFO *), 0x409, 0x409, &info); CHECK(hr == S_OK && info.lcid == 0x409 && !lstrcmpW(info.tag, L"en-us") && info.name[0]);
    hr = M(old, 16, (void *, LCID, LANGUAGE_INFO *), 0x411, &info); CHECK(hr == S_OK && !lstrcmpW(info.tag, L"ja"));
    hr = M(m, 15, (void *, LANGID, void **), 0x409, &e); CHECK(hr == S_OK && e);
    while (M(e, 4, (void *, ULONG, LANGUAGE_INFO *, ULONG *), 1, &info, &got) == S_OK) { n++; if (info.lcid == 0x407) seen++; if (!info.tag[0] || !info.name[0]) seen = 99; }
    CHECK(n > 60 && seen == 1);
    IUnknown_Release((IUnknown *)e);
    hr = M(old, 15, (void *, void **), &e); CHECK(hr == S_OK);
    IUnknown_Release((IUnknown *)e);
}

static void old_interface(void *old)
{
    static PAGE_INFO info;
    void *e = NULL;
    ULONG got;
    hr = M(old, 4, (void *, UINT, PAGE_INFO *), 1250, &info); CHECK(hr == S_OK && info.page == 1250);
    hr = M(old, 6, (void *, DWORD, void **), 2, &e); CHECK(hr == S_OK && e);
    hr = M(e, 4, (void *, ULONG, PAGE_INFO *, ULONG *), 1, &info, &got); CHECK(hr == S_OK && (info.flags & 2));
    IUnknown_Release((IUnknown *)e);
    hr = M(old, 8, (void *, DWORD, DWORD), 1252, 1200); CHECK(hr == S_OK);
}

static void scripts(void *m, void *link2)
{
    SCRIPT one;
    static SCRIPT_FONT fonts[600];
    void *e = NULL;
    ULONG got;
    UINT n, k, i;
    BYTE sid;
    CHECK(sizeof(SCRIPT) == 232 && sizeof(SCRIPT_FONT) == 72);
    hr = M(m, 27, (void *, UINT *), &n); CHECK(hr == S_OK && n > 20);
    hr = M(m, 28, (void *, DWORD, LANGID, void **), 0, 0x409, &e); CHECK(hr == S_OK && e);
    for (k = 0; M(e, 4, (void *, ULONG, SCRIPT *, ULONG *), 1, &one, &got) == S_OK; k++) CHECK(one.id && one.page && one.title[0] && one.other[0]);
    CHECK(k == n);
    IUnknown_Release((IUnknown *)e);
    hr = M(link2, 13, (void *, UINT, BYTE *), 1251, &sid); CHECK(hr == S_OK && sid == 6);
    hr = M(link2, 13, (void *, UINT, BYTE *), 28592, &sid); CHECK(hr == S_OK && sid == 3);
    hr = M(link2, 13, (void *, UINT, BYTE *), 4711, &sid); CHECK(hr == E_FAIL);
    n = 0;
    hr = M(link2, 12, (void *, BYTE, DWORD, UINT *, SCRIPT_FONT *), 6, 0, &n, NULL); CHECK(hr == S_OK && n > 0);
    k = 600;
    hr = M(link2, 12, (void *, BYTE, DWORD, UINT *, SCRIPT_FONT *), 6, 0, &k, fonts); CHECK(hr == S_OK && (k == n || k == 600));
    for (i = 0; i < k; i++) CHECK((fonts[i].scripts >> 6 & 1) && fonts[i].font[0]);
    k = 1;
    hr = M(link2, 12, (void *, BYTE, DWORD, UINT *, SCRIPT_FONT *), 3, 1, &k, fonts); CHECK(hr == S_OK && k == 1);
}

static void fonts(void *link, void *link2, void *only)
{
    DWORD set, chars;
    LONG n;
    UINT page, count, i, greek;
    LOGFONTW lf;
    HDC dc = CreateCompatibleDC(NULL);
    HFONT times, made, again;
    WCHAR japan[] = L"abc\x3042\x3044xyz";
    WORD glyph;
    typedef struct { WCHAR from, to; } RANGE;
    static RANGE ranges[5000];
    hr = M(only, 5, (void *, UINT, DWORD *), 1251, &set); CHECK(hr == S_OK && set == 4);
    hr = M(only, 5, (void *, UINT, DWORD *), 932, &set); CHECK(hr == S_OK && set == 0x20000);
    // The two examples of the page.
    hr = M(only, 6, (void *, DWORD, UINT, UINT *), 0x1E0000, 1252, &page); CHECK(hr == S_OK && page == 932);
    hr = M(only, 6, (void *, DWORD, UINT, UINT *), 0x1E0000, 949, &page); CHECK(hr == S_OK && page == 949);
    hr = M(only, 6, (void *, DWORD, UINT, UINT *), 0, 949, &page); CHECK(hr == E_FAIL);
    hr = M(link, 3, (void *, WCHAR, DWORD *), 'a', &chars); CHECK(hr == S_OK && chars == 0x1F01FF);
    hr = M(link, 3, (void *, WCHAR, DWORD *), 0x44F, &chars); CHECK(hr == S_OK && (chars & 4) && !(chars & 1));
    hr = M(link, 3, (void *, WCHAR, DWORD *), 0xE01, &chars); CHECK(hr == S_OK && chars == 0x10000);
    hr = M(link, 4, (void *, WCHAR *, LONG, DWORD, DWORD *, LONG *), japan, 8, 1, &set, &n); CHECK(hr == S_OK && n == 3 && (set & 1));
    hr = M(link, 4, (void *, WCHAR *, LONG, DWORD, DWORD *, LONG *), japan + 3, 5, 1, &set, &n); CHECK(hr == S_OK && n == 2 && (set & 0x20000));
    hr = M(link, 4, (void *, WCHAR *, LONG, DWORD, DWORD *, LONG *), japan, 8, 0, &set, &n); CHECK(hr == S_OK && n == 8 && (set & 0x20000));

    memset(&lf, 0, sizeof lf);
    lf.lfHeight = -20;
    lf.lfWeight = 700;
    lstrcpyW(lf.lfFaceName, L"Times New Roman");
    times = CreateFontIndirectW(&lf);
    hr = M(link, 7, (void *, HDC, HFONT, DWORD *), dc, times, &set); CHECK(hr == S_OK && (set & 1) && (set & 4) && !(set & 0x20000));
    hr = M(link, 7, (void *, HDC, HFONT, DWORD *), dc, (HFONT)(ULONG_PTR)0x1234, &set); CHECK(hr == E_FAIL);
    // One that has it stays itself, and one for Japanese is another, with the same size and weight.
    made = NULL;
    hr = M(link, 8, (void *, HDC, DWORD, HFONT, HFONT *), dc, 4, times, &made); CHECK(hr == S_OK && made);
    CHECK(GetObjectW(made, sizeof lf, &lf) && !lstrcmpW(lf.lfFaceName, L"Times New Roman"));
    hr = M(link, 9, (void *, HFONT), made); CHECK(hr == S_OK);
    hr = M(link, 9, (void *, HFONT), made); CHECK(hr == E_FAIL);
    hr = M(link, 8, (void *, HDC, DWORD, HFONT, HFONT *), dc, 0x20000, times, &made); CHECK(hr == S_OK && made);
    CHECK(GetObjectW(made, sizeof lf, &lf) && lstrcmpW(lf.lfFaceName, L"Times New Roman") && lf.lfHeight == -20 && lf.lfWeight == 700);
    hr = M(link, 7, (void *, HDC, HFONT, DWORD *), dc, made, &set); CHECK(hr == S_OK && (set & 0x20000));
    hr = M(link, 8, (void *, HDC, DWORD, HFONT, HFONT *), dc, 0x20000, times, &again); CHECK(hr == S_OK && again == made);
    hr = M(link, 9, (void *, HFONT), made); CHECK(hr == S_OK && GetObjectType(made) == OBJ_FONT);
    hr = M(link, 9, (void *, HFONT), made); CHECK(hr == S_OK && GetObjectType(made) == 0);
    // By a character that no page has: a sign for chess.
    SelectObject(dc, times);
    made = NULL;
    hr = M(link2, 10, (void *, HDC, DWORD, WCHAR, HFONT *), dc, 0, 0x265E, &made); CHECK(hr == S_OK && made);
    SelectObject(dc, made);
    CHECK(GetGlyphIndicesW(dc, L"\x265E", 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1 && glyph != 0xFFFF);
    SelectObject(dc, times);
    hr = M(link2, 9, (void *)); CHECK(hr == S_OK && GetObjectType(made) == 0);
    hr = M(link2, 8, (void *, HFONT), made); CHECK(hr == E_FAIL);

    count = 0;
    hr = M(link2, 11, (void *, HDC, UINT *, RANGE *), dc, &count, NULL); CHECK(hr == S_OK && count > 5 && count < 5000);
    page = 5000;
    hr = M(link2, 11, (void *, HDC, UINT *, RANGE *), dc, &page, ranges); CHECK(hr == S_OK && page == count);
    for (i = greek = 0; i < page; i++) { CHECK(ranges[i].from <= ranges[i].to && (!i || ranges[i].from > ranges[i - 1].to)); if (ranges[i].from <= 0x3A9 && ranges[i].to >= 0x3A9) greek++; }
    CHECK(greek == 1);
    SelectObject(dc, GetStockObject(SYSTEM_FONT));
    DeleteObject(times);
    DeleteDC(dc);
}

static void lines(void *b)
{
    LONG n, k;
#define LINE(text, columns) M(b, 4, (void *, LCID, const WCHAR *, LONG, LONG, LONG *, LONG *), 0x409, text, lstrlenW(text), columns, &n, &k)
    hr = LINE(L"Hello world!", 8); CHECK(hr == S_OK && n == 5 && k == 1);
    hr = LINE(L"Hello world!", 5); CHECK(hr == S_OK && n == 5 && k == 1);
    hr = LINE(L"Hello world!", 12); CHECK(hr == S_OK && n == 12 && k == 0);
    hr = LINE(L"Hello   world!", 7); CHECK(hr == S_OK && n == 5 && k == 3);
    hr = LINE(L"unbreakable", 4); CHECK(hr == S_OK && n == 4 && k == 0);
    hr = LINE(L"well-known", 7); CHECK(hr == S_OK && n == 5 && k == 0);
    // Wide characters take two columns, and a full stop doesn't begin a line.
    hr = LINE(L"\x65E5\x672C\x8A9E\x65E5\x672C", 5); CHECK(hr == S_OK && n == 2 && k == 0);
    hr = LINE(L"\x65E5\x672C\x8A9E\x3002\x672C", 6); CHECK(hr == S_OK && n == 2 && k == 0);
    hr = LINE(L"\x65E5\x672C", 1); CHECK(hr == S_OK && n == 1 && k == 0);
    hr = LINE(L"abc", 0); CHECK(hr == E_INVALIDARG);
    hr = M(b, 5, (void *, LCID, UINT, const char *, LONG, LONG, LONG *, LONG *), 0x407, 65001, "Gr\xC3\xB6\xC3\x9F" "e zeigen", 14, 8, &n, &k); CHECK(hr == S_OK && n == 7 && k == 1);
    hr = M(b, 5, (void *, LCID, UINT, const char *, LONG, LONG, LONG *, LONG *), 0x407, 1252, "Gr\xF6\xDF" "e zeigen", 12, 8, &n, &k); CHECK(hr == S_OK && n == 5 && k == 1);
    hr = M(b, 3, (void *, void *, LONG, LONG, LONG, LONG *, LONG *), NULL, 0, 0, 10, &n, &k); CHECK(hr == E_NOTIMPL);
}

static UINT page_found(void *m, DWORD flags, UINT wanted, const char *text, INT size)
{
    FOUND f[8];
    INT n = 8;
    memset(f, 0, sizeof f);
    hr = M(m, 22, (void *, DWORD, DWORD, const char *, INT *, FOUND *, INT *), flags, wanted, text, &size, f, &n);
    return hr == S_OK && n > 0 ? f[0].page : 0;
}
static void detection(void *m)
{
    static const WCHAR *texts[] = {
        L"\x41F\x440\x438\x432\x435\x442, \x43A\x430\x43A \x434\x435\x43B\x430? \x42D\x442\x43E \x43F\x440\x43E\x441\x442\x43E\x439 \x442\x435\x43A\x441\x442.",
        L"\x39A\x3B1\x3BB\x3B7\x3BC\x3AD\x3C1\x3B1, \x3B1\x3C5\x3C4\x3CC \x3B5\x3AF\x3BD\x3B1\x3B9 \x3AD\x3BD\x3B1 \x3BA\x3B5\x3AF\x3BC\x3B5\x3BD\x3BF.",
        L"\x5E9\x5DC\x5D5\x5DD, \x5D6\x5D4 \x5D8\x5E7\x5E1\x5D8 \x5D1\x5E2\x5D1\x5E8\x5D9\x5EA \x5DC\x5D1\x5D3\x5D9\x5E7\x5D4.",
        L"\x645\x631\x62D\x628\x627 \x628\x643\x645 \x641\x64A \x647\x630\x627 \x627\x644\x646\x635 \x627\x644\x639\x631\x628\x64A",
        L"Za\x17C\xF3\x142\x107 g\x119\x15Bl\x105 ja\x17A\x144, a potem id\x17A do domu.",
        L"Caf\xE9 cr\xE8me, na\xEFve Stra\xDF" L"en und \xFC" L"ber die Br\xFC" L"cke. \xBFQu\xE9 tal, ni\xF1o?",
        L"G\xFCnayd\x131n, bug\xFCn hava \xE7ok g\xFCzel, de\x11Fil mi? \x130\x15Fte \x15Fimdi \x131\x15F\x131k.",
    };
    static const UINT pages[] = {1251, 1253, 1255, 1256, 1250, 1252, 1254};
    char a[400];
    UINT i, got, order[8], these[2] = {28592, 28591}, n;
    FOUND f[8];
    INT count, size;
    IStream *st;
    for (i = 0; i < 7; i++) {
        size = WideCharToMultiByte(pages[i], 0, texts[i], -1, a, 400, NULL, NULL) - 1;
        got = page_found(m, 0, 0, a, size);
        if (got != pages[i]) printf("a text of %u is taken for %u\n", pages[i], got);
        CHECK(got == pages[i]);
        got = page_found(m, 0, pages[i], a, size); CHECK(got == pages[i]);
        size = WideCharToMultiByte(65001, 0, texts[i], -1, a, 400, NULL, NULL) - 1;
        CHECK(page_found(m, 0, 0, a, size) == 65001);
        CHECK(page_found(m, 0, 0, (const char *)texts[i], 2 * lstrlenW(texts[i])) == 1200 || i < 4);
    }
    size = WideCharToMultiByte(20866, 0, texts[0], -1, a, 400, NULL, NULL) - 1;
    CHECK(page_found(m, 0, 0, a, size) == 20866);
    size = WideCharToMultiByte(866, 0, texts[0], -1, a, 400, NULL, NULL) - 1;
    CHECK(page_found(m, 0, 0, a, size) == 866);
    CHECK(page_found(m, 0, 0, "plain text", 10) == 20127);
    CHECK(page_found(m, 1, 0, "Hi Mom +Jjo--!", 14) == 65000);
    CHECK(page_found(m, 0, 0, "\xFF\xFE" "a\0", 4) == 1200);
    CHECK(page_found(m, 0, 0, "\xEF\xBB\xBF" "a", 4) == 65001);
    CHECK(page_found(m, 8, 0, "<meta charset=\"ISO-8859-2\">x", 28) == 28592);
    CHECK(page_found(m, 0, 0, "", 0) == 0);
    st = stream_of("\xD0\x9F\xD1\x80", 4);
    count = 8;
    hr = M(m, 21, (void *, DWORD, DWORD, IStream *, FOUND *, INT *), 0, 0, st, f, &count); CHECK(hr == S_OK && count == 1 && f[0].page == 65001);
    IStream_Release(st);

    n = 8;
    hr = M(m, 30, (void *, DWORD, const WCHAR *, UINT, const UINT *, UINT, UINT *, UINT *, const WCHAR *), 0, L"plain", 5, NULL, 0, order, &n, NULL); CHECK(hr == S_OK && n > 1 && order[0] == 20127);
    n = 8;
    hr = M(m, 30, (void *, DWORD, const WCHAR *, UINT, const UINT *, UINT, UINT *, UINT *, const WCHAR *), 0x20, L"\x142", 1, these, 2, order, &n, NULL); CHECK(hr == S_OK && n == 1 && order[0] == 28592);
    n = 8;
    hr = M(m, 30, (void *, DWORD, const WCHAR *, UINT, const UINT *, UINT, UINT *, UINT *, const WCHAR *), 0x20, L"\x5D0", 1, these, 2, order, &n, NULL); CHECK(hr == S_FALSE && n == 0);
    n = 8;
    hr = M(m, 30, (void *, DWORD, const WCHAR *, UINT, const UINT *, UINT, UINT *, UINT *, const WCHAR *), 0x80, L"\x20AC", 1, NULL, 0, order, &n, NULL); CHECK(hr == S_OK && order[0] == 65001);
    st = stream_of(L"abc", 6);
    n = 1;
    hr = M(m, 31, (void *, DWORD, IStream *, const UINT *, UINT, UINT *, UINT *, const WCHAR *), 0, st, NULL, 0, order, &n, NULL); CHECK(hr == S_OK && n == 1 && order[0] == 20127);
    IStream_Release(st);
}

int main(void)
{
    IUnknown *m = NULL, *old = NULL, *third = NULL, *link = NULL, *link2 = NULL, *only = NULL, *b = NULL, *same = NULL, *first = NULL;
    setvbuf(stdout, NULL, _IONBF, 0);
    hr = CoInitialize(NULL);
    functions();
    hr = CoCreateInstance(&CLASS_MULTI, NULL, CLSCTX_INPROC_SERVER, &I_MULTI2, (void **)&m); CHECK(hr == S_OK && m);
    if (m) {
        hr = IUnknown_QueryInterface(m, &I_MULTI, (void **)&old); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(m, &I_MULTI3, (void **)&third); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(m, &I_LINK, (void **)&link); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(old, &I_LINK2, (void **)&link2); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(link, &I_PAGES, (void **)&only); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(link2, &I_BREAK, (void **)&b); CHECK(hr == S_OK);
        // One object: the same IUnknown from each.
        hr = IUnknown_QueryInterface(m, &IID_IUnknown, (void **)&first); CHECK(hr == S_OK);
        hr = IUnknown_QueryInterface(b, &IID_IUnknown, (void **)&same); CHECK(hr == S_OK && first == same);
        IUnknown_Release(same);
        IUnknown_Release(first);
        hr = IUnknown_QueryInterface(m, &IID_IStream, (void **)&same); CHECK(hr == E_NOINTERFACE && !same);
        pages(m);
        conversions(m);
        languages(m, old);
        old_interface(old);
        scripts(m, link2);
        fonts(link, link2, only);
        lines(b);
        detection(third);
        IUnknown_Release(b); IUnknown_Release(only); IUnknown_Release(link2); IUnknown_Release(link); IUnknown_Release(third); IUnknown_Release(old);
        CHECK(IUnknown_Release(m) == 0);
    }
    CoUninitialize();
    printf("mlang: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
