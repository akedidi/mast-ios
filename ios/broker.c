// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// Which programs run, each in a copy of Mast: see ios/shared.h. This is the app's alone. It has no process to ask after them, so
// it keeps what the system would: their numbers, how they ended, and who wants to hear of it.

#include "ios/shared.h"
#include "ios/bridges.h"
#include "ios/desktop.h"
#include "ios/held.h"
#include "ios/ios.h"
#include "ios/layers.h"

#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, starting = PTHREAD_MUTEX_INITIALIZER;
// A thread that waits here for a lock or has one isn't stopped: its program may end, and the lock is all programs'.
static void enter(void) { mast_ios_busy(); pthread_mutex_lock(&lock); }
static void leave(void) { pthread_mutex_unlock(&lock); mast_ios_free_to_stop(); }

static struct { MastCopy calls; int there, runs, id, parent; } copies[MAST_COPIES];
// How the programs ended that the one who started them hasn't asked after yet.
typedef struct Ended { struct Ended *next; int id, status, parent; } Ended;
static Ended *all_ended;
typedef struct Tell { struct Tell *next; int copy, id; uint32_t *flag, *word; } Tell;
static Tell *tells;

// The first one has the app's own number, and the others those after it. No number comes twice.
static int new_id(void) {
    static int next;
    if (!next) next = getpid();
    return next++;
}
static int copy_of(int id) {
    for (int i = 0; i < MAST_COPIES; i++) if (copies[i].runs && copies[i].id == id) return i;
    return -1;
}

extern uint64_t mast_mac_share_word(uint64_t what, uint64_t a, uint64_t b, uint64_t c); // host/share.c
static void tell(uint32_t *flag, uint32_t *word) {
    __atomic_store_n(flag, 1, __ATOMIC_SEQ_CST);
    mast_mac_share_word(4, (uint64_t)word, 0, 0);
}
static void tell_end(int copy, int id, uint32_t *flag, uint32_t *word) {
    enter();
    Tell *t = copy_of(id) < 0 ? 0 : malloc(sizeof *t);
    if (t) { *t = (Tell){tells, copy, id, flag, word}; tells = t; }
    else tell(flag, word); // it has ended already
    leave();
}

int mast_ios_first(int *id) {
    enter();
    int no = copies[0].runs;
    if (!no) {
        copies[0].calls = mast_ios_own;
        copies[0].there = copies[0].runs = 1;
        copies[0].id = *id = new_id();
        copies[0].parent = 0;
    }
    leave();
    return no ? EBUSY : 0;
}
// An app brings as many copies as it wants to have programs beside the first one.
static int load(int copy) {
    char path[64];
    snprintf(path, sizeof path, "@executable_path/Frameworks/libmast-copy%d.dylib", copy);
    void *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    void (*join)(const MastShared *, int, MastCopy *) = library ? (void (*)(const MastShared *, int, MastCopy *))dlsym(library, "mast_ios_join") : 0;
    if (!join) return 0;
    MastCopy calls;
    join(&mast_ios_table, copy, &calls);
    enter();
    copies[copy].calls = calls;
    copies[copy].there = 1;
    leave();
    return 1;
}
static int spawn(int parent, int *id, char *const *arguments, char *const *environment, const int *descriptors) {
    int error = EAGAIN;
    mast_ios_busy();
    pthread_mutex_lock(&starting);
    for (int i = 1; error && i < MAST_COPIES; i++) {
        enter();
        int free = !copies[i].runs;
        leave();
        if (!free || (!copies[i].there && !load(i))) continue;
        // It may ask for its number as soon as it runs.
        enter();
        copies[i].runs = 1;
        copies[i].id = *id = new_id();
        copies[i].parent = copies[parent].id;
        leave();
        error = copies[i].calls.begin(*id, arguments, environment, descriptors);
        if (error) { enter(); copies[i].runs = 0; leave(); }
    }
    pthread_mutex_unlock(&starting);
    mast_ios_free_to_stop();
    return error;
}

