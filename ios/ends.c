// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The end of an engine's library that a program used, linked into the library. On the Mac the process takes the engine's
// threads with it. Here the app goes on, and the next program can have the library only once none of them is left: see
// ios/bridges.c. It gets it as if it had just been loaded: the data is what the file has, and what the library's C++
// makes before its first call is made anew (mast_engine_begin). ios/build.sh links this file into each bridge, first.
//
// These stand before the system's functions of the same names, for this library alone. They know each thread that it
// makes and what each waits for. When the program has ended, mast_engine_end wakes them, and a thread that would wait,
// or comes back from a wait, ends there.
// The program's own threads wait in here too, for a server's answer for one, and can't be stopped in the middle of an
// engine's function (mast_ios_busy). mast_engine_leave, which comes first, wakes those, and each ends where it waited.
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <errno.h>
#include <mach-o/loader.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "engine-cleanup.h"
#ifdef MAST_IOS_END_TRACE
#include <stdio.h>
#define END_NOTE(...) fprintf(stderr, "Mast engine cleanup: " __VA_ARGS__)
#else
#define END_NOTE(...) ((void)0)
#endif

#define REAL(name) ({ static __typeof__(&name) real; if (!real) real = (__typeof__(&name))dlsym(RTLD_DEFAULT, #name); real; })

enum { FREE, ALIVE, DONE };             // and DONE is one that nobody has joined yet
enum { NOTHING, SEMAPHORE, CONDITION, ULOCK, ADDRESS, OTHER };
typedef struct {
    pthread_t thread;
    void *(*what)(void *);
    void *with;
    _Atomic int state, waits;
    void *_Atomic on;
    uint64_t how;                       // of an ULOCK its kind, of an ADDRESS its size, of an OTHER what wakes it
    int let_go;                         // pthread_detach was asked for
} One;
static One all[256];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int leaving;
static _Atomic int uncounted;           // more threads than there is room for: this library stays its program's
static pthread_key_t key;
static pthread_once_t once = PTHREAD_ONCE_INIT;
// However a thread ends: the runtime ends one that calls the program as it ends (mast_ios_exit).
static void gone(void *p) { One *o = p; o->waits = NOTHING; o->state = DONE; }
static void make(void) { pthread_key_create(&key, gone); }
static One *me(void) { pthread_once(&once, make); return pthread_getspecific(key); }

static void *run(void *p) {
    One *o = p;
    pthread_once(&once, make);
    pthread_setspecific(key, o);
    return leaving ? 0 : o->what(o->with);
}
// Those that were let go and have ended give their stacks back now, as the system does for a detached thread at once.
static void reap(void) {
    for (int i = 0; i < 256; i++) if (all[i].state == DONE && all[i].let_go) { REAL(pthread_join)(all[i].thread, 0); all[i].state = FREE; }
}
int pthread_create(pthread_t *to, const pthread_attr_t *attributes, void *(*what)(void *), void *with) {
    One *o = 0;
    pthread_mutex_lock(&lock);
    reap();
    for (int i = 0; i < 256 && !o; i++) if (all[i].state == FREE) o = &all[i];
    if (!o) {
        pthread_mutex_unlock(&lock);
        uncounted = 1;
        return REAL(pthread_create)(to, attributes, what, with);
    }
    int apart = 0;
    if (attributes) pthread_attr_getdetachstate(attributes, &apart);
    apart = apart == PTHREAD_CREATE_DETACHED;
    // All of them are joined in the end, so the system isn't told.
    if (apart) pthread_attr_setdetachstate((pthread_attr_t *)attributes, PTHREAD_CREATE_JOINABLE);
    o->what = what;
    o->with = with;
    o->waits = NOTHING;
    o->let_go = apart;
    o->state = ALIVE;
    int e = REAL(pthread_create)(&o->thread, attributes, run, o);
    if (apart) pthread_attr_setdetachstate((pthread_attr_t *)attributes, PTHREAD_CREATE_DETACHED);
    if (e) o->state = FREE; else *to = o->thread;
    pthread_mutex_unlock(&lock);
    return e;
}
static One *of(pthread_t t) { for (int i = 0; i < 256; i++) if (all[i].state != FREE && pthread_equal(all[i].thread, t)) return &all[i]; return 0; }
int pthread_detach(pthread_t t) {
    pthread_mutex_lock(&lock);
    One *o = of(t);
    if (o) o->let_go = 1;
    pthread_mutex_unlock(&lock);
    return o ? 0 : REAL(pthread_detach)(t);
}
int pthread_join(pthread_t t, void **to) {
    int e = REAL(pthread_join)(t, to);
    pthread_mutex_lock(&lock);
    One *o = e ? 0 : of(t);
    if (o) o->state = FREE;
    pthread_mutex_unlock(&lock);
    return e;
}

