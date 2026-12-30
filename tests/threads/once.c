// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Programs that watch what is written protect a page, and their vectored handler takes the protection off and goes on. A function of Windows
// that meets the page does its work then, and does it once. And two things that several threads or parts of a region could get wrong: a region
// that begins where no allocation does isn't given again, and a file of Windows' own that threads open for writing at once is one file.
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <string.h>
static int failed; static volatile LONG hits, ran; static char *page;
#define CHECK(what, x) do { if (!(x)) { printf("  FAILED: %s, line %d\n", what, __LINE__); failed++; } } while (0)
static void shut(char *p) { DWORD old; VirtualProtect(p, 4096, PAGE_READONLY, &old); hits = 0; }
static LONG CALLBACK opens(EXCEPTION_POINTERS *e) {
    DWORD old;
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || ++hits > 9) return EXCEPTION_CONTINUE_SEARCH;
    VirtualProtect((void *)(e->ExceptionRecord->ExceptionInformation[1] & ~0xFFFull), 4096, PAGE_READWRITE, &old);
    return EXCEPTION_CONTINUE_EXECUTION;
}
static DWORD WINAPI counts(void *p) { (void)p; InterlockedIncrement(&ran); return 0; }
static unsigned __stdcall counts_too(void *p) { return counts(p); }

