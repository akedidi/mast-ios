// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The heap and the small functions of the C runtime for ARM64EC code, which gets ARM64 versions of them, and for x86-64 code. The program is one kind and
// cheap.dll, the same file with -DDLL, the other: each call is made by both on places that are alike, and has to say and leave the same.
// Text ends at the last byte before memory that isn't there. Then both kinds of code give each other's blocks back, on many threads.
#define _WIN32_WINNT 0x0A00
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

typedef unsigned long long U;
typedef unsigned char B;
// The arguments, by what kind of function it is, and what it says. A pointer is told as how far it is behind the first one, plus 1.
typedef struct { B *a, *b; U n; int c; double d; U out[2], fault; } Call;

#define LIST \
 X(strlen, NUMBER, size_t(const void *), f(k->a)) X(wcslen, NUMBER, size_t(const void *), f(k->a)) \
 X(strcmp, BOTH, int(const void *, const void *), f(k->a, k->b)) X(wcscmp, BOTH, int(const void *, const void *), f(k->a, k->b)) \
 X(strncmp, BOTH, int(const void *, const void *, size_t), f(k->a, k->b, k->n)) X(wcsncmp, BOTH, int(const void *, const void *, size_t), f(k->a, k->b, k->n)) \
 X(_stricmp, BOTH, int(const void *, const void *), f(k->a, k->b)) X(_wcsicmp, BOTH, int(const void *, const void *), f(k->a, k->b)) \
 X(_strnicmp, BOTH, int(const void *, const void *, size_t), f(k->a, k->b, k->n)) X(_wcsnicmp, BOTH, int(const void *, const void *, size_t), f(k->a, k->b, k->n)) \
 X(strstr, FOUND, void *(const void *, const void *), f(k->a, k->b)) X(wcsstr, FOUND, void *(const void *, const void *), f(k->a, k->b)) \
 X(strchr, FOUND, void *(const void *, int), f(k->a, k->c)) X(wcschr, FOUND, void *(const void *, int), f(k->a, k->c)) \
 X(strrchr, FOUND, void *(const void *, int), f(k->a, k->c)) X(wcsrchr, FOUND, void *(const void *, int), f(k->a, k->c)) \
 X(_strlwr, FOUND, void *(void *), f(k->a)) X(_strupr, FOUND, void *(void *), f(k->a)) X(_wcslwr, FOUND, void *(void *), f(k->a)) X(_wcsupr, FOUND, void *(void *), f(k->a)) \
 X(memchr, MEMORY, void *(const void *, int, size_t), f(k->a, k->c, k->n)) X(memcmp, MEMORY, int(const void *, const void *, size_t), f(k->a, k->b, k->n)) \
 X(memset, MEMORY, void *(void *, int, size_t), f(k->a, k->c, k->n)) \
 X(memcpy, COPY, void *(void *, const void *, size_t), f(k->a, k->b, k->n)) X(memmove, COPY, void *(void *, const void *, size_t), f(k->a, k->b, k->n)) \
 X(memcpy_s, COPY, int(void *, size_t, const void *, size_t), f(k->a, k->c, k->b, k->n)) X(memmove_s, COPY, int(void *, size_t, const void *, size_t), f(k->a, k->c, k->b, k->n)) \
 X(strcpy, TEXT, void *(void *, const void *), f(k->a, k->b)) X(wcscpy, TEXT, void *(void *, const void *), f(k->a, k->b)) \
 X(strcat, TEXT, void *(void *, const void *), f(k->a, k->b)) X(wcscat, TEXT, void *(void *, const void *), f(k->a, k->b)) \
 X(strncpy, TEXT, void *(void *, const void *, size_t), f(k->a, k->b, k->n)) X(wcsncpy, TEXT, void *(void *, const void *, size_t), f(k->a, k->b, k->n)) \
 X(isupper, SIGN, int(int), f(k->c)) X(iswupper, SIGN, int(int), f(k->c)) X(islower, SIGN, int(int), f(k->c)) X(iswlower, SIGN, int(int), f(k->c)) \
 X(isdigit, SIGN, int(int), f(k->c)) X(iswdigit, SIGN, int(int), f(k->c)) X(isalpha, SIGN, int(int), f(k->c)) X(iswalpha, SIGN, int(int), f(k->c)) \
 X(isalnum, SIGN, int(int), f(k->c)) X(iswalnum, SIGN, int(int), f(k->c)) X(isxdigit, SIGN, int(int), f(k->c)) X(iswxdigit, SIGN, int(int), f(k->c)) \
 X(isspace, SIGN, int(int), f(k->c)) X(iswspace, SIGN, int(int), f(k->c)) X(iscntrl, SIGN, int(int), f(k->c)) X(iswcntrl, SIGN, int(int), f(k->c)) \
 X(isgraph, SIGN, int(int), f(k->c)) X(iswgraph, SIGN, int(int), f(k->c)) X(isprint, SIGN, int(int), f(k->c)) X(iswprint, SIGN, int(int), f(k->c)) \
 X(ispunct, SIGN, int(int), f(k->c)) X(iswpunct, SIGN, int(int), f(k->c)) X(tolower, SIGN, int(int), f(k->c)) X(toupper, SIGN, int(int), f(k->c)) \
 X(towlower, SIGN, int(int), f(k->c) & 0xFFFF) X(towupper, SIGN, int(int), f(k->c) & 0xFFFF) \
 X(floor, REAL, double(double), f(k->d)) X(ceil, REAL, double(double), f(k->d)) X(trunc, REAL, double(double), f(k->d)) X(round, REAL, double(double), f(k->d)) \
 X(fabs, REAL, double(double), f(k->d)) X(sqrt, REAL, double(double), f(k->d)) X(modf, REAL, double(double, void *), f(k->d, &k->out[1])) \
 X(floorf, SINGLE, float(float), f(single(k))) X(ceilf, SINGLE, float(float), f(single(k))) X(truncf, SINGLE, float(float), f(single(k))) X(roundf, SINGLE, float(float), f(single(k))) \
 X(sqrtf, SINGLE, float(float), f(single(k))) X(fabsf, SINGLE, float(float), f(single(k))) X(modff, SINGLE, float(float, void *), f(single(k), &k->out[1])) \
 X(_finite, KIND, int(double), f(k->d)) X(_isnan, KIND, int(double), f(k->d)) X(_fpclass, KIND, int(double), f(k->d)) X(_dclass, KIND, short(double), f(k->d)) X(_ldclass, KIND, short(double), f(k->d)) \
 X(_dsign, KIND, int(double), f(k->d)) X(_ldsign, KIND, int(double), f(k->d)) X(_fdclass, KIND, short(float), f(single(k))) X(_fdsign, KIND, int(float), f(single(k))) \
 X(_finitef, KIND, int(float), f(single(k))) X(_isnanf, KIND, int(float), f(single(k))) \
 X(RtlMoveMemory, COPY, void(void *, const void *, size_t), (f(k->a, k->b, k->n), 0)) X(RtlFillMemory, MEMORY, void(void *, size_t, int), (f(k->a, k->n, k->c), 0)) X(RtlZeroMemory, MEMORY, void(void *, size_t), (f(k->a, k->n), 0))
