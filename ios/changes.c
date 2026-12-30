// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
// iOS has no public FSEvents API. Diff bounded, physical directory snapshots
// on the runtime's existing watcher thread. No extra thread outlives a guest.
#include "ios/held.h"
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { WATCH = 1, WAIT, WAKE, NEXT, DROP, CLEAR, STOP };
enum { ADDED = 1, REMOVED, MODIFIED, OLD_NAME, NEW_NAME, LOST = 255 };
#ifndef MAST_IOS_CHANGES_LIMIT
#define MAST_IOS_CHANGES_LIMIT 50000
#endif
#ifndef MAST_IOS_CHANGES_QUEUE
#define MAST_IOS_CHANGES_QUEUE 4096
#endif
typedef struct {
    char *name;
    struct stat s;
    unsigned lower, matched;
} Entry;
typedef struct { Entry *at; size_t count, room; int failed; } Snapshot;
typedef struct Change { struct Change *next; uint32_t action; char name[]; } Change;
typedef struct Watch {
    struct Watch *next;
    pthread_mutex_t lock;
    int directory, lower, subtree, lost;
    uint32_t filter;
    uint64_t ticket;
    struct timespec root_time;
    Snapshot known;
    Change *first, **end;
    size_t queued;
} Watch;
static pthread_mutex_t watches_lock = PTHREAD_MUTEX_INITIALIZER;
static Watch *watches;

