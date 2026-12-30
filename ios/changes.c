// SPDX-License-Identifier: AGPL-3.0-only
// iOS has no public FSEvents service. This backend samples the visible upper /
// lower directory image on the runtime's existing notification thread (or a
// synchronous caller). It creates no additional threads or dispatch callbacks.
// Short-lived changes between samples cannot be observed; see docs/ios.md.
// Host ABI: Mast's host/changes.c and runtime/src/changes.rt. Filesystem API:
// Apple's fts(3), fcntl(2), stat(2) and POSIX clock_gettime/nanosleep.
#include "ios/changes.h"
#include "ios/held.h"
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#ifndef MAST_IOS_CHANGE_LIMIT
#define MAST_IOS_CHANGE_LIMIT 8192
#endif
#ifndef MAST_IOS_CHANGE_POLL_NS
#define MAST_IOS_CHANGE_POLL_NS 200000000
#endif
#define MOST_WATCHES 64
#define LOST 0xFF
#define P(x) ((void *)(uintptr_t)(x))
enum { WATCH = 1, WAIT, WAKE, NEXT, DROP, CLEAR, STOP };
enum { ADDED = 1, REMOVED, MODIFIED, OLD_NAME, NEW_NAME };
enum { FILE_NAME = 1, DIR_NAME = 2, ATTRIBUTES = 4, SIZE = 8,
       LAST_WRITE = 16, LAST_ACCESS = 32, CREATION = 64, SECURITY = 256 };

typedef struct {
    char *name;
    struct stat st;
    uint32_t attributes;
    int upper, used;
} Entry;
typedef struct { Entry *all; size_t count, capacity; } Image;
typedef struct Change { struct Change *next; uint32_t action; char name[]; } Change;
typedef struct Watch {
    struct Watch *next;
    uint64_t handle, ticket, sampled;
    char *root, *lower;
    int subtree, lost, failed;
    uint32_t filter;
    Image image;
    Change *first, **end;
    size_t count;
} Watch;

// Protected while busy: iOS must never terminate a guest with this mutex held.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Watch *watches;
static uint64_t next_handle = 1;
static unsigned watch_count;