enum { NUMBER, BOTH, FOUND, MEMORY, COPY, TEXT, SIGN, REAL, SINGLE, KIND };

static float single(Call *k) { union { unsigned u; float f; } v = { .u = (unsigned)(U)k->n }; return v.f; }
static U from_double(double v) { union { double d; U u; } x = { .d = v }; return x.u; }
static U from_float(float v) { union { float f; unsigned u; } x = { .f = v }; return x.u; }
static U from_int(int v) { return (U)(long long)v; }
static U from_size(size_t v) { return v; }
static U from_pointer(Call *k, void *p) { return p ? (U)((B *)p - k->a) + 1 : 0; }
static struct { const char *name; int sort; void *at; } functions[] = {
#define X(name, sort, type, made) { #name, sort, 0 },
LIST
#undef X
};
#define COUNT (int)(sizeof functions / sizeof *functions)
#define PICK(v) _Generic((v), double: from_double, float: from_float, size_t: from_size, short: from_int, int: from_int, void *: from_address)(v)
static __thread Call *now;
static U from_address(void *p) { return from_pointer(now, p); }
static U result(Call *k, int i) {
    now = k;
    int n = 0;
#define X(name, sort, type, made) if (i == n++) { __typeof__(type) *f = (__typeof__(type) *)functions[i].at; return PICK(made); }
LIST
#undef X
    return 0;
}
static void *find(const char *name) {
    static const wchar_t *const names[] = { L"ucrtbase.dll", L"msvcrt.dll", L"ntdll.dll", L"msvcr120.dll" };
    for (int i = 0; i < 4; i++) { void *p = (void *)GetProcAddress(LoadLibraryW(names[i]), name); if (p) return p; }
    return 0;
}
static void *(*own_malloc)(size_t), *(*own_calloc)(size_t, size_t), *(*own_realloc)(void *, size_t);
static void (*own_free)(void *);
static void ready(void) {
    for (int i = 0; i < COUNT; i++) functions[i].at = find(functions[i].name);
    own_malloc = find("malloc"); own_calloc = find("calloc"); own_realloc = find("realloc"); own_free = find("free");
}

// What the heap says, in one call: 0 to 9.
typedef struct { HANDLE heap; void *at; size_t size; DWORD flags; U says, fault; } Block;
static void block(int what, Block *b) {
    switch (what) {
    case 0: b->at = HeapAlloc(b->heap, b->flags, b->size); break;
    case 1: b->says = (U)HeapFree(b->heap, b->flags, b->at) != 0; break;
    case 2: { void *p = HeapReAlloc(b->heap, b->flags, b->at, b->size); b->says = p != 0; if (p) b->at = p; break; }
    case 3: b->says = HeapSize(b->heap, b->flags, b->at); break;
    case 4: b->at = own_malloc(b->size); break;
    case 5: own_free(b->at); break;
    case 6: { void *p = own_realloc(b->at, b->size); b->says = p != 0; if (p || !b->size) b->at = p; break; }
    case 7: b->at = own_calloc(b->size ? 8 : b->flags, (b->size + 7) / 8); break;
    }
}

