// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// C++ exceptions of side.c's, out of comparisons that functions of Windows call.
#include "quick.h"

namespace {
struct Counted { static int alive; Counted() { alive++; } ~Counted() { alive--; } };
int Counted::alive;
int calls;
int compare(const void *a, const void *b) {
    Counted here;
    if (++calls == 9) throw 1234;
    return *(const int *)a - *(const int *)b;
}
BOOL CALLBACK once(PINIT_ONCE, void *, void **) { Counted here; throw 1234; }
__attribute__((noinline)) void sorts(int from) {
    Counted here;
    int v[40], key = 7;
    for (int i = 0; i < 40; i++) v[i] = from ? i : i * 7 % 40;
    INIT_ONCE o = INIT_ONCE_STATIC_INIT;
    if (from == 0) qsort(v, 40, 4, compare);
    else if (from == 1) for (;;) bsearch(&key, v, 40, 4, compare);
    else InitOnceExecuteOnce(&o, once, nullptr, nullptr);
}
}
extern "C" int throws_through(int from) {
    int good = 0;
    for (int i = 0; i < 20; i++) {
        calls = 0;
        try { sorts(from); } catch (int n) { good += n == 1234 && Counted::alive == 0; }
    }
    return good;
}