// A thread that isn't the engine's: the program's or the system's.
typedef struct Guest { struct Guest *next; int kind; void *on; uint64_t how; } Guest;
static Guest *guests;
static void (*_Atomic stop)(void);      // ends the thread that calls it, if it is the program's

// The program has ended, and this thread goes too, unless it is the system's.
static void over(One *o) { if (o) pthread_exit(0); if (stop) stop(); }
static void begins(One *o, Guest *g, int kind, void *on, uint64_t how) {
    if (o) { o->on = on; o->how = how; o->waits = kind; return; }
    pthread_mutex_lock(&lock);
    *g = (Guest){ guests, kind, on, how };
    guests = g;
    pthread_mutex_unlock(&lock);
}
static void ends(One *o, Guest *g) {
    if (o) { o->waits = NOTHING; return; }
    pthread_mutex_lock(&lock);
    for (Guest **p = &guests; *p; p = &(*p)->next) if (*p == g) { *p = g->next; break; }
    pthread_mutex_unlock(&lock);
}
// With `lock`. It is done again and again: a thread may have been about to wait.
extern int __ulock_wait(uint32_t kind, void *address, uint64_t value, uint32_t much);
extern int __ulock_wake(uint32_t kind, void *address, uint64_t value);
extern int os_sync_wait_on_address(void *address, uint64_t value, size_t size, uint32_t flags);
extern int os_sync_wake_by_address_all(void *address, size_t size, uint32_t flags);
static void wake(int kind, void *on, uint64_t how) {
    if (kind == SEMAPHORE) dispatch_semaphore_signal((dispatch_semaphore_t)on);
    if (kind == CONDITION) pthread_cond_broadcast(on);
    if (kind == ULOCK) __ulock_wake((uint32_t)how | 0x100, on, 0);
    if (kind == ADDRESS) os_sync_wake_by_address_all(on, how, 0);
    if (kind == OTHER) ((void (*)(void *))how)(on);
}
intptr_t dispatch_semaphore_wait(dispatch_semaphore_t s, dispatch_time_t until) {
    if (until == DISPATCH_TIME_NOW) return REAL(dispatch_semaphore_wait)(s, until);
    One *o = me();
    Guest g;
    if (leaving) over(o);
    begins(o, &g, SEMAPHORE, (void *)s, 0);
    intptr_t r = REAL(dispatch_semaphore_wait)(s, until);
    ends(o, &g);
    if (leaving) over(o);
    return r;
}
// Both come back early at any time, and their callers look at the value again.
int __ulock_wait(uint32_t kind, void *address, uint64_t value, uint32_t much) {
    One *o = me();
    Guest g;
    if (leaving) over(o);
    begins(o, &g, ULOCK, address, kind & 0xFF);
    int r = REAL(__ulock_wait)(kind, address, value, much);
    int saved = errno;
    ends(o, &g);
    if (leaving) over(o);
    errno = saved;
    return r;
}
int os_sync_wait_on_address(void *address, uint64_t value, size_t size, uint32_t flags) {
    One *o = me();
    Guest g;
    if (leaving) over(o);
    begins(o, &g, ADDRESS, address, size);
    int r = REAL(os_sync_wait_on_address)(address, value, size, flags);
    int saved = errno;
    ends(o, &g);
    if (leaving) over(o);
    errno = saved;
    return r;
}
// For a wait that isn't one of these: `wake` with `on` ends it, and does no harm at another time.
void mast_engine_wait(void (*wait)(void), void (*wake)(void *), void *on) {
    One *o = me();
    Guest g;
    if (leaving) over(o);
    begins(o, &g, OTHER, on, (uint64_t)wake);
    wait();
    ends(o, &g);
    if (leaving) over(o);
}
// In parts, as only its last leave wakes it.
intptr_t dispatch_group_wait(dispatch_group_t group, dispatch_time_t until) {
    One *o = me();
    for (;;) {
        if (leaving) over(o);
        dispatch_time_t bit = dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC);
        int last = until != DISPATCH_TIME_FOREVER && until <= bit;
        intptr_t r = REAL(dispatch_group_wait)(group, last ? until : bit);
        if (!r || last) return r;
    }
}
// The caller has the mutex, and one that ends must not take it along.
#define OVER if (leaving) { pthread_mutex_unlock(m); over(o); pthread_mutex_lock(m); }
#define WAIT(call) \
    One *o = me(); \
    Guest g; \
    OVER \
    begins(o, &g, CONDITION, c, 0); \
    int r = call; \
    ends(o, &g); \
    OVER \
    return r;
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { WAIT(REAL(pthread_cond_wait)(c, m)) }
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *until) { WAIT(REAL(pthread_cond_timedwait)(c, m, until)) }
int pthread_cond_timedwait_relative_np(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *much) { WAIT(REAL(pthread_cond_timedwait_relative_np)(c, m, much)) }
int nanosleep(const struct timespec *much, struct timespec *left) {
    // In parts, as nothing wakes it.
    One *o = me();
    for (time_t s = much->tv_sec; s > 0; s--) for (int i = 0; i < 10; i++) { if (leaving) over(o); struct timespec tenth = {0, 100000000}; REAL(nanosleep)(&tenth, 0); }
    if (leaving) over(o);
    struct timespec part = {0, much->tv_nsec};
    int r = REAL(nanosleep)(&part, left);
    if (leaving) over(o);
    return r;
}