static void dispose(Snapshot *s) {
    for (size_t i = 0; i < s->count; i++) free(s->at[i].name);
    free(s->at); *s = (Snapshot){0};
}
static int by_name(const void *a, const void *b) { return strcmp(((const Entry *)a)->name, ((const Entry *)b)->name); }
static void add(Snapshot *s, const char *name, const struct stat *st, unsigned lower) {
    if (s->count >= MAST_IOS_CHANGES_LIMIT) { s->failed = 1; return; }
    if (s->count == s->room) {
        size_t room = s->room ? s->room * 2 : 128;
        Entry *more = realloc(s->at, room * sizeof *more);
        if (!more) { s->failed = 1; return; }
        s->at = more; s->room = room;
    }
    char *copy = strdup(name);
    if (!copy) { s->failed = 1; return; }
    s->at[s->count++] = (Entry){copy, *st, lower, 0};
}
static int hidden(const char *path) {
    for (const char *p = path; p && *p; p = strchr(p, '/')) {
        if (*p == '/') p++;
        if (!strncmp(p, ".mast.", 6)) return 1;
    }
    return 0;
}
static void list(int fd, int subtree, unsigned lower, Snapshot *s, Snapshot *marks) {
    char root[PATH_MAX];
    if (fcntl(fd, F_GETPATH, root) < 0) { s->failed = 1; return; }
    size_t prefix = strlen(root);
    while (prefix > 1 && root[prefix - 1] == '/') root[--prefix] = 0;
    char *paths[] = {root, NULL};
    FTS *tree = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (!tree) { s->failed = 1; return; }
    FTSENT *e;
    while ((e = fts_read(tree))) {
        if (!e->fts_level || e->fts_info == FTS_DP) continue;
        if (e->fts_info == FTS_DNR || e->fts_info == FTS_ERR || e->fts_info == FTS_NS || e->fts_info == FTS_DC) { s->failed = 1; continue; }
        const char *name = e->fts_path + prefix + (prefix == 1 ? 0 : 1);
        if (hidden(name)) { if (e->fts_info == FTS_D) fts_set(tree, e, FTS_SKIP); continue; }
        const char *last = strrchr(name, '/'); last = last ? last + 1 : name;
        if (!strncmp(last, ".wh.", 4)) {
            if (!lower) {
                char gone[PATH_MAX]; size_t n = (size_t)(last - name);
                if (n + strlen(last + 4) < sizeof gone) {
                    memcpy(gone, name, n); strcpy(gone + n, last + 4);
                    add(marks, gone, e->fts_statp, 0);
                } else s->failed = 1;
            }
            if (e->fts_info == FTS_D) fts_set(tree, e, FTS_SKIP);
            continue;
        }
        add(s, name, e->fts_statp, lower);
        if ((!subtree && e->fts_info == FTS_D) || s->failed) fts_set(tree, e, FTS_SKIP);
        if (s->failed) break;
    }
    fts_close(tree);
}
static Entry *find(Snapshot *s, const char *name) {
    Entry key = {.name = (char *)name};
    return s->count ? bsearch(&key, s->at, s->count, sizeof *s->at, by_name) : NULL;
}
static Snapshot snapshot(Watch *w) {
    Snapshot upper = {0}, lower = {0}, marks = {0};
    list(w->directory, w->subtree, 0, &upper, &marks);
    if (w->lower >= 0) list(w->lower, w->subtree, 1, &lower, &marks);
    qsort(upper.at, upper.count, sizeof *upper.at, by_name);
    qsort(marks.at, marks.count, sizeof *marks.at, by_name);
    Snapshot merged = {0};
    merged.failed = upper.failed || lower.failed || marks.failed;
    for (size_t i = 0; i < lower.count; i++) {
        Entry *e = &lower.at[i]; int masked = find(&upper, e->name) != NULL;
        char name[PATH_MAX];
        if (strlcpy(name, e->name, sizeof name) >= sizeof name) { merged.failed = 1; continue; }
        for (char *slash = name; !masked;) {
            if (find(&marks, name) && !find(&upper, name)) masked = 1;
            slash = strrchr(name, '/'); if (!slash) break; *slash = 0;
        }
        if (!masked) add(&merged, e->name, &e->s, 1);
    }
    for (size_t i = 0; i < upper.count; i++) add(&merged, upper.at[i].name, &upper.at[i].s, 0);
    dispose(&upper); dispose(&lower); dispose(&marks);
    qsort(merged.at, merged.count, sizeof *merged.at, by_name);
    return merged;
}
static void clear(Watch *w) {
    while (w->first) { Change *c = w->first; w->first = c->next; free(c); }
    w->end = &w->first; w->queued = 0;
}
static void tell(Watch *w, unsigned action, const Entry *e) {
    unsigned wanted = action == MODIFIED ? 0x17c : S_ISDIR(e->s.st_mode) ? 2 : 1;
    if (!(w->filter & wanted) || w->lost) return;
    if (w->queued == MAST_IOS_CHANGES_QUEUE) { clear(w); w->lost = 1; return; }
    Change *c = malloc(sizeof *c + strlen(e->name) + 1);
    if (!c) { clear(w); w->lost = 1; return; }
    c->next = NULL; c->action = action; strcpy(c->name, e->name);
    *w->end = c; w->end = &c->next; w->queued++;
}
static int same_file(const Entry *a, const Entry *b) {
    return a->s.st_dev == b->s.st_dev && a->s.st_ino == b->s.st_ino && (a->s.st_mode & S_IFMT) == (b->s.st_mode & S_IFMT);
}
static int time_changed(struct timespec a, struct timespec b) { return a.tv_sec != b.tv_sec || a.tv_nsec != b.tv_nsec; }
static int modified(const Entry *a, const Entry *b, uint32_t filter) {
    return ((filter & 4) && (a->s.st_mode != b->s.st_mode || a->s.st_flags != b->s.st_flags))
        || ((filter & 8) && a->s.st_size != b->s.st_size)
        || ((filter & 16) && time_changed(a->s.st_mtimespec, b->s.st_mtimespec))
        || ((filter & 32) && time_changed(a->s.st_atimespec, b->s.st_atimespec))
        || ((filter & 64) && time_changed(a->s.st_birthtimespec, b->s.st_birthtimespec))
        || ((filter & 256) && (a->s.st_uid != b->s.st_uid || a->s.st_gid != b->s.st_gid || a->s.st_mode != b->s.st_mode
                              || time_changed(a->s.st_ctimespec, b->s.st_ctimespec)));
}
static int by_id(const void *a, const void *b) {
    const Entry *x = *(Entry *const *)a, *y = *(Entry *const *)b;
    if (x->s.st_dev != y->s.st_dev) return x->s.st_dev < y->s.st_dev ? -1 : 1;
    if (x->s.st_ino != y->s.st_ino) return x->s.st_ino < y->s.st_ino ? -1 : 1;
    return (x->s.st_mode & S_IFMT) < (y->s.st_mode & S_IFMT) ? -1 : (x->s.st_mode & S_IFMT) != (y->s.st_mode & S_IFMT);
}
static void scan(Watch *w) {
    Snapshot next = snapshot(w);
    if (next.failed) { dispose(&next); clear(w); w->lost = 1; w->ticket++; return; }
    Entry **gone = calloc(w->known.count + 1, sizeof *gone), **added = calloc(next.count + 1, sizeof *added);
    if (!gone || !added) { free(gone); free(added); dispose(&next); clear(w); w->lost = 1; w->ticket++; return; }
    size_t ng = 0, na = 0; int differences = 0;
    for (size_t i = 0; i < w->known.count; i++) {
        Entry *old = &w->known.at[i], *now = find(&next, old->name);
        if (!now) { gone[ng++] = old; differences = 1; }
        else if (!same_file(old, now) && !(old->lower && !now->lower)) {
            tell(w, REMOVED, old); tell(w, ADDED, now); now->matched = 1; differences = 1;
        } else {
            if (old->lower && !now->lower) differences = 1;
            if (modified(old, now, w->filter)) { tell(w, MODIFIED, now); differences = 1; }
            now->matched = 1;
        }
    }
    for (size_t i = 0; i < next.count; i++) if (!next.at[i].matched) added[na++] = &next.at[i];
    qsort(gone, ng, sizeof *gone, by_id); qsort(added, na, sizeof *added, by_id);
    size_t a = 0, b = 0;
    while (a < ng && b < na) {
        int order = by_id(&gone[a], &added[b]);
        if (!order) { tell(w, OLD_NAME, gone[a]); tell(w, NEW_NAME, added[b]); gone[a++]->matched = 1; added[b++]->matched = 1; }
        else if (order < 0) a++; else b++;
    }
    for (a = 0; a < ng; a++) if (!gone[a]->matched) tell(w, REMOVED, gone[a]);
    for (b = 0; b < na; b++) if (!added[b]->matched) { tell(w, ADDED, added[b]); differences = 1; }
    // A transient create/delete can leave only the directory timestamp. Ask
    // the guest to enumerate rather than claim that no change occurred.
    struct stat root;
    if (!fstat(w->directory, &root)) {
        if (!differences && (w->filter & 3) && time_changed(root.st_mtimespec, w->root_time)) { clear(w); w->lost = 1; }
        w->root_time = root.st_mtimespec;
    } else { clear(w); w->lost = 1; }
    if (w->first || w->lost) w->ticket++;
    free(gone); free(added); dispose(&w->known); w->known = next;
    for (size_t i = 0; i < w->known.count; i++) w->known.at[i].matched = 0;
}
static void destroy(Watch *w) {
    clear(w); dispose(&w->known); close(w->directory); if (w->lower >= 0) close(w->lower);
    pthread_mutex_destroy(&w->lock); free(w);
}
static Watch *begin(int folder, const char *path, int lower, const char *lower_path, uint64_t how) {
    Watch *w = calloc(1, sizeof *w); if (!w) return NULL;
    w->directory = w->lower = -1; w->end = &w->first;
    pthread_mutex_init(&w->lock, NULL);
    w->directory = openat(mast_ios_real(folder), path && *path ? path : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (w->directory < 0) { destroy(w); return NULL; }
    if (lower >= 0) w->lower = openat(mast_ios_real(lower), lower_path && *lower_path ? lower_path : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    w->subtree = how & 1; w->filter = (uint32_t)(how >> 1);
    w->known = snapshot(w);
    struct stat s;
    if (w->known.failed || fstat(w->directory, &s)) { destroy(w); return NULL; }
    w->root_time = s.st_mtimespec;
    pthread_mutex_lock(&watches_lock); w->next = watches; watches = w; pthread_mutex_unlock(&watches_lock);
    return w;
}
uint64_t mast_changes(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)f;
    mast_ios_busy();
    if (what == WATCH) {
        uint64_t result = (uint64_t)begin((int)a, (void *)b, (int)c, (void *)d, e);
        mast_ios_free_to_stop(); return result;
    }
    Watch *w = (void *)a;
    if (!w) { mast_ios_free_to_stop(); return 0; }
    if (what == STOP) {
        pthread_mutex_lock(&watches_lock);
        for (Watch **p = &watches; *p; p = &(*p)->next) if (*p == w) { *p = w->next; break; }
        pthread_mutex_unlock(&watches_lock); destroy(w); mast_ios_free_to_stop(); return 0;
    }
    for (;;) {
        uint64_t result = 0;
        pthread_mutex_lock(&w->lock);
        if (what == WAIT && w->ticket == b) scan(w);
        if (what == WAIT) result = w->ticket;
        else if (what == WAKE) result = ++w->ticket;
        else if (what == NEXT) {
            if (w->lost) { w->lost = 0; clear(w); result = LOST; }
            else if (w->first) { size_t n = strlen(w->first->name); if (n <= c) memcpy((void *)b, w->first->name, n); result = w->first->action | (uint64_t)n << 8; }
        } else if (what == DROP && w->first) {
            Change *old = w->first; w->first = old->next; if (!w->first) w->end = &w->first; free(old); w->queued--;
        } else if (what == CLEAR) { result = w->first || w->lost; w->lost = 0; clear(w); }
        pthread_mutex_unlock(&w->lock);
        mast_ios_free_to_stop();
        if (what != WAIT || result != b) return result;
        struct timespec delay = {0, 200000000}; nanosleep(&delay, NULL);
        mast_ios_busy();
    }
}
// Called only once all guest threads are gone. No worker belongs to this file.
void mast_ios_clear_changes(void) {
    pthread_mutex_lock(&watches_lock);
    while (watches) { Watch *w = watches; watches = w->next; destroy(w); }
    pthread_mutex_unlock(&watches_lock);
}