static uint64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void image_free(Image *image) {
    for (size_t i = 0; i < image->count; i++) free(image->all[i].name);
    free(image->all);
    memset(image, 0, sizeof *image);
}
static int image_add(Image *image, const char *name, const struct stat *st, int upper, uint32_t attributes) {
    if (image->count == MAST_IOS_CHANGE_LIMIT) { errno = ENOSPC; return 0; }
    if (image->count == image->capacity) {
        size_t n = image->capacity ? image->capacity * 2 : 32;
        Entry *all = realloc(image->all, n * sizeof *all);
        if (!all) return 0;
        image->all = all;
        image->capacity = n;
    }
    char *copy = strdup(name);
    if (!copy) return 0;
    image->all[image->count++] = (Entry){.name = copy, .st = *st, .upper = upper, .attributes = attributes};
    return 1;
}
static int by_name(const void *a, const void *b) { return strcmp(((const Entry *)a)->name, ((const Entry *)b)->name); }
static const Entry *named(const Image *image, const char *name) {
    Entry key = {.name = (char *)name};
    return image->count ? bsearch(&key, image->all, image->count, sizeof key, by_name) : NULL;
}
static int under(const char *name, const char *folder) {
    size_t n = strlen(folder);
    return !strncmp(name, folder, n) && name[n] == '/';
}
static int hidden(const Image *upper, const Image *marks, const char *name) {
    char path[PATH_MAX];
    if (strlcpy(path, name, sizeof path) >= sizeof path) return 1;
    if (named(upper, name)) return 1;
    for (char *p = path + strlen(path);;) {
        *p = 0;
        if (named(marks, path)) return 1;
        const Entry *entry = named(upper, path);
        if (entry && !S_ISDIR(entry->st.st_mode)) return 1;
        p = strrchr(path, '/');
        if (!p) break;
    }
    return 0;
}
// Match the Windows-visible bits in runtime/src/file.rt. Reading Mast's
// attribute xattr is necessary only when UF_NODUMP marks it as present.
static uint32_t attributes(const FTSENT *entry, int upper) {
    const struct stat *st = entry->fts_statp;
    uint32_t more = 0;
    bool directory = S_ISDIR(st->st_mode);
    if (!S_ISLNK(st->st_mode) && (st->st_flags & UF_NODUMP) &&
        getxattr(entry->fts_accpath, "mast.attributes", &more, sizeof more, 0, XATTR_NOFOLLOW) != sizeof more) more = 0;
    uint32_t readonly = directory ? more & 1 : upper && !(st->st_mode & S_IWUSR);
    return (st->st_flags & UF_HIDDEN ? 2 : 0) | (more & 0x2704) | readonly;
}
static int scan(const char *root, int upper, const Watch *w, Image *image, Image *marks) {
    char *paths[] = {(char *)root, NULL};
    FTS *tree = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
    if (!tree) return 0;
    size_t prefix = strlen(root);
    size_t visited = 0;
    int ok = 1, found_root = 0;
    FTSENT *x;
    for (;;) {
        errno = 0;
        x = fts_read(tree);
        if (!x) { if (errno) ok = 0; break; }
        if (!x->fts_level) {
            if (x->fts_info == FTS_D) found_root = 1;
            else if (x->fts_info != FTS_DP) { ok = 0; break; }
            continue;
        }
        if (x->fts_info == FTS_DP) continue;
        if (++visited > MAST_IOS_CHANGE_LIMIT) { ok = 0; errno = ENOSPC; break; }
        if (x->fts_info == FTS_DNR || x->fts_info == FTS_ERR || x->fts_info == FTS_NS) { ok = 0; break; }
        if (!strncmp(x->fts_name, ".mast.", 6)) {
            if (x->fts_info == FTS_D) fts_set(tree, x, FTS_SKIP);
            continue;
        }
        const char *name = x->fts_path + prefix;
        if (*name == '/') name++;
        if (strlen(name) >= PATH_MAX) { ok = 0; errno = ENAMETOOLONG; break; }
        if (upper && !strncmp(x->fts_name, ".wh.", 4)) {
            char hidden_name[PATH_MAX];
            size_t parent = strlen(name) - strlen(x->fts_name);
            memcpy(hidden_name, name, parent);
            strlcpy(hidden_name + parent, x->fts_name + 4, sizeof hidden_name - parent);
            if (!image_add(marks, hidden_name, x->fts_statp, 1, 0)) { ok = 0; break; }
            if (x->fts_info == FTS_D) fts_set(tree, x, FTS_SKIP);
            continue;
        }
        uint32_t bits = w->filter & ATTRIBUTES ? attributes(x, upper) : 0;
        if (!image_add(image, name, x->fts_statp, upper, bits)) { ok = 0; break; }
        if (!w->subtree && x->fts_info == FTS_D) fts_set(tree, x, FTS_SKIP);
    }
    fts_close(tree);
    return ok && found_root;
}
static int snapshot(Watch *w, Image *result) {
    Image upper = {0}, lower = {0}, marks = {0};
    int ok = scan(w->root, 1, w, &upper, &marks);
    if (ok && w->lower) ok = scan(w->lower, 0, w, &lower, &marks);
    if (ok) {
        if (upper.count > 1) qsort(upper.all, upper.count, sizeof *upper.all, by_name);
        if (marks.count > 1) qsort(marks.all, marks.count, sizeof *marks.all, by_name);
        for (size_t i = 0; ok && i < upper.count; i++) {
            Entry *entry = &upper.all[i];
            ok = image_add(result, entry->name, &entry->st, 1, entry->attributes);
        }
        for (size_t i = 0; ok && i < lower.count; i++) {
            Entry *entry = &lower.all[i];
            if (!hidden(&upper, &marks, entry->name)) ok = image_add(result, entry->name, &entry->st, 0, entry->attributes);
        }
    }
    if (ok) {
        if (result->count > 1) qsort(result->all, result->count, sizeof *result->all, by_name);
    } else image_free(result);
    image_free(&upper); image_free(&lower); image_free(&marks);
    return ok;
}
static void clear(Watch *w) {
    while (w->first) { Change *c = w->first; w->first = c->next; free(c); }
    w->end = &w->first;
    w->count = 0;
}
static void lost(Watch *w) {
    clear(w);
    if (!w->lost) { w->lost = 1; w->ticket++; }
}
static void tell(Watch *w, uint32_t action, const Entry *entry, uint32_t filter) {
    if (w->lost || !(w->filter & filter)) return;
    if (w->count == MAST_IOS_CHANGE_LIMIT) { lost(w); return; }
    size_t n = strlen(entry->name) + 1;
    Change *change = malloc(sizeof *change + n);
    if (!change) { lost(w); return; }
    change->next = NULL; change->action = action;
    memcpy(change->name, entry->name, n);
    *w->end = change; w->end = &change->next;
    w->count++; w->ticket++;
}
static void tell_name(Watch *w, uint32_t action, const Entry *entry) {
    tell(w, action, entry, S_ISDIR(entry->st.st_mode) ? DIR_NAME : FILE_NAME);
}
static int identity(const Entry *a, const Entry *b) {
    return a->upper == b->upper && a->st.st_dev == b->st.st_dev && a->st.st_ino == b->st.st_ino
        && (a->st.st_mode & S_IFMT) == (b->st.st_mode & S_IFMT);
}
static bool changed_time(struct timespec a, struct timespec b) {
    return a.tv_sec != b.tv_sec || a.tv_nsec != b.tv_nsec;
}
static void tell_modified(Watch *w, const Entry *a, const Entry *b) {
    uint32_t filter = 0;
    if (a->attributes != b->attributes) filter |= ATTRIBUTES;
    if (changed_time(a->st.st_birthtimespec, b->st.st_birthtimespec)) filter |= CREATION;
    if (a->st.st_uid != b->st.st_uid || a->st.st_gid != b->st.st_gid) filter |= SECURITY;
    // Directory traversal and changes to children can update directory times.
    if (!S_ISDIR(b->st.st_mode)) {
        if (a->st.st_size != b->st.st_size) filter |= SIZE;
        if (changed_time(a->st.st_mtimespec, b->st.st_mtimespec)) filter |= LAST_WRITE;
        if (changed_time(a->st.st_atimespec, b->st.st_atimespec)) filter |= LAST_ACCESS;
    }
    tell(w, MODIFIED, b, filter);
}
static int same_parent(const char *a, const char *b) {
    const char *pa = strrchr(a, '/'), *pb = strrchr(b, '/');
    size_t na = pa ? (size_t)(pa - a) : 0, nb = pb ? (size_t)(pb - b) : 0;
    return na == nb && !memcmp(a, b, na);
}
static void difference(Watch *w, Image *fresh) {
    Image *old = &w->image;
    for (size_t i = 0; i < old->count; i++) {
        Entry *a = &old->all[i], *b = (Entry *)named(fresh, a->name);
        if (!b) continue;
        a->used = b->used = 1;
        if ((a->st.st_mode & S_IFMT) != (b->st.st_mode & S_IFMT) || (!identity(a, b) && a->upper == b->upper)) {
            tell_name(w, REMOVED, a); tell_name(w, ADDED, b);
        }
        else tell_modified(w, a, b);
    }
    // Match unambiguous renames in the same folder. Cross-folder moves are a
    // removal and an addition, as on Mast's macOS backend.
    size_t removed = 0, added = 0;
    for (size_t i = 0; i < old->count; i++) removed += !old->all[i].used;
    for (size_t i = 0; i < fresh->count; i++) added += !fresh->all[i].used;
    // Bound rename pairing for a large replacement; Windows callers already
    // handle LOST by listing the directory again.
    if (removed > 256 || added > 256) { lost(w); return; }
    for (size_t i = 0; i < old->count; i++) {
        Entry *a = &old->all[i], *match = NULL;
        if (a->used) continue;
        int ambiguous = 0;
        for (size_t j = 0; j < fresh->count; j++) {
            Entry *b = &fresh->all[j];
            if (!b->used && identity(a, b) && same_parent(a->name, b->name)) {
                if (match) { ambiguous = 1; break; }
                match = b;
            }
        }
        if (!match || ambiguous) continue;
        // Hard links must not turn arbitrary removals/additions into a rename.
        for (size_t j = 0; j < old->count; j++) if (j != i && !old->all[j].used && identity(a, &old->all[j])) ambiguous = 1;
        if (ambiguous) continue;
        a->used = match->used = 1;
        tell_name(w, OLD_NAME, a); tell_name(w, NEW_NAME, match);
        tell_modified(w, a, match);
        if (S_ISDIR(a->st.st_mode)) {
            for (size_t j = 0; j < old->count; j++) {
                Entry *child = &old->all[j];
                if (child->used || !under(child->name, a->name)) continue;
                char new_name[PATH_MAX];
                int n = snprintf(new_name, sizeof new_name, "%s%s", match->name, child->name + strlen(a->name));
                Entry *next = n >= 0 && n < (int)sizeof new_name ? (Entry *)named(fresh, new_name) : NULL;
                if (next && !next->used && identity(child, next)) {
                    child->used = next->used = 1;
                    tell_modified(w, child, next);
                }
            }
        }
    }
    for (size_t i = 0; i < old->count; i++) if (!old->all[i].used) tell_name(w, REMOVED, &old->all[i]);
    for (size_t i = 0; i < fresh->count; i++) if (!fresh->all[i].used) tell_name(w, ADDED, &fresh->all[i]);
}
static void sample(Watch *w) {
    uint64_t at = now();
    if (at - w->sampled < MAST_IOS_CHANGE_POLL_NS) return;
    w->sampled = at;
    Image fresh = {0};
    if (!snapshot(w, &fresh)) {
        image_free(&fresh);
        if (!w->failed) lost(w);
        w->failed = 1;
        return;
    }
    if (w->failed) lost(w); else difference(w, &fresh);
    image_free(&w->image);
    w->image = fresh;
    for (size_t i = 0; i < fresh.count; i++) fresh.all[i].used = 0;
    w->failed = 0;
}
static void destroy(Watch *w) {
    clear(w); image_free(&w->image);
    free(w->root); free(w->lower); free(w);
}
static char *joined(int folder, const char *path) {
    if (!path) { errno = EINVAL; return NULL; }
    int fd = openat(mast_ios_real(folder), *path ? path : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return NULL;
    char name[PATH_MAX];
    int error = fcntl(fd, F_GETPATH, name);
    close(fd);
    if (error) return NULL;
    size_t n = strlen(name);
    while (n > 1 && name[n - 1] == '/') name[--n] = 0;
    return strdup(name);
}
static Watch *begin(int folder, const char *path, int lower, const char *lower_path, uint64_t how) {
    if (watch_count == MOST_WATCHES) { errno = ENOSPC; return NULL; }
    Watch *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->end = &w->first; w->subtree = how & 1; w->filter = (uint32_t)(how >> 1);
    w->root = joined(folder, path);
    if (lower >= 0) w->lower = joined(lower, lower_path);
    if (!w->root || !snapshot(w, &w->image)) { destroy(w); return NULL; }
    w->sampled = now(); w->handle = next_handle++;
    if (!w->handle) w->handle = next_handle++;
    w->next = watches; watches = w; watch_count++;
    return w;
}
uint64_t mast_changes(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    (void)f;
    for (;;) {
        mast_ios_busy();
        pthread_mutex_lock(&lock);
        uint64_t result = 0;
        int wait = 0;
        Watch **link = &watches;
        while (*link && (*link)->handle != a) link = &(*link)->next;
        Watch *w = *link;
        if (what == WATCH) {
            w = begin((int)a, P(b), (int)c, P(d), e);
            result = w ? w->handle : 0;
        } else if (w) {
            if (what == WAIT || what == NEXT || what == CLEAR) sample(w);
            switch (what) {
                case WAIT: result = w->ticket; wait = result == b; break;
                case WAKE: result = ++w->ticket; break;
                case NEXT:
                    if (w->lost) { result = LOST; w->lost = 0; clear(w); }
                    else if (w->first) {
                        size_t n = strlen(w->first->name);
                        if (n <= c && b) memcpy(P(b), w->first->name, n);
                        result = w->first->action | (uint64_t)n << 8;
                    }
                    break;
                case DROP:
                    if (w->first) {
                        Change *change = w->first; w->first = change->next; free(change); w->count--;
                        if (!w->first) w->end = &w->first;
                    }
                    break;
                case CLEAR: result = w->first || w->lost; clear(w); w->lost = 0; break;
                case STOP: *link = w->next; watch_count--; destroy(w); break;
            }
        }
        pthread_mutex_unlock(&lock);
        mast_ios_free_to_stop();
        if (!wait) return result;
        // Stoppable outside the mutex, with no temporary image or allocation
        // live on this stack. WAKE/cancellation takes at most one interval.
        nanosleep(&(struct timespec){0, MAST_IOS_CHANGE_POLL_NS}, NULL);
    }
}
void mast_ios_forget_changes(void) {
    mast_ios_busy();
    pthread_mutex_lock(&lock);
    while (watches) { Watch *w = watches; watches = w->next; destroy(w); }
    watch_count = 0;
    pthread_mutex_unlock(&lock);
    mast_ios_free_to_stop();
}
