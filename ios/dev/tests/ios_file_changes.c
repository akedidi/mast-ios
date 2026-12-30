// SPDX-License-Identifier: AGPL-3.0-only
// Tests the same host backend compiled for iOS, using only disposable folders.
#include "ios/changes.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <fts.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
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
#ifndef MAST_TEST_PAUSE_NS
#define MAST_TEST_PAUSE_NS 30000000
#endif
enum { WATCH = 1, WAIT, WAKE, NEXT, DROP, CLEAR, STOP };
enum { ADDED = 1, REMOVED, MODIFIED, OLD_NAME, NEW_NAME };
static _Thread_local unsigned busy;
static _Thread_local int cancellable;
static atomic_int cancel_waiter;
void mast_ios_busy(void) { busy++; }
void mast_ios_free_to_stop(void) {
    assert(busy);
    if (!--busy && cancellable && atomic_load(&cancel_waiter)) pthread_exit((void *)99);
}
int mast_ios_real(int fd) { return fd; }

static char base[PATH_MAX];
static int upper, lower;
typedef struct { int action; char name[PATH_MAX]; } Event;
static Event events[128];
static size_t count;
static uint64_t call(int what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    uint64_t result = mast_changes(what, a, b, c, d, e, 0);
    assert(!busy);
    return result;
}
static uint64_t watch(int subtree, unsigned filter, int overlay) {
    uint64_t result = call(WATCH, upper, (uintptr_t)"", overlay ? (uint64_t)lower : UINT64_MAX, (uintptr_t)"", (uint64_t)filter << 1 | subtree);
    assert(result);
    return result;
}
static void pause_sample(void) { nanosleep(&(struct timespec){0, MAST_TEST_PAUSE_NS}, NULL); }
static void collect(uint64_t handle) {
    pause_sample();
    count = 0;
    for (;;) {
        char text[PATH_MAX] = {0};
        uint64_t value = call(NEXT, handle, (uintptr_t)text, sizeof text - 1, 0, 0);
        if (!value) break;
        assert(value != 0xFF && (value >> 8) < sizeof text && count < 128);
        text[value >> 8] = 0;
        events[count].action = value & 0xFF;
        strcpy(events[count++].name, text);
        call(DROP, handle, 0, 0, 0, 0);
    }
}
static int has(int action, const char *name) {
    for (size_t i = 0; i < count; i++) if (events[i].action == action && !strcmp(events[i].name, name)) return 1;
    return 0;
}
static void write_file(int root, const char *name, const char *text) {
    int fd = openat(root, name, O_CREAT | O_WRONLY | O_TRUNC, 0600);
    assert(fd >= 0);
    assert(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
    assert(!close(fd));
}
static void reset(void) {
    mast_ios_forget_changes();
    if (*base) {
        assert(!close(upper)); assert(!close(lower));
        char *paths[] = {base, NULL};
        FTS *tree = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
        assert(tree);
        for (FTSENT *x; (x = fts_read(tree));) {
            if (x->fts_info == FTS_DP) assert(!rmdir(x->fts_path));
            else if (x->fts_info != FTS_D) assert(!unlink(x->fts_path));
        }
        assert(!fts_close(tree));
    }
    const char *temporary = getenv("TMPDIR");
    int length = snprintf(base, sizeof base, "%s/mast-ios-changes-XXXXXX", temporary && *temporary ? temporary : "/tmp");
    assert(length > 0 && length < (int)sizeof base);
    assert(mkdtemp(base));
    int root = open(base, O_RDONLY | O_DIRECTORY);
    assert(root >= 0 && !mkdirat(root, "upper", 0700) && !mkdirat(root, "lower", 0700));
    upper = openat(root, "upper", O_RDONLY | O_DIRECTORY);
    lower = openat(root, "lower", O_RDONLY | O_DIRECTORY);
    assert(upper >= 0 && lower >= 0 && !close(root));
}
static void basic(void) {
    reset();
    assert(!call(WATCH, upper, (uintptr_t)"missing", UINT64_MAX, 0, 0x17F << 1));
    uint64_t w = watch(0, 0x17F, 0);
    write_file(upper, "café.txt", "hello"); collect(w); assert(has(ADDED, "café.txt"));
    write_file(upper, "café.txt", "changed content"); collect(w); assert(has(MODIFIED, "café.txt"));
    assert(!renameat(upper, "café.txt", upper, "renamed.txt")); collect(w);
    assert(has(OLD_NAME, "café.txt") && has(NEW_NAME, "renamed.txt"));
    assert(events[0].action == OLD_NAME && events[1].action == NEW_NAME);
    assert(!unlinkat(upper, "renamed.txt", 0)); collect(w); assert(has(REMOVED, "renamed.txt"));
    call(STOP, w, 0, 0, 0, 0);
    assert(!call(NEXT, w, 0, 0, 0, 0));
    puts("PASS create, modify, rename, remove, UTF-8 names and invalid paths");
}
static void subtree_and_filters(void) {
    reset();
    assert(!mkdirat(upper, "folder", 0700));
    uint64_t recursive = watch(1, 0x17F, 0), shallow = watch(0, 0x17F, 0), dirs = watch(1, 2, 0);
    write_file(upper, "folder/file", "one"); collect(recursive); assert(has(ADDED, "folder/file"));
    collect(shallow); assert(!count); collect(dirs); assert(!count);
    assert(!renameat(upper, "folder", upper, "moved")); collect(recursive);
    assert(has(OLD_NAME, "folder") && has(NEW_NAME, "moved"));
    assert(!has(REMOVED, "folder/file") && !has(ADDED, "moved/file"));
    assert(!mkdirat(upper, "another", 0700)); collect(dirs); assert(has(ADDED, "another"));
    write_file(upper, ".mast.private", "ignored"); collect(recursive); assert(!has(ADDED, ".mast.private"));
    puts("PASS recursion, shallow watches, filters, directory rename and private-file suppression");
}
static void metadata_filters(void) {
    reset();
    write_file(upper, "file", "a");
    assert(!mkdirat(upper, "folder", 0700));
    uint64_t attributes = watch(0, 4, 0), size = watch(0, 8, 0);
    uint64_t writes = watch(0, 16, 0), access = watch(0, 32, 0);
    assert(!fchmodat(upper, "file", 0400, 0));
    collect(attributes); assert(count == 1 && has(MODIFIED, "file"));
    collect(size); assert(!count);
    collect(writes); assert(!count);
    int folder = openat(upper, "folder", O_RDONLY | O_DIRECTORY);
    uint32_t extra = 4;
    assert(folder >= 0 && !fsetxattr(folder, "mast.attributes", &extra, sizeof extra, 0, 0));
    assert(!fchflags(folder, UF_NODUMP) && !close(folder));
    collect(attributes); assert(count == 1 && has(MODIFIED, "folder"));
    extra = 0x2000;
    folder = openat(upper, "folder", O_RDONLY | O_DIRECTORY);
    assert(folder >= 0 && !fsetxattr(folder, "mast.attributes", &extra, sizeof extra, 0, 0) && !close(folder));
    collect(attributes); assert(count == 1 && has(MODIFIED, "folder"));
    assert(!fchmodat(upper, "file", 0600, 0));
    write_file(upper, "file", "larger");
    collect(size); assert(count == 1 && has(MODIFIED, "file"));
    collect(writes); assert(count == 1 && has(MODIFIED, "file"));
    collect(access);
    assert(!utimensat(upper, "file", (struct timespec[]){{1000000000, 0}, {0, UTIME_OMIT}}, 0));
    collect(access); assert(count == 1 && has(MODIFIED, "file"));
    collect(writes); assert(!count);
    collect(size); assert(!count);
    puts("PASS independent attribute, size, write and access masks and Mast extended directory attributes");
}
static void overlay(void) {
    reset();
    write_file(lower, "shared", "system image");
    assert(!mkdirat(lower, "tree", 0700));
    write_file(lower, "tree/child", "lower");
    uint64_t w = watch(1, 0x17F, 1);
    write_file(upper, "shared", "copy up"); collect(w);
    assert(!has(ADDED, "shared") && !has(REMOVED, "shared"));
    assert(!unlinkat(upper, "shared", 0)); write_file(upper, ".wh.shared", ""); collect(w);
    assert(has(REMOVED, "shared") && !has(ADDED, ".wh.shared"));
    assert(!unlinkat(upper, ".wh.shared", 0)); collect(w); assert(has(ADDED, "shared"));
    write_file(upper, ".wh.tree", ""); collect(w);
    assert(has(REMOVED, "tree") && has(REMOVED, "tree/child"));
    write_file(upper, "shared", "another copy up"); collect(w);
    assert(!unlinkat(upper, "shared", 0) && !mkdirat(upper, "shared", 0700)); collect(w);
    assert(has(REMOVED, "shared") && has(ADDED, "shared"));
    puts("PASS lower image, copy-up, whiteout deletion/reveal, subtree masks and file/directory replacement");
}
static void symlinks(void) {
    reset();
    write_file(lower, "target", "outside the watched root");
    uint64_t w = watch(1, 0x17F, 0);
    assert(!symlinkat("../lower", upper, "link")); collect(w);
    assert(has(ADDED, "link") && !has(ADDED, "link/target"));
    write_file(lower, "target", "modified outside"); collect(w); assert(!count);
    puts("PASS no traversal through symlinks");
}
static void protocol_and_loss(void) {
    reset();
    uint64_t w = watch(0, 0x17F, 0);
    write_file(upper, "bounded-buffer", "test"); pause_sample();
    char guard[3] = {'X', 'Y', 'Z'};
    uint64_t value = call(NEXT, w, (uintptr_t)guard, 1, 0, 0);
    assert((value & 255) == ADDED && (value >> 8) == strlen("bounded-buffer"));
    assert(!memcmp(guard, "XYZ", 3));
    char name[32] = {0};
    assert(call(NEXT, w, (uintptr_t)name, sizeof name, 0, 0) == value);
    assert(!strcmp(name, "bounded-buffer"));
    assert(call(CLEAR, w, 0, 0, 0, 0) == 1 && !call(NEXT, w, 0, 0, 0, 0));
    assert(!unlinkat(upper, "bounded-buffer", 0));
    char path[PATH_MAX];
    int n = snprintf(path, sizeof path, "%s/upper", base);
    assert(n > 0 && n < (int)sizeof path && !rmdir(path));
    pause_sample(); assert(call(NEXT, w, 0, 0, 0, 0) == 0xFF);
    assert(!mkdir(path, 0700));
    pause_sample(); assert(call(NEXT, w, 0, 0, 0, 0) == 0xFF);
    assert(!call(NEXT, w, 0, 0, 0, 0));
    puts("PASS non-destructive NEXT, bounded buffers, CLEAR and lost-root/recovery signals");
}
typedef struct { uint64_t handle, ticket, result; atomic_int entered; int cancel; } Waiter;
static void *waiter(void *value) {
    Waiter *w = value;
    cancellable = w->cancel;
    atomic_store(&w->entered, 1);
    do {
        w->result = call(WAIT, w->handle, w->ticket, 0, 0, 0);
        w->ticket = w->result;
    } while (w->cancel); // a real notification worker also accepts earlier wakeups
    return NULL;
}
static void waiting_and_cleanup(void) {
    reset();
    uint64_t w = watch(1, 0x17F, 0);
    Waiter waiting = {.handle = w}; pthread_t thread;
    assert(!pthread_create(&thread, NULL, waiter, &waiting));
    while (!atomic_load(&waiting.entered)) pause_sample();
    pause_sample(); uint64_t ticket = call(WAKE, w, 0, 0, 0, 0);
    assert(!pthread_join(thread, NULL) && waiting.result == ticket);
    waiting = (Waiter){.handle = w, .ticket = ticket};
    assert(!pthread_create(&thread, NULL, waiter, &waiting));
    while (!atomic_load(&waiting.entered)) pause_sample();
    write_file(upper, "wakeup", "event");
    assert(!pthread_join(thread, NULL) && waiting.result > ticket);
    call(CLEAR, w, 0, 0, 0, 0);
    waiting = (Waiter){.handle = w, .ticket = waiting.result, .cancel = 1};
    atomic_store(&cancel_waiter, 0);
    assert(!pthread_create(&thread, NULL, waiter, &waiting));
    while (!atomic_load(&waiting.entered)) pause_sample();
    pause_sample(); atomic_store(&cancel_waiter, 1);
    void *result = NULL;
    assert(!pthread_join(thread, &result) && result == (void *)99);
    mast_ios_forget_changes();
    assert(!call(NEXT, w, 0, 0, 0, 0));
    uint64_t fresh = watch(1, 0x17F, 0); assert(fresh != w);
    write_file(upper, "new-session", "relaunch"); collect(fresh); assert(has(ADDED, "new-session"));
    puts("PASS WAIT/WAKE, event wakeup, stoppable guest simulation, slot cleanup and stale handles");
}
static void limits(void) {
    reset();
    for (unsigned i = 0; i < 64; i++) watch(0, 1, 0);
    assert(!call(WATCH, upper, (uintptr_t)"", UINT64_MAX, 0, 2));
    mast_ios_forget_changes();
#if MAST_IOS_CHANGE_LIMIT == 32
    int keep[20];
    for (int i = 0; i < 20; i++) {
        char name[32]; snprintf(name, sizeof name, "old-%d", i); write_file(upper, name, "a");
        keep[i] = openat(upper, name, O_RDONLY); assert(keep[i] >= 0);
    }
    uint64_t w = watch(1, 0x17F, 0);
    for (int i = 0; i < 20; i++) {
        char name[32]; snprintf(name, sizeof name, "old-%d", i); assert(!unlinkat(upper, name, 0));
        snprintf(name, sizeof name, "new-%d", i); write_file(upper, name, "b");
    }
    pause_sample(); assert(call(NEXT, w, 0, 0, 0, 0) == 0xFF);
    assert(!call(NEXT, w, 0, 0, 0, 0));
    for (int i = 0; i < 20; i++) assert(!close(keep[i]));
    for (int i = 20; i < 35; i++) { char name[32]; snprintf(name, sizeof name, "new-%d", i); write_file(upper, name, "overflow"); }
    pause_sample(); assert(call(NEXT, w, 0, 0, 0, 0) == 0xFF);
    assert(!call(WATCH, upper, (uintptr_t)"", UINT64_MAX, 0, 2));
    reset();
    for (int i = 0; i < 33; i++) {
        char name[32]; snprintf(name, sizeof name, ".mast.hidden-%d", i); write_file(upper, name, "ignored but bounded");
    }
    assert(!call(WATCH, upper, (uintptr_t)"", UINT64_MAX, 0, 2));
#endif
    puts("PASS watch limit and overflow paths (overflow exercised in the small-limit build)");
}
int main(void) {
    alarm(30);
    basic(); subtree_and_filters(); metadata_filters(); overlay(); symlinks(); protocol_and_loss(); waiting_and_cleanup(); limits();
    reset();
    char last[PATH_MAX]; strcpy(last, base);
    mast_ios_forget_changes(); close(upper); close(lower);
    char path[PATH_MAX]; snprintf(path, sizeof path, "%s/upper", last); assert(!rmdir(path));
    snprintf(path, sizeof path, "%s/lower", last); assert(!rmdir(path)); assert(!rmdir(last));
    puts("All iOS notification host tests passed");
}