int usleep(useconds_t much) { struct timespec t = {much / 1000000, much % 1000000 * 1000}; return nanosleep(&t, 0); }
unsigned sleep(unsigned much) { struct timespec t = {much, 0}; nanosleep(&t, 0); return 0; }

// Blocks and functions on the system's threads: those that wait for their turn or run now.
static _Atomic int blocks;
void dispatch_async(dispatch_queue_t queue, dispatch_block_t block) { blocks++; REAL(dispatch_async)(queue, ^{ block(); blocks--; }); }
void dispatch_after(dispatch_time_t when, dispatch_queue_t queue, dispatch_block_t block) { blocks++; REAL(dispatch_after)(when, queue, ^{ if (!leaving) block(); blocks--; }); }
void dispatch_group_async(dispatch_group_t group, dispatch_queue_t queue, dispatch_block_t block) { blocks++; REAL(dispatch_group_async)(group, queue, ^{ block(); blocks--; }); }
void dispatch_async_f(dispatch_queue_t queue, void *with, dispatch_function_t function) { dispatch_async(queue, ^{ function(with); }); }

// Timers and the like, which call for as long as they aren't cancelled. One of the system's own queues can't be waited for,
// so those have a queue each.
typedef struct Source { struct Source *next; dispatch_source_t source; dispatch_queue_t queue; } Source;
static Source *sources;
static int is_systems(dispatch_queue_t queue) {
    static const long levels[] = { 33, 25, 21, 17, 9, 0, 2, -2, INT16_MIN };
    for (int i = 0; i < 9; i++) if (queue == dispatch_get_global_queue(levels[i], 0)) return 1;
    return !queue;
}
dispatch_source_t dispatch_source_create(dispatch_source_type_t type, uintptr_t handle, unsigned long mask, dispatch_queue_t queue) {
    int own = is_systems(queue);
    if (own) queue = dispatch_queue_create("mast.source", 0); else dispatch_retain(queue);
    dispatch_source_t made = REAL(dispatch_source_create)(type, handle, mask, queue);
    Source *s = made ? malloc(sizeof *s) : 0;
    if (!s) { dispatch_release(queue); return made; }
    dispatch_retain(made);
    pthread_mutex_lock(&lock);
    *s = (Source){ sources, made, queue };
    sources = s;
    pthread_mutex_unlock(&lock);
    return made;
}
void dispatch_source_cancel(dispatch_source_t source) {
    pthread_mutex_lock(&lock);
    Source *s = 0;
    for (Source **p = &sources; *p; p = &(*p)->next) if ((*p)->source == source) { s = *p; *p = s->next; break; }
    pthread_mutex_unlock(&lock);
    REAL(dispatch_source_cancel)(source);
    if (!s) return;
    dispatch_release(s->queue);
    dispatch_release(s->source);
    free(s);
}
static void end_sources(void) {
    pthread_mutex_lock(&lock);
    Source *s = sources;
    sources = 0;
    pthread_mutex_unlock(&lock);
    for (; s; s = s->next) {
        REAL(dispatch_source_cancel)(s->source);
        // A call that runs now ends first, and no other comes after it.
        dispatch_barrier_sync(s->queue, ^{});
    }
}