// Blocks that go from thread to thread: each has its size in front and is full of one byte that follows from that and its place.
typedef struct { void *volatile *slots; int count, rounds; unsigned seed; HANDLE heap; volatile LONG *wrong; } Work;
static unsigned next(unsigned *seed) { return (*seed = *seed * 1664525 + 1013904223) >> 8; }
static B mark(void *p, unsigned size) { return (B)(((U)p >> 4) * 31 + size * 7 + 1); }
static int sound(void *p) {
    unsigned size = *(unsigned *)p;
    if (size < 4 || size > 5000) return 0;
    for (unsigned i = 4; i < size; i++) if (((B *)p)[i] != mark(p, size)) return 0;
    return 1;
}
static DWORD WINAPI work(void *a) {
    Work w = *(Work *)a;
    HANDLE process = GetProcessHeap();
    unsigned seed = w.seed;
    for (int i = 0; i < w.rounds; i++) {
        unsigned r = next(&seed), size = 4 + (r & 15 ? next(&seed) % 300 : next(&seed) % 4000), zero = r >> 4 & 1, slot = next(&seed) % (unsigned)w.count;
        // Even slots have blocks of a heap of their own, the others of the process's.
        void *p = !(slot & 1) ? HeapAlloc(w.heap, zero ? HEAP_ZERO_MEMORY : 0, size) : r & 32 ? HeapAlloc(process, zero ? HEAP_ZERO_MEMORY : 0, size) : zero ? own_calloc(size, 1) : own_malloc(size);
        if (!p) { InterlockedIncrement(w.wrong); break; }
        if (zero) for (unsigned j = 0; j < size; j++) if (((B *)p)[j]) { InterlockedIncrement(w.wrong); break; }
        *(unsigned *)p = size;
        for (unsigned j = 4; j < size; j++) ((B *)p)[j] = mark(p, size);
        if (!(r >> 6 & 7)) {
            unsigned more = 4 + next(&seed) % 1200;
            void *q = slot & 1 ? own_realloc(p, more) : HeapReAlloc(w.heap, 0, p, more);
            if (!q) { InterlockedIncrement(w.wrong); break; }
            for (unsigned j = 4; j < size && j < more; j++) if (((B *)q)[j] != mark(p, size)) { InterlockedIncrement(w.wrong); break; }
            p = q; *(unsigned *)p = size = more;
            for (unsigned j = 4; j < size; j++) ((B *)p)[j] = mark(p, size);
        }
        p = InterlockedExchangePointer((void **)&w.slots[slot], p);
        if (!p) continue;
        if (!sound(p) || HeapSize(slot & 1 ? process : w.heap, 0, p) != *(unsigned *)p) InterlockedIncrement(w.wrong);
        if (!(slot & 1)) { if (!HeapFree(w.heap, 0, p)) InterlockedIncrement(w.wrong); }
        else if (r & 64) own_free(p); else HeapFree(process, 0, p);
    }
    return 0;
}
static DWORD WINAPI forever(void *a) { HANDLE heap = a; for (unsigned i = 0;; i++) { void *p = HeapAlloc(heap, 0, i & 255); p = HeapReAlloc(heap, 0, p, 300 - (i & 255)); HeapFree(heap, 0, p); } }

// Each part for the other side.
typedef struct { void (*call)(int, Call *); void (*block)(int, Block *); LPTHREAD_START_ROUTINE work, forever; void (*nothing)(void); } Side;
static LONG seen(EXCEPTION_POINTERS *p, U *fault) {
    *fault = p->ExceptionRecord->ExceptionCode;
    if (*fault == STATUS_ACCESS_VIOLATION) *fault |= (U)(p->ExceptionRecord->ExceptionInformation[0] + 1) << 32;
    return EXCEPTION_EXECUTE_HANDLER;
}
static __declspec(noinline) void one(int i, Call *k) { k->out[0] = result(k, i); }
static void side_call(int i, Call *k) { k->fault = 0; __try { one(i, k); } __except (seen(GetExceptionInformation(), &k->fault)) { k->out[0] = 0; } }
static __declspec(noinline) void one_block(int what, Block *b) { block(what, b); }
static void side_block(int what, Block *b) { b->fault = 0; b->says = 0; __try { one_block(what, b); } __except (seen(GetExceptionInformation(), &b->fault)) { b->says = 0; } }
static void nothing(void) {}

#ifdef DLL
__declspec(dllexport) void side(Side *s) { ready(); *s = (Side){ side_call, side_block, work, forever, nothing }; }
#else
static int failed;
static Side here = { side_call, side_block, work, forever, nothing }, there;
static unsigned seed = 12345;
static void check(const char *what, int ok) { if (!ok && failed++ < 30) printf("wrong: %s\n", what); }
static unsigned any(unsigned below) { return next(&seed) % below; }
#define ROOM 0x10000
// Two places each for the first and the second argument, with nothing behind them.
static B *firsts[2], *seconds[2];
static B *room(void) { B *p = VirtualAlloc(0, 2 * ROOM, MEM_RESERVE, PAGE_NOACCESS); return VirtualAlloc(p, ROOM, MEM_COMMIT, PAGE_READWRITE); }