// The thread that waits can be stopped at any time, as it holds nothing while it sleeps. The runtime mostly calls this once the
// program has said its exit code, so it doesn't wait long.
static int wait_for(int id, int *status, int options) {
    for (;;) {
        enter();
        int runs = copy_of(id) >= 0, found = 0;
        for (Ended **p = &all_ended; *p; p = &(*p)->next) if ((*p)->id == id) {
            Ended *e = *p;
            *p = e->next;
            if (status) *status = e->status;
            found = 1;
            free(e);
            break;
        }
        leave();
        if (found) return id;
        if (!runs) { errno = ECHILD; return -1; }
        if (options & WNOHANG) return 0;
        nanosleep(&(struct timespec){0, 1000000}, 0);
    }
}
// Number 0 asks whether it runs. Any other ends it: no handler of the program's hears of one.
static int kill_it(int id, int number) {
    enter();
    int copy = copy_of(id);
    leave();
    if (copy < 0) { errno = ESRCH; return -1; }
    if (number) copies[copy].calls.end(id, number);
    return 0;
}
static int id_of(int copy) { return copies[copy].id; }

static uint64_t sockets_of(int id, int udp, MastSocketRow *rows, uint64_t most) {
    enter();
    int copy = copy_of(id);
    uint64_t count = copy >= 0 ? copies[copy].calls.sockets(udp, rows, most) : 0;
    leave();
    return count;
}

static void stopped(int copy) {
    enter();
    for (Tell **p = &tells; *p;) if ((*p)->copy == copy) { Tell *t = *p; *p = t->next; free(t); } else p = &(*p)->next;
    leave();
}
static void ended(int copy, int status) {
    enter();
    int id = copies[copy].id, parent = copies[copy].parent;
    // Those that it started have nobody any more who asks after them.
    for (Ended **p = &all_ended; *p;) if ((*p)->parent == id) { Ended *e = *p; *p = e->next; free(e); } else p = &(*p)->next;
    Ended *e = parent && copy_of(parent) >= 0 ? malloc(sizeof *e) : 0;
    if (e) { *e = (Ended){all_ended, id, status, parent}; all_ended = e; }
    copies[copy].runs = 0;
    for (Tell **p = &tells; *p;) if ((*p)->id == id) { Tell *t = *p; *p = t->next; tell(t->flag, t->word); free(t); } else p = &(*p)->next;
    leave();
}
int mast_ios_others(void) {
    int n = 0;
    enter();
    for (int i = 1; i < MAST_COPIES; i++) n += copies[i].runs;
    leave();
    return n;
}

// The app's threads call these too, which are nobody's.
const MastCopy *mast_ios_calls(int copy) {
    if (!copy) return &mast_ios_own;
    pthread_mutex_lock(&lock);
    int there = copies[copy].there;
    pthread_mutex_unlock(&lock);
    return there ? &copies[copy].calls : 0;
}
#define EACH(call) for (int i = 0; i < MAST_COPIES; i++) { const MastCopy *c = mast_ios_calls(i); if (c) call; }
void mast_ios_layers(void (*each)(void *layer, const MastLayerPlace *place)) { EACH(c->layers(each)) }
void mast_ios_refreshed(uint64_t time, int rate) { EACH(c->refreshed(time, rate)) }
void mast_ios_hear(mbi_input_kind kind, uint32_t code, uint32_t down, int32_t x, int32_t y) { EACH(c->hear(kind, code, down, x, y)) }
int mast_ios_kept(uint32_t devices) {
    int kept = 0;
    if (devices) EACH(kept |= c->kept(devices))
    return kept;
}

MastShared mast_ios_table = {.spawn = spawn, .wait = wait_for, .kill = kill_it, .id = id_of, .tell_end = tell_end, .stopped = stopped,
    .ended = ended, .code = mast_ios_code_part, .code_back = mast_ios_code_back, .reach = mast_ios_reach, .meets = mast_ios_meets,
    .engine = mast_ios_engine, .engines_leave = mast_ios_engines_leave, .engines_back = mast_ios_engines_back,
    .accepted = mast_ios_accepted, .peer = mast_ios_peer, .ui = mast_ios_ui, .sockets = sockets_of};