// The library as it was loaded. This file is the first that the library is linked of, so this runs before any other of it
// has made something: __data is what the file has, and the rest is zero. What Objective-C keeps in the library's data are
// its classes, which stay.
extern const struct mach_header_64 __dso_handle;
typedef void Maker(int, const char **, const char **, const char **, const void *);
static struct {
    char *data, *kept, *empty[2];
    size_t size, empties[2];
    Maker **makers;
    size_t count;
    int spent, arguments;
    const char **words, **environment, **apple;
    const void *more;
} mine __attribute__((section("__DATA,__mast_kept")));
static const struct section_64 *section(const char *name) {
    const struct load_command *c = (const void *)(&__dso_handle + 1);
    for (uint32_t i = 0; i < __dso_handle.ncmds; i++, c = (const void *)((const char *)c + c->cmdsize)) {
        const struct segment_command_64 *g = (const void *)c;
        if (c->cmd != LC_SEGMENT_64) continue;
        const struct section_64 *s = (const void *)(g + 1);
        for (uint32_t k = 0; k < g->nsects; k++) if (!strncmp(s[k].sectname, name, 16)) return &s[k];
    }
    return 0;
}
static char *place(const struct section_64 *s) {
    const struct load_command *c = (const void *)(&__dso_handle + 1);
    for (uint32_t i = 0; i < __dso_handle.ncmds; i++, c = (const void *)((const char *)c + c->cmdsize)) {
        const struct segment_command_64 *g = (const void *)c;
        if (c->cmd == LC_SEGMENT_64 && !strcmp(g->segname, "__TEXT")) return (char *)&__dso_handle + (s->addr - g->vmaddr);
    }
    return 0;
}
__attribute__((constructor)) static void first(int arguments, const char **words, const char **environment, const char **apple, const void *more) {
    if (mine.count) return;
    const struct section_64 *data = section("__data"), *bss = section("__bss"), *common = section("__common"), *makers = section("__mod_init_func");
    if (!makers) return;
    if (data) { mine.data = place(data); mine.size = data->size; mine.kept = malloc(data->size); }
    if (bss) { mine.empty[0] = place(bss); mine.empties[0] = bss->size; }
    if (common) { mine.empty[1] = place(common); mine.empties[1] = common->size; }
    mine.makers = (Maker **)place(makers);
    // Not the first of all: then something is made that can't be made again.
    if (mine.makers[0] != first || (data && !mine.kept)) return;
    if (data) memcpy(mine.kept, mine.data, mine.size);
    mine.arguments = arguments;
    mine.words = words;
    mine.environment = environment;
    mine.apple = apple;
    mine.more = more;
    mine.count = makers->size / sizeof(Maker *);
}
// Before a program's first call into it.
__attribute__((visibility("default"))) void mast_engine_begin(void) {
    if (!mine.spent) return;
    mine.spent = 0;
    if (mine.kept) memcpy(mine.data, mine.kept, mine.size);
    for (int i = 0; i < 2; i++) if (mine.empty[i]) memset(mine.empty[i], 0, mine.empties[i]);
    for (size_t i = 1; i < mine.count; i++) mine.makers[i](mine.arguments, mine.words, mine.environment, mine.apple, mine.more);
}
// The app doesn't end as a process of one program does, so nothing is to be taken down then.
int __cxa_atexit(void (*f)(void *), void *with, void *library) { return 0; }