// Pages that a handler of the program's opens when they are touched, as programs do that want to know what is written: the call goes on, and what
// it says and leaves is as if they had been open. Not with what goes to the runtime, whose functions can't go on in the middle: other letters and odd places. 1: nothing may be done with them, 2: they may be read.
static volatile LONG opened;
static int watching;
static LONG CALLBACK open_it(EXCEPTION_POINTERS *p) {
    DWORD old;
    if (!watching || p->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    void *at = (void *)(p->ExceptionRecord->ExceptionInformation[1] & ~4095ull);
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery(at, &m, sizeof m) || m.State != MEM_COMMIT || m.Protect == PAGE_READWRITE) return EXCEPTION_CONTINUE_SEARCH;
    opened++;
    return VirtualProtect(at, 4096, PAGE_READWRITE, &old) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
static void protect(void *at, size_t size, DWORD how) { DWORD old; if (!VirtualProtect(at, size, how, &old)) check("VirtualProtect", 0); }

// Both do it, on places that are alike, and all is compared.
static void both(int i, Call k, U first, U second, const char *what) {
    Call c[2];
    // The first refused access may come after writes to pages that were open.
    unsigned which = watching ? 1 + any(255) : 0;
    for (int j = 0; j < 2; j++) {
        c[j] = k; c[j].out[0] = c[j].out[1] = 0;
        c[j].a = firsts[j] + first;
        // The second argument in the same place as the first one, for those that overlap.
        c[j].b = second >> 32 ? firsts[j] + (unsigned)second : seconds[j] + second;
        B *pages[2] = { firsts[j] + ROOM - 0x4000, seconds[j] + ROOM - 0x4000 };
        for (int l = 0; l < 8; l++) if (which >> l & 1) protect(pages[l >> 2] + 0x1000 * (l & 3), 0x1000, watching == 1 ? PAGE_NOACCESS : PAGE_READONLY);
        (j ? there : here).call(i, &c[j]);
        if (watching) for (int l = 0; l < 2; l++) protect(pages[l], 0x4000, PAGE_READWRITE);
    }
    int same = c[0].out[0] == c[1].out[0] && c[0].out[1] == c[1].out[1] && c[0].fault == c[1].fault;
    // Of a function that met a fault only what is in front of the first place counts.
    U from = first > 64 ? first - 64 : 0, size = c[0].fault ? first - from : ROOM - from;
    int memory = first > ROOM || (!memcmp(firsts[0] + from, firsts[1] + from, size) && !memcmp(seconds[0], seconds[1], ROOM));
    if ((!same || !memory) && failed++ < 20)
        printf("wrong: %s of %s: %llx %llx %llx and not %llx %llx %llx, memory %s; at %llx %llx, n %llx, c %x\n", functions[i].name, what,
            c[0].out[0], c[0].out[1], c[0].fault, c[1].out[0], c[1].out[1], c[1].fault, memory ? "the same" : "not", first, second, k.n, k.c);
    if (!memory) for (int j = 0; j < 2; j++) memcpy(j ? seconds[1] : firsts[1], j ? seconds[0] : firsts[0], ROOM);
}
// Text of a few letters, so that much is alike, and now and then one from elsewhere.
static void text(B *at[2], U place, U units, int wide, int odd) {
    static const char letters[] = "aAbBzZ@[`{ 0";
    for (U u = 0; u <= units; u++) {
        unsigned v = u == units ? 0 : odd && !any(24) ? 1 + any(wide ? 0xFFFE : 254) : (B)letters[any(any(3) ? 3 : 12)];
        for (int j = 0; j < 2; j++) if (wide) memcpy(at[j] + place + 2 * u, &v, 2); else at[j][place + u] = (B)v;
    }
}
static U length(void) { return watching && any(2) ? 3000 + any(4000) : any(4) ? any(24) : any(8) ? any(150) : any(5000); }
static void texts(int rounds) {
    for (int i = 0; i < COUNT; i++) {
        if (functions[i].sort > TEXT) continue;
        const char *name = functions[i].name;
        int wide = !strncmp(name, "wcs", 3) || !strncmp(name, "_wcs", 4), unit = wide ? 2 : 1, sort = functions[i].sort, counted = name[3] == 'n' || strstr(name, "nicmp") != 0;
        for (int round = 0; round < rounds; round++) {
            U m = length(), n = any(3) ? m : length(), shift = round & 1 ? 0 : any(40);
            Call k = { .n = any(4) ? any(20) : length(), .c = any(5) ? "aAbBz"[any(5)] : any(3) ? 0 : (int)any(70000) };
            if (sort == MEMORY) {
                U size = length(), a = ROOM - size - shift, b = ROOM - size - (any(2) ? shift : any(40));
                k.n = size;
                for (U u = 0; u < size; u++) firsts[0][a + u] = firsts[1][a + u] = (B)(u * 7 % 251);
                for (U u = 0; u < size; u++) seconds[0][b + u] = seconds[1][b + u] = firsts[0][a + u];
                if (size && any(3)) { U u = any((unsigned)size); seconds[0][b + u] = seconds[1][b + u] = (B)any(256); }
                k.c = size && any(4) ? firsts[0][a + any((unsigned)size)] : any(2) ? 253 : (int)any(251);
                // Its count may say more than there is, if the byte is there.
                if (!strcmp(name, "memchr") && size && any(2) && memchr(firsts[0] + a, k.c, size)) k.n = any(2) ? ~0ull : size + 100000;
                both(i, k, a, b, "memory");
                continue;
            }
            if (sort == COPY) {
                U size = length(), a = ROOM - size - shift, b = ROOM - size - any(40);
                k.n = size; k.c = any(8) ? (int)size + (int)any(3) : (int)any(100);
                for (U u = 0; u < size + 200 && u < ROOM; u++) firsts[0][ROOM - 1 - u] = firsts[1][ROOM - 1 - u] = (B)any(256);
                for (U u = 0; u < size; u++) seconds[0][b + u] = seconds[1][b + u] = (B)any(256);
                // memcpy may be used for what overlaps too, as many programs do.
                if (any(2)) b = 1ull << 32 | (a > 200 ? a - any(200) + (any(2) && shift ? any((unsigned)shift + 1) : 0) : a);
                both(i, k, a, b, "memory");
                continue;
            }
            // The text that is written gets room, and the others none.
            U a = ROOM - unit * (m + 1) - unit * shift, b = ROOM - unit * (n + 1) - (any(3) ? 0 : unit * any(40));
            if (wide && !watching && !any(16)) { if (shift) a++; if (b < ROOM - 2 * (n + 1)) b++; }
            if (sort == TEXT) {
                U all = unit * ((name[3] == 'c' && name[4] == 'a' ? m + n : counted ? (k.n > n ? k.n : n) : n) + 1);
                if (name[3] == 'c' && name[4] == 'a') a = ROOM - all - unit * shift; else { a = ROOM - all - unit * shift; m = 0; }
                memset(firsts[0] + ROOM - 12000, 0xEE, 12000); memset(firsts[1] + ROOM - 12000, 0xEE, 12000);
            }
            int odd = !watching && any(3) == 0;
            text(firsts, a, m, wide, odd);
            if (sort == BOTH && any(4)) {
                // The same but for its end, one letter, or the letters' size.
                text(seconds, b, n, wide, 0);
                U same = m < n ? m : n;
                for (int j = 0; j < 2; j++) memcpy(seconds[j] + b, firsts[j] + a, same * unit);
                if (same && any(2)) { U u = any((unsigned)same); for (int j = 0; j < 2; j++) seconds[j][b + u * unit] ^= 32; }
                if (!any(2) && m == n) for (int j = 0; j < 2; j++) for (U u = 0; u < n; u++) if (seconds[j][b + u * unit] == 'a' && !(u % 3)) seconds[j][b + u * unit] = 'A';
            } else {
                if (sort == FOUND) { n = any(5) ? any(4) : any(12); b = ROOM - unit * (n + 1); }
                text(seconds, b, n, wide, odd);
                if (sort == FOUND && m > n && any(2)) { U u = any((unsigned)(m - n)); for (int j = 0; j < 2; j++) memcpy(seconds[j] + b, firsts[j] + a + u * unit, n * unit); }
            }
            if (counted && !any(5)) k.n = ~0ull >> 2;
            if (sort == TEXT && counted && k.n > 12000) k.n = 10;
            if (wide) k.c &= 0xFFFF;
            // Zeros in the middle, as from a letter with a changed bit, are fine: the text ends there.
            both(i, k, a, b, "text");
        }
        if (watching) continue;
        // And the end isn't there, or nothing is.
        for (int more = 0; more < 40; more += unit) {
            for (int j = 0; j < 2; j++) { memset(firsts[j] + ROOM - 200, 'a', 200); memset(seconds[j] + ROOM - 200, 'a', 200); }
            Call k = { .n = (U)more + 100, .c = sort == COPY ? 100000 : 'b' };
            both(i, k, ROOM - more, ROOM - more, "what ends too late");
            if (sort >= COPY) { both(i, k, ROOM - 200, ROOM - more, "a source that ends too early"); both(i, k, ROOM - more, ROOM - 200, "a target that ends too early"); }
        }
        if (sort != TEXT) for (int j = 0; j < 2; j++) {
            Call k[2] = { { .a = 0, .b = seconds[0], .n = 5, .c = 5 }, { .a = 0, .b = seconds[0], .n = 5, .c = 5 } };
            if (j) for (int l = 0; l < 2; l++) { k[l].a = firsts[0]; k[l].b = 0; }
            here.call(i, &k[0]); there.call(i, &k[1]);
            if ((k[0].out[0] != k[1].out[0] || k[0].fault != k[1].fault) && failed++ < 20) printf("wrong: %s of NULL: %llx %llx and not %llx %llx\n", name, k[0].out[0], k[0].fault, k[1].out[0], k[1].fault);
        }
    }
}
static void numbers(void) {
    static const U some[] = { 0, 1, 0xFFFFFFFFFFFFF, 0x10000000000000, 0x3FDFFFFFFFFFFFFF, 0x3FE0000000000000, 0x3FEFFFFFFFFFFFFF, 0x3FF0000000000000, 0x3FF8000000000000, 0x4000000000000000, 0x4004000000000000,
        0x4320000000000000, 0x432FFFFFFFFFFFFF, 0x4330000000000000, 0x4330000000000001, 0x433FFFFFFFFFFFFF, 0x4340000000000000, 0x7FEFFFFFFFFFFFFF, 0x7FF0000000000000, 0x7FF0000000000001, 0x7FF7FFFFFFFFFFFF, 0x7FF8000000000000, 0x7FFFFFFFFFFFFFFF };
    static const unsigned few[] = { 0, 1, 0x7FFFFF, 0x800000, 0x3EFFFFFF, 0x3F000000, 0x3F7FFFFF, 0x3F800000, 0x3FC00000, 0x40000000, 0x40200000, 0x4A800000, 0x4AFFFFFF, 0x4B000000, 0x4B000001, 0x4B7FFFFF, 0x4B800000, 0x7F7FFFFF, 0x7F800000,
        0x7F800001, 0x7FBFFFFF, 0x7FC00000, 0x7FFFFFFF };
    // In each way of rounding, and with small numbers taken for 0.
    static const unsigned ways[] = { 0, 0x100, 0x200, 0x300, 0x01000000 };
    unsigned (*control)(unsigned, unsigned) = find("_controlfp");
    for (int w = 0; w < 5; w++) {
        if (control) control(ways[w], 0x03000300);
        for (int i = 0; i < COUNT; i++) {
            int sort = functions[i].sort;
            if (sort == SIGN && !w) for (int c = -3; c < 66000; c++) { Call k = { .c = c }; if (c > 700 && c % 7) continue; if (c > 255 && c < 65536 && strncmp(functions[i].name + 2, "w", 1)) continue; both(i, k, 0, 0, "a character"); }
            if (sort < REAL) continue;
            for (int r = 0; r < 3000; r++) {
                U v = r < 46 ? some[r / 2] | (U)(r & 1) << 63 : (U)any(1 << 24) << 40 | (U)any(1 << 24) << 20 | any(1 << 24);
                if (r >= 46 && r % 3) v = (v & 0x800FFFFFFFFFFFFF) | (U)(1020 + any(60)) << 52;
                unsigned f = r < 46 ? few[r / 2] | (unsigned)(r & 1) << 31 : any(1 << 24) << 8 | any(256);
                if (r >= 46 && r % 3) f = (f & 0x807FFFFF) | (124 + any(30)) << 23;
                Call k = { .n = f };
                memcpy(&k.d, &v, 8);
                both(i, k, 0, 0, "a number");
            }
        }
        if (control) control(0, 0x03000300);
    }
}

// The heap: what is wrong has to be found alike, whoever made the block and whoever gives it back.
static int zeros(const B *p, size_t n) { while (n) if (p[--n]) return 0; return 1; }
static void mistakes(HANDLE heap, int c) {
    int give = c ? 5 : 1, make = c ? 4 : 0, size = 3, again = c ? 6 : 2;
    static const char *const what[] = { "a block given back twice", "with another between", "a place within a block", "an odd place", "a header that was written over", "its check", "the size of a block that is gone", "a new size for one", "one of another heap", "no block" };
    for (int kind = 0; kind < 10; kind++) for (int maker = 0; maker < 2; maker++) for (int n = 16; n <= 5000; n = n * 5 / 2) {
        Block says[2];
        for (int j = 0; j < 2; j++) {
            Side *m = maker ? &there : &here, *s = j ? &there : &here;
            Block b = { .heap = heap, .size = (size_t)n }, other = b;
            m->block(make, &b); m->block(make, &other);
            U kept[2];
            Block t = b;
            memcpy(kept, (B *)b.at - 16, 16);
            switch (kind) {
            case 0: m->block(give, &t); t = b; s->block(give, &t); break;
            case 1: m->block(give, &t); t = other; m->block(give, &t); t = b; s->block(give, &t); break;
            case 2: t.at = (B *)b.at + 16; memset(b.at, 0, 16); if (n > 16) s->block(give, &t); break;
            case 3: t.at = (B *)b.at + 8; memset(b.at, 0, 16); s->block(give, &t); break;
            case 4: ((B *)b.at)[-16] ^= 1; s->block(give, &t); memcpy((B *)b.at - 16, kept, 16); break;
            case 5: ((B *)b.at)[-3] ^= 1; s->block(give, &t); memcpy((B *)b.at - 16, kept, 16); break;
            case 6: m->block(give, &t); t = b; t.heap = c ? GetProcessHeap() : heap; s->block(size, &t); break;
            case 7: m->block(give, &t); t = b; t.size = 40; s->block(again, &t); break;
            case 8: if (!c) { t.heap = GetProcessHeap(); s->block(give, &t); } break;
            case 9: t.at = 0; s->block(give, &t); t.says ^= t.at == 0; break;
            }
            says[j] = t;
            if ((kind >= 2 && kind <= 5) || kind >= 8) { t = b; m->block(give, &t); check("a block after a mistake", !t.fault); }
            if (kind != 1) { t = other; m->block(give, &t); check("the block beside it", !t.fault); }
        }
        if ((says[0].fault != says[1].fault || says[0].says != says[1].says) && failed++ < 30)
            printf("wrong: %s, %d bytes, %s: %llx %llx and not %llx %llx\n", what[kind], n, c ? "malloc" : "HeapAlloc", says[0].says, says[0].fault, says[1].says, says[1].fault);
        if (says[0].fault == 0 && (kind < 2 || kind == 4 || kind == 5) && failed++ < 30) printf("wrong: nobody found %s, %d bytes\n", what[kind], n);
    }
}
// Blocks on pages that may be read alone, whose bytes and headers are written. The runtime wants its heaps' pages as it made them, so this is only about blocks
// that a thread has in stock, the last of which comes first.
static void shut(void) {
    HANDLE more = HeapCreate(0, 0, 0);
    for (int j = 0; j < 4; j++) for (int n = 1; n < 480; n = n * 3 + 1) {
        Side *s = j & 1 ? &there : &here;
        int c = j >> 1, room = 2 * n + 40;
        Block small = { .heap = c ? GetProcessHeap() : more, .size = (size_t)n }, large = small, zero = small;
        large.size = (size_t)room; zero.flags = c ? 0 : HEAP_ZERO_MEMORY;
        // Both classes have some more.
        Block some[6];
        for (int i = 0; i < 6; i++) { some[i] = i & 1 ? small : large; s->block(c ? 4 : 0, &some[i]); }
        for (int i = 0; i < 6; i++) s->block(c ? 5 : 1, &some[i]);
        s->block(c ? 4 : 0, &small); s->block(c ? 4 : 0, &large);
        B *p = small.at, *q = large.at;
        memset(p, 7, (size_t)n); memset(q, 7, (size_t)room);
        s->block(c ? 5 : 1, &small); s->block(c ? 5 : 1, &large);
#define SHUT(at, size) protect((void *)((U)(at) & ~4095ull), ((U)(at) + (U)(size) - 1 & ~4095ull) - ((U)(at) & ~4095ull) + 4096, PAGE_READONLY)
        LONG before = opened;
        watching = 2;
        SHUT(p - 16, n + 16);
        s->block(c ? 4 : 0, &zero);
        watching = 0;
        B *r = zero.at;
        check("a block on a page that was shut", r == p && !zero.fault && (c || zeros(r, (size_t)n)) && opened > before);
        if (r != p) return;
        for (int k = 0; k < n; k++) r[k] = (B)(k + 1);
        before = opened; watching = 2;
        SHUT(r - 16, n + 16); SHUT(q - 16, room + 16);
        zero.size = (size_t)room; zero.flags = 0;
        s->block(c ? 6 : 2, &zero);
        watching = 0;
        B *t = zero.at;
        int good = t == q && !zero.fault && zero.says && opened > before;
        for (int k = 0; k < n && good; k++) good = t[k] == (B)(k + 1);
        check("another size on a page that was shut", good);
        before = opened; watching = 2;
        SHUT(t - 16, 16);
        s->block(c ? 5 : 1, &zero);
        watching = 0;
        check("giving back a block on a page that was shut", !zero.fault && opened > before);
        B *last = zero.at = 0;
        zero.size = (size_t)room;
        s->block(c ? 4 : 0, &zero); last = zero.at; s->block(c ? 5 : 1, &zero);
        check("and that it was given back", last == t);
        for (int k = 0; k < 2; k++) { B *at = k ? p : q; U first = (U)at - 16 & ~4095ull, last = (U)at + (U)(k ? n : room) - 1 & ~4095ull; protect((void *)first, last - first + 4096, PAGE_READWRITE); }
    }
    check("HeapValidate after pages were shut", HeapValidate(more, 0, 0));
    HeapDestroy(more);
}
static void heap(void) {
    // A free block that the program wrote over isn't given out any more.
    for (int j = 0; j < 4; j++) for (int part = 0; part < 16; part += 5) {
        Side *s = j & 1 ? &there : &here;
        int c = j >> 1;
        HANDLE of = c ? GetProcessHeap() : HeapCreate(0, 0, 0);
        Block b[40];
        for (int i = 0; i < 40; i++) { b[i] = (Block){ .heap = of, .size = 200 }; s->block(c ? 4 : 0, &b[i]); }
        for (int i = 0; i < 40; i++) s->block(c ? 5 : 1, &b[i]);
        s->block(c ? 4 : 0, &b[0]);
        B *over = b[0].at;
        s->block(c ? 5 : 1, &b[0]);
        over[part - 16] ^= 0x10;
        for (int i = 0; i < 40; i++) { s->block(c ? 4 : 0, &b[i]); if (b[i].fault || !b[i].at || b[i].at == over) check("a block after one that was written over", 0); else memset(b[i].at, i, 200); }
        for (int i = 0; i < 40; i++) { if (!b[i].at) continue; check("blocks of their own", *(B *)b[i].at == i && ((B *)b[i].at)[199] == i); s->block(c ? 5 : 1, &b[i]); check("giving these back", !b[i].fault); }
        over[part - 16] ^= 0x10;
    }
    HANDLE more = HeapCreate(0, 0, 0), heaps[] = { GetProcessHeap(), more, HeapCreate(HEAP_NO_SERIALIZE, 0, 0), HeapCreate(0, 0, 0), HeapCreate(0, 0x10000, 0x100000) };
    // Random calls, each by either side, with every block's size and bytes known.
    static struct { Block b; size_t size; B full; int c; } kept[300];
    for (int r = 0; r < 300000; r++) {
        int i = (int)any(300);
        Side *s = any(3) ? &here : &there;
        Block *b = &kept[i].b;
        if (!b->at) {
            kept[i].c = !any(3);
            b->heap = kept[i].c ? heaps[0] : heaps[any(5)];
            b->size = kept[i].size = any(8) ? any(140) : any(3000);
            b->flags = any(2) ? HEAP_ZERO_MEMORY : 0;
            if (!any(4)) b->flags |= any(2) ? HEAP_NO_SERIALIZE : HEAP_GENERATE_EXCEPTIONS;
            int zero = b->flags & 8;
            s->block(kept[i].c ? zero ? 7 : 4 : 0, b);
            if (kept[i].c && zero) kept[i].size = b->size ? (b->size + 7) / 8 * 8 : 0;
            if (!b->at || (U)b->at & 15 || b->fault) { check("a block", 0); b->at = 0; continue; }
            if (zero && !zeros(b->at, kept[i].size)) check("a block of zeros", 0);
        } else {
            for (size_t j = 0; j < kept[i].size; j++) if (((B *)b->at)[j] != kept[i].full) { check("what a block holds", 0); break; }
            b->flags = 0;
            s->block(3, b);
            if (b->says != kept[i].size) check("a block's size", 0);
            if (any(3)) {
                s->block(kept[i].c ? 5 : 1, b);
                if (b->fault || (!kept[i].c && !b->says)) check("giving a block back", 0);
                b->at = 0; continue;
            }
            size_t was = kept[i].size;
            b->size = kept[i].size = 1 + (any(8) ? any(140) : any(3000));
            s->block(kept[i].c ? 6 : 2, b);
            if (!b->says || b->fault) check("another size", 0);
            for (size_t j = 0; j < was && j < b->size; j++) if (((B *)b->at)[j] != kept[i].full) { check("what a block holds after that", 0); break; }
        }
        kept[i].full = (B)any(256);
        memset(b->at, kept[i].full, kept[i].size);
    }
    for (int i = 0; i < 300; i++) if (kept[i].b.at) here.block(kept[i].c ? 5 : 1, &kept[i].b);
    for (int j = 0; j < 2; j++) {
        Side *s = j ? &there : &here;
        Block b = { .size = 0 };
        s->block(6, &b); check("realloc of nothing", b.at != 0);
        b.size = 0; s->block(6, &b); check("realloc to nothing", !b.at && !b.fault);
        b.at = 0; s->block(5, &b); check("free of nothing", !b.fault);
        b.heap = more; b.size = ~0ull >> 1; b.flags = HEAP_GENERATE_EXCEPTIONS; s->block(0, &b); check("a block that is too large", b.fault != 0);
        b.flags = 0; s->block(0, &b); check("the same without an exception", !b.fault && !b.at);
        size_t huge = 1ull << 33;
        check("calloc of more than there is", !own_calloc(huge, huge) && !own_calloc(~0ull, 2));
    }
    // Each on heaps of their own, as a mistake may cost a heap some blocks.
    mistakes(HeapCreate(0, 0, 0), 0);
    mistakes(GetProcessHeap(), 1);
    // Heaps are still sound.
    for (int j = 0; j < 5; j++) if (!HeapValidate(heaps[j], 0, 0)) { printf("wrong: HeapValidate of heap %d\n", j); failed++; }
    for (int j = 1; j < 5; j++) HeapDestroy(heaps[j]);
}
static void threads(void) {
    static void *volatile slots[512];
    volatile LONG wrong = 0;
    HANDLE heap = HeapCreate(0, 0, 0), h[12];
    Work w[12];
    for (int i = 0; i < 12; i++) { w[i] = (Work){ slots, 512, 60000, (unsigned)i * 77 + 1, heap, &wrong }; h[i] = CreateThread(0, 0, i & 1 ? there.work : here.work, &w[i], 0, 0); }
    // Now and then all of them stand still.
    for (int r = 0; r < 100; r++) { int i = r % 12; if (SuspendThread(h[i]) != (DWORD)-1) { CONTEXT c = { .ContextFlags = CONTEXT_FULL }; GetThreadContext(h[i], &c); void *p = HeapAlloc(heap, 0, 64); HeapFree(heap, 0, p); ResumeThread(h[i]); } Sleep(1); }
    check("threads that end", WaitForMultipleObjects(12, h, TRUE, 60000) == WAIT_OBJECT_0);
    check("blocks that went from thread to thread", !wrong);
    for (int i = 0; i < 12; i++) CloseHandle(h[i]);
    for (int i = 0; i < 512; i++) if (slots[i]) { check("what is left", sound(slots[i])); HeapFree(i & 1 ? GetProcessHeap() : heap, 0, slots[i]); }
    // Some are ended in the middle of it, and the heap has to go on.
    for (int i = 0; i < 40; i++) { HANDLE t = CreateThread(0, 0, i & 1 ? there.forever : here.forever, heap, 0, 0); Sleep(2); TerminateThread(t, 0); WaitForSingleObject(t, INFINITE); CloseHandle(t); }
    for (int i = 0; i < 20000; i++) { void *p = HeapAlloc(heap, HEAP_ZERO_MEMORY, i & 1023), *q = HeapAlloc(heap, 0, i & 1023); if (p == q || !zeros(p, i & 1023)) { check("blocks after that", 0); break; } memset(p, 1, i & 1023); if (!HeapFree(heap, 0, p) || !HeapFree(heap, 0, q)) check("and giving them back", 0); }
    check("HeapValidate after that", HeapValidate(heap, 0, 0));
    HeapDestroy(heap);
}

// ARM64EC code has these without a way to x86-64 code: two calls of them take less than one and a half that go there.
static double ns(int what, int n) {
    static LARGE_INTEGER f; LARGE_INTEGER a, b;
    static B from[64], to[64];
    HANDLE heap = GetProcessHeap();
    size_t (*len)(const char *) = find("strlen"); void *(*copy)(void *, const void *, size_t) = find("memcpy"); double (*down)(double) = find("floor");
    volatile size_t sum = 0; volatile double real = 0;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    for (int i = 0; i < n; i++) switch (what) {
    case 0: there.nothing(); break;
    case 1: HeapFree(heap, 0, HeapAlloc(heap, 0, 64)); break;
    case 2: own_free(own_malloc(64)); break;
    case 3: sum += len("some text"); sum += len("other text"); break;
    case 4: copy(to, from, 64); copy(to, from, 40); break;
    case 5: real += down(1.5); real += down(2.5); break;
    }
    QueryPerformanceCounter(&b);
    return (double)(b.QuadPart - a.QuadPart) * 1e9 / (double)f.QuadPart / n;
}
static void speed(int tell) {
    static const char *const names[] = { "a call of the other kind of code", "HeapAlloc and HeapFree", "malloc and free", "strlen twice", "memcpy twice", "floor twice" };
    double best[6];
    for (int i = 0; i < 6; i++) best[i] = 1e9;
    for (int r = 0; r < 12; r++) for (int i = 0; i < 6; i++) { double t = ns(i, 50000); if (t < best[i]) best[i] = t; }
    for (int i = 0; i < 6; i++) {
        if (tell) printf("%s: %.1f ns\n", names[i], best[i]);
#ifdef __arm64ec__
        if (i && best[i] >= 1.5 * best[0]) { printf("wrong: %s takes %.1f ns, and %s %.1f\n", names[i], best[i], names[0], best[0]); failed++; }
#endif
    }
}
int main(int count, char **list) {
    void (*side)(Side *) = (void (*)(Side *))(void *)GetProcAddress(LoadLibraryA("cheap.dll"), "side");
    if (!side) { puts("no cheap.dll"); return 1; }
    ready(); side(&there);
    for (int j = 0; j < 2; j++) { firsts[j] = room(); seconds[j] = room(); }
    for (int i = 0; i < COUNT; i++) if (!functions[i].at) { printf("wrong: no %s\n", functions[i].name); failed++; }
    if (count > 1) { speed(1); return 0; }
    if (failed) return 1;
    void *handler = AddVectoredExceptionHandler(1, open_it);
    texts(4000);
    for (watching = 1; watching < 3; watching++) texts(300);
    watching = 0;
    check("pages that a handler opened", opened > 1000);
    shut();
    RemoveVectoredExceptionHandler(handler);
    numbers(); heap(); threads(); speed(0);
    printf(failed ? "%d wrong\n" : "the heap and the C runtime are the same for both kinds of code\n", failed);
    fflush(stdout);
    ExitProcess(failed != 0);
}
#endif