static void once(const char *file) {
    HANDLE s = CreateSemaphoreW(0, 0, 100, 0); int n = 0;
    shut(page); CHECK("ReleaseSemaphore", ReleaseSemaphore(s, 1, (LONG *)page) && hits && *(LONG *)page == 0);
    while (WaitForSingleObject(s, 0) == WAIT_OBJECT_0) n++;
    CHECK("a semaphore's count", n == 1);
    shut(page); HANDLE t = CreateThread(0, 0, counts, 0, 0, (DWORD *)page); WaitForSingleObject(t, 5000); Sleep(100);
    CHECK("CreateThread", hits && ran == 1 && *(DWORD *)page == GetThreadId(t));
    ran = 0; shut(page); t = (HANDLE)_beginthreadex(0, 0, counts_too, 0, 0, (unsigned *)page); WaitForSingleObject(t, 5000); Sleep(100);
    CHECK("_beginthreadex", hits && ran == 1);
    HANDLE h = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0); LARGE_INTEGER by = { .QuadPart = 10 }, zero = { .QuadPart = 0 }, at;
    shut(page); CHECK("SetFilePointerEx", SetFilePointerEx(h, by, (LARGE_INTEGER *)page, FILE_CURRENT) && hits && ((LARGE_INTEGER *)page)->QuadPart == 10);
    CHECK("a file's position", SetFilePointerEx(h, zero, &at, FILE_CURRENT) && at.QuadPart == 10);
    *(LONG *)page = 0; shut(page); CHECK("SetFilePointer", SetFilePointer(h, 10, (LONG *)page, FILE_CURRENT) == 20 && hits);
    DWORD before = 0, after = 0; GetProcessHandleCount(GetCurrentProcess(), &before);
    shut(page); CHECK("DuplicateHandle", DuplicateHandle(GetCurrentProcess(), s, GetCurrentProcess(), (HANDLE *)page, 0, 0, DUPLICATE_SAME_ACCESS) && hits);
    GetProcessHandleCount(GetCurrentProcess(), &after); CHECK("the count of handles", after == before + 1);
}
// The page is the last of what is read, and the stream holds a part already.
static void streams(const char *file) {
    unsigned *p = (unsigned *)page, first; char text[64], *lines = page + 0x3000 - 100;
    FILE *f = fopen(file, "rb"); size_t n = fread(&first, 4, 1, f);
    CHECK("the first number", n == 1 && first == 0);
    shut(page + 0x2000); n = fread(p, 4, 0x3000 / 4, f); CHECK("fread", n == 0x3000 / 4 && hits);
    int wrong = 0; for (unsigned i = 0; i < 0x3000 / 4; i++) wrong += p[i] != i + 1;
    CHECK("what fread read", !wrong);
    // More is asked for than there is, into less memory: that is no error.
    char *end = VirtualAlloc(0, 0x20000, MEM_RESERVE, PAGE_NOACCESS); end = VirtualAlloc(end, 0x10000, MEM_COMMIT, PAGE_READWRITE);
    fseek(f, -1000, SEEK_END); hits = 0; n = fread(end + 0x10000 - 1000, 1, 3000, f); CHECK("fread at the end of a file", n == 1000 && !hits);
    fclose(f);
    char name[MAX_PATH + 8]; sprintf(name, "%s.txt", file); f = fopen(name, "wb"); for (int i = 0; i < 100; i++) fprintf(f, "line %d, which has some more text behind its number so that it is long enough to reach the page, and so on and on\n", i);
    fclose(f); f = fopen(name, "rb"); n = fread(text, 1, 5, f); shut(page + 0x3000); CHECK("fgets", n == 5 && fgets(lines, 200, f) && hits && !strncmp(lines, "0, which", 8));
    CHECK("the next line", fgets(lines, 200, f) && !strncmp(lines, "line 1, which", 13)); fclose(f); remove(name);
}
static void parts(void) {
    typedef LONG (NTAPI *Free)(HANDLE, void **, SIZE_T *, ULONG); Free give = (Free)(void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtFreeVirtualMemory");
    for (int i = 0; i < 40; i++) {
        char *p = VirtualAlloc(0, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); void *from = p; SIZE_T n = 0x1000;
        if (give((HANDLE)-1, &from, &n, MEM_RELEASE)) { VirtualFree(p, 0, MEM_RELEASE); break; }
        VirtualFree(p + 0x1000, 0, MEM_RELEASE);
        char *q = VirtualAlloc(0, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if ((ULONG_PTR)q & 0xFFFF) { CHECK("where an allocation begins", 0); break; }
    }
}
static char shared[MAX_PATH]; static HANDLE go;
static DWORD WINAPI writes(void *p) {
    DWORD i = (DWORD)(ULONG_PTR)p, n; char mine = (char)('A' + i); WaitForSingleObject(go, INFINITE);
    HANDLE h = CreateFileA(shared, GENERIC_READ | GENERIC_WRITE, 7, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return 1;
    SetFilePointer(h, i, 0, FILE_BEGIN); BOOL ok = WriteFile(h, &mine, 1, &n, 0); CloseHandle(h); return !ok;
}
// Some file that Mast has in C:\Windows and the container hasn't changed yet.
static int look(const char *folder, int deep) {
    char p[MAX_PATH + 300]; WIN32_FIND_DATAA f; snprintf(p, sizeof p, "%s\\*", folder); HANDLE h = FindFirstFileA(p, &f); int found = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do { if (f.cFileName[0] == '.') continue; snprintf(p, sizeof p, "%s\\%s", folder, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) found = deep && look(p, deep - 1);
        else if (f.nFileSizeLow > 50000 && f.nFileSizeLow < 30000000 && strlen(p) < sizeof shared && !strstr(p, ".dll") && !strstr(p, ".exe")) { strcpy(shared, p); found = 1; }
    } while (!found && FindNextFileA(h, &f));
    FindClose(h); return found;
}
static void files(void) {
    HANDLE h[8]; char text[9] = { 0 }; DWORD n;
    if (!look("C:\\windows", 2)) { puts("no file of Windows' own to write to"); return; }
    go = CreateEventA(0, 1, 0, 0); for (int i = 0; i < 8; i++) h[i] = CreateThread(0, 0, writes, (void *)(ULONG_PTR)i, 0, 0);
    Sleep(100); SetEvent(go); WaitForMultipleObjects(8, h, 1, 30000);
    HANDLE f = CreateFileA(shared, GENERIC_READ, 7, 0, OPEN_EXISTING, 0, 0); CHECK("reading it again", ReadFile(f, text, 8, &n, 0) && n == 8); CloseHandle(f);
    CHECK("what eight threads wrote to a file of Windows' own", !strcmp(text, "ABCDEFGH"));
}
int main(void) {
    char folder[MAX_PATH], file[MAX_PATH]; static unsigned numbers[16384];
    setvbuf(stdout, 0, _IONBF, 0); page = VirtualAlloc(0, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); AddVectoredExceptionHandler(1, opens);
    GetTempPathA(sizeof folder, folder); GetTempFileNameA(folder, "x", 0, file);
    for (int i = 0; i < 16384; i++) numbers[i] = i;
    FILE *f = fopen(file, "wb"); fwrite(numbers, 4, 16384, f); fclose(f);
    once(file); streams(file); remove(file); parts(); files();
    printf("once: %d wrong\n", failed); return failed;
}