// What else the engine made that goes on without a thread of its own: its own file says it, and lets go of it. One without
// such a file stays its program's.
__attribute__((weak)) int mast_engine_over(void) { return MAST_ENGINE_RETAINED; }
// Wakes the program's threads that wait in the engine, which `end` then ends. The caller does it until they are gone.
__attribute__((visibility("default"))) void mast_engine_leave(void (*end)(void)) {
    stop = end;
    leaving = 1;
    pthread_mutex_lock(&lock);
    for (Guest *g = guests; g; g = g->next) wake(g->kind, g->on, g->how);
    pthread_mutex_unlock(&lock);
}
// 1 once nothing of the engine runs any more. 0 if a thread doesn't end within `ms`: then its data must stay.
__attribute__((visibility("default"))) int mast_engine_end(int ms) {
    leaving = 1;
    // The last thread of the program is the one that calls this, and may wait.
    stop = 0;
    for (int left = ms / 5; ; left--) {
        int alive = 0;
        pthread_mutex_lock(&lock);
        for (int i = 0; i < 256; i++) if (all[i].state == ALIVE) {
            alive++;
            wake(all[i].waits, all[i].on, all[i].how);
        }
        if (!alive) for (int i = 0; i < 256; i++) if (all[i].state == DONE) { REAL(pthread_join)(all[i].thread, 0); all[i].state = FREE; }
        pthread_mutex_unlock(&lock);
        if (!alive) break;
        if (left <= 0) { END_NOTE("%d threads did not stop\n", alive); return 0; }
        struct timespec bit = {0, 5000000};
        REAL(nanosleep)(&bit, 0);
    }
    if (uncounted) { END_NOTE("untracked threads remain\n"); return 0; }
    int cleanup = mast_engine_over();
    if (!cleanup) { END_NOTE("the engine retained its resources\n"); return 0; }
    end_sources();
    for (int left = ms / 5; blocks; left--) {
        if (left <= 0) { END_NOTE("%d queued blocks remain\n", (int)blocks); return 0; }
        struct timespec bit = {0, 5000000};
        REAL(nanosleep)(&bit, 0);
    }
    // This engine has cleared its guest state and still owns its statics.
    // Keep the pthread key. All workers that used it have already joined.
    if (cleanup == MAST_ENGINE_KEEP_STATICS) {
        pthread_mutex_lock(&lock);
        int waiting = guests != NULL;
        pthread_mutex_unlock(&lock);
        if (waiting) { END_NOTE("guest threads are still waiting\n"); return 0; }
        leaving = 0;
        return 1;
    }
    // The next program's makes its own.
    pthread_once(&once, make);
    pthread_key_delete(key);
    if (!mine.count) { END_NOTE("initial state was not captured\n"); return 0; }
    mine.spent = 1;
    return 1;
}
