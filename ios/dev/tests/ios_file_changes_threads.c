// SPDX-License-Identifier: AGPL-3.0-only
// Use Mast's real SIGUSR2 thread stopping, without a Windows guest or engine.
#include "ios/changes.h"
#include "ios/held.h"
#include "ios/shared.h"
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static void no_engines(int copy, void (*end)(void)) { (void)copy; (void)end; }
MastShared mast_ios_table = {.engines_leave = no_engines};
const MastShared *mast_ios_shared = &mast_ios_table;
int mast_ios_copy;
void mast_thread_level(uint64_t level) { (void)level; }
int mast_ios_real(int fd) { return fd; }

static int folder;
static atomic_int waiting, done;
static uint64_t handle;
static void *worker(void *unused) {
    (void)unused;
    atomic_store(&waiting, 1);
    mast_changes(2, handle, 0, 0, 0, 0, 0);
    assert(!"WAIT should end through the real guest-thread stop");
    return NULL;
}
static void *owner(void *unused) {
    (void)unused;
    handle = mast_changes(1, folder, (uintptr_t)"", UINT64_MAX, 0, 0x17F << 1, 0);
    assert(handle);
    pthread_t child;
    assert(!mast_ios_thread(&child, NULL, worker, NULL));
    while (!atomic_load(&waiting)) nanosleep(&(struct timespec){0, 1000000}, NULL);
    // Move the stop through different phases of a poll and directory scan.
    unsigned delay = atomic_load(&done) % 13;
    nanosleep(&(struct timespec){0, delay * 1000000}, NULL);
    mast_ios_busy(); // same guard as ios/entry.c's mast_ios_exit
    assert(mast_ios_stop_threads());
    assert(!pthread_join(child, NULL));
    mast_ios_forget_changes();
    assert(!mast_changes(4, handle, 0, 0, 0, 0, 0));
    atomic_fetch_add(&done, 1);
    // Like mast_ios_exit, return through pthread's cleanup while still busy.
    return NULL;
}
int main(void) {
    alarm(30);
    char root[PATH_MAX];
    const char *temporary = getenv("TMPDIR");
    int n = snprintf(root, sizeof root, "%s/mast-ios-notification-threads-XXXXXX", temporary && *temporary ? temporary : "/tmp");
    assert(n > 0 && n < (int)sizeof root && mkdtemp(root));
    folder = open(root, O_RDONLY | O_DIRECTORY);
    assert(folder >= 0);
    for (int i = 0; i < 512; i++) {
        char name[32]; snprintf(name, sizeof name, "entry-%d", i);
        int fd = openat(folder, name, O_CREAT | O_WRONLY, 0600);
        assert(fd >= 0 && !close(fd));
    }
    mast_ios_threads();
    for (int i = 0; i < 30; i++) {
        atomic_store(&waiting, 0);
        pthread_t thread;
        assert(!mast_ios_thread(&thread, NULL, owner, NULL));
        assert(!pthread_join(thread, NULL));
        assert(mast_ios_no_threads(0));
        assert(atomic_load(&done) == i + 1);
    }
    for (int i = 0; i < 512; i++) {
        char name[32]; snprintf(name, sizeof name, "entry-%d", i);
        assert(!unlinkat(folder, name, 0));
    }
    assert(!close(folder) && !rmdir(root));
    puts("PASS 30 real Mast thread-stop/cleanup/relaunch cycles, 512 files, no additional host worker");
}
