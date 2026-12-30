// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What host/entry.s is on the Mac: runs one Windows program. iOS gives an app one process, so the program runs on threads of
// the app's, and its end isn't the process's: whoever started it gets its exit code. Its threads are stopped, what it held is
// given back, and the runtime's state becomes what it was before, so that the next program finds a process like a new one.
// One program runs here at a time. Those that it starts run in copies of all this, see ios/shared.h.

#include "ios.h"
#include "bridges.h"
#include "desktop.h"
#include "held.h"
#include "jit.h"
#include "layers.h"
#include "shared.h"
#include "changes.h"
#include "services.h"
#include "cache-policy.h"
#include "host/folders.h"
#include "host-api.h"
#include "host/tls.h"
#ifdef MAST_IOS_FOLDER_CATALOG
#include "include/mast.h"
#endif

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern uint64_t mast_start(uint64_t count, uint64_t arguments, uint64_t environment), mast_own_places(void), mast_runtime_lock(void), mast_runtime_unlock(void);
extern void mast_tape_start(uint64_t *arguments);
extern char **environ;

// All that the runtime can write of its own: ios/build.sh puts it into a section by itself.
extern char state_start[] __asm("section$start$__DATA$__mast"), state_end[] __asm("section$end$__DATA$__mast");
static char *state;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int running, stopping, code;
static int left;   // threads of the last program that didn't stop
static int number; // that stands for the program's process
static int killed; // the signal that ends it, if it doesn't end itself
static char **arguments, **surroundings;

// Shared by all guest audio bridges through the host executable's symbol.
static atomic_int microphone;
void mast_ios_microphone(int on) { atomic_store(&microphone, !!on); }
int mast_ios_microphone_allowed(void) { return atomic_load(&microphone); }

static void tidy(void) {
    mast_ios_native_reset();
#ifdef MAST_IOS_TLS
    mast_tls_end_all();
#endif
#ifdef MAST_IOS_CHANGES
    mast_ios_forget_changes();
#endif
    mast_ios_clear_desktop();
    mast_ios_forget_fonts();
    mast_ios_forget_hooks();
    mast_ios_shared->engines_back(mast_ios_copy);
    mast_ios_close_doors();
    mast_ios_leave_code();
    mast_ios_give_back();
    mast_ios_empty_guest();
    memcpy(state_start, state, state_end - state_start);
    arguments = surroundings = 0;
}

// The runtime ends the program: ios/build.sh gives it this for _exit. The thread has the runtime's lock.
void mast_ios_exit(int status) {
    mast_ios_busy();
    pthread_mutex_lock(&lock);
    int first = !stopping;
    if (first) { stopping = 1; code = killed ? 128 + killed : status; }
    pthread_mutex_unlock(&lock);
    if (first) {
        mast_ios_native_cancel();
        int gone = mast_ios_stop_threads();
        // Those that visit may need the runtime for their way out.
        mast_runtime_unlock();
        gone = mast_ios_clear_layers() && mast_ios_no_visitors() && gone;
        mast_runtime_lock();
        mast_ios_shared->stopped(mast_ios_copy);
        if (gone) tidy();
        pthread_mutex_lock(&lock);
        left = !gone;
        running = 0;
        pthread_cond_broadcast(&changed);
        // As waitpid says it: a signal, or the low byte of an exit code above that. mast_ios_run says it for the app's own.
        if (mast_ios_copy) mast_ios_shared->ended(mast_ios_copy, killed ? killed : (status & 255) << 8);
        pthread_mutex_unlock(&lock);
    }
    pthread_exit(0);
}

// iOS doesn't give a thread the memory ordering of x86, as host/entry.s asks for it: see ios/jit.c.
static void *guest(void *unused) {
    uint64_t given[] = {0, (uint64_t)arguments, (uint64_t)surroundings};
    while (arguments[given[0]]) given[0]++;
    mast_tape_start(given);
    // Printing and file dialogs may be used by console programs before the
    // desktop/event channel is ever started. Their session belongs to the
    // guest lifetime, rather than the first window.
    const char *network = mast_ios_getenv("MAST_NETWORK");
    mast_ios_native_call(MAST_NATIVE_START, 0, network && !strcmp(network, "off"), 0, 0, 0, 0, 0);
    mast_runtime_lock();
    mast_start(given[0], given[1], given[2]);
    mast_ios_exit(126);
    return unused;
}

// The empty folders of the system's, which don't come along when an app is signed: in the container, over the others.
static void make_folders(const char *container, const char *resources) {
    char path[2048], line[1024];
    snprintf(path, sizeof path, "%s/folders", resources);
    FILE *f = fopen(path, "r");
    if (!f) return;
    mkdir(container, 0700);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!*line) continue;
        size_t start = strlen(container) + 1;
        if (start + strlen(line) >= sizeof path) continue;
        snprintf(path, sizeof path, "%s/%s", container, line);
        for (char *p = path + start; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0700); *p = '/'; }
        mkdir(path, 0700);
    }
    fclose(f);
}

static int translating = 1;
void mast_ios_translate(int on) { translating = on; }

static const char *value(char *const *list, const char *name) {
    size_t n = strlen(name);
    for (; list && *list; list++) if (!strncmp(*list, name, n) && (*list)[n] == '=') return *list + n + 1;
    return 0;
}
#ifdef MAST_IOS_FOLDER_CATALOG
static _Thread_local unsigned host_api_depth;
mast_status mast_ios_host_begin(void) {
    mast_ios_threads();
    if (host_api_depth) { host_api_depth++; return MAST_OK; }
    pthread_mutex_lock(&lock);
    if (running || left) {
        pthread_mutex_unlock(&lock);
        return MAST_CONTAINER_IN_USE;
    }
    host_api_depth = 1;
    return MAST_OK;
}
void mast_ios_host_end(void) {
    if (!--host_api_depth) pthread_mutex_unlock(&lock);
}
int mast_ios_host_active(void) { return host_api_depth != 0; }
#endif
char *mast_ios_getenv(const char *name) {
#ifdef MAST_IOS_FOLDER_CATALOG
    if (host_api_depth) {
        char *given = getenv(name);
        if (!given && !strcmp(name, "MAST_RESOURCES")) return (char *)mast_ios_default_resources();
        return given;
    }
#endif
    return (char *)value(surroundings, name);
}
// A copy of the list that is given back with the program. It has `more` first, and none of the same names again.
static char **copied(char *const *list, char *const *more) {
    size_t n = 0, most = 1;
    for (char *const *p = list; *p; p++) most++;
    for (char *const *p = more; *p; p++) most++;
    char **to = mast_ios_calloc(most, sizeof *to);
    if (!to) return 0;
    for (int first = 1; first >= 0; first--) for (char *const *p = first ? more : list; *p; p++) {
        char name[64];
        size_t size = strcspn(*p, "=");
        if (!first && size < sizeof name) {
            memcpy(name, *p, size);
            name[size] = 0;
            if (value(more, name)) continue;
        }
        if (!(to[n] = mast_ios_malloc(strlen(*p) + 1))) return 0;
        strcpy(to[n++], *p);
    }
    return to;
}

// What has to be there before the program. 0, or an error number.
static int prepare(char *const *given, char *const *environment, const int *descriptors, char *game_folder, char *start_in) {
    // The app may ask again as soon as it has the exit code. Threads that the last program left may be gone by now.
    if (!mast_ios_no_threads(!left)) return EBUSY;
    if (left) {
        if (!mast_ios_clear_layers()) return EBUSY;
        left = 0;
        tidy();
    }
    // Without places the runtime would take the Mac's.
    if (!mast_own_places()) return ENOMEM;
    if (!state) {
        if (!(state = malloc(state_end - state_start))) return ENOMEM;
        memcpy(state, state_start, state_end - state_start);
    }
    // A program that another one started is translated if that one is, and if there is memory left for its code. Code isn't kept for a
    // program's next start: `crossing` in ios/jit.c changes it, to jumps that hold for this one alone.
    unsigned budget = !translating || value(environment, "MAST_INTERPRET") ? 0 : mast_ios_take_code();
    char size[40];
    snprintf(size, sizeof size, "MAST_CODE_CACHE=%u", budget);
    char cache[1100] = "MAST_TRANSLATIONS=/dev/null";
#ifdef MAST_IOS_LOCALE
    const char *persistent = value(environment, "MAST_IOS_PERSISTENT_CACHE");
    extern uint64_t x86_address_bits;
    if (budget && persistent && !strcmp(persistent, "1")) {
        char path[1024];
        if (mast_ios_translation_path(path, sizeof path, (unsigned)x86_address_bits)) snprintf(cache, sizeof cache, "MAST_TRANSLATIONS=%s", path);
    }
#endif
    char *extra[6] = {budget ? size : "MAST_INTERPRET=1"}, *none[] = {0};
    size_t n = 1;
    if (budget && cache[0]) extra[n++] = cache;
    if (game_folder) extra[n++] = game_folder;
    if (start_in) extra[n++] = start_in;
#ifdef MAST_IOS_FOLDER_CATALOG
    char shared[PATH_MAX + sizeof "MAST_SHARED="];
    const char *containers = value(environment, "MAST_CONTAINERS");
    const char *user_home = value(environment, "HOME");
    if (!value(environment, "MAST_SHARED")) {
        int written = containers && *containers ?
            snprintf(shared, sizeof shared, "MAST_SHARED=%s/shared", containers) :
            snprintf(shared, sizeof shared, "MAST_SHARED=%s/Library/Application Support/Mast/Containers/shared", user_home ? user_home : "");
        if (written < 0 || (size_t)written >= sizeof shared) return ENAMETOOLONG;
        extra[n] = shared;
    }
#endif
    arguments = copied(given, none);
    surroundings = copied(environment, extra);
    if (!arguments || !surroundings) { tidy(); return ENOMEM; }
    if (descriptors) mast_ios_hand(descriptors);
    return 0;
}
static int begin_guest(int id, char *const *given, char *const *environment, const int *descriptors, char *game_folder, char *start_in) {
    pthread_mutex_lock(&lock);
    int no = running;
    if (!no) running = 1;
    pthread_mutex_unlock(&lock);
    if (no) return EBUSY;
    int error = prepare(given, environment, descriptors, game_folder, start_in);
    pthread_attr_t a;
    pthread_t thread;
    pthread_attr_init(&a);
    // The runtime's frames are large, see host/entry.s.
    pthread_attr_setstacksize(&a, 0x4000000);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_mutex_lock(&lock);
    if (!error) {
        stopping = killed = 0;
        number = id;
        error = mast_ios_thread(&thread, &a, guest, 0);
        if (error) {
            // Whoever gave the descriptors still has them.
            if (descriptors) { int none[MAST_HANDED]; memset(none, 255, sizeof none); mast_ios_hand(none); }
            tidy();
        }
    }
    if (error) running = 0;
    pthread_mutex_unlock(&lock);
    pthread_attr_destroy(&a);
    return error;
}

// A thread of the program's own ends it, once it has the runtime's lock, as if the program had asked for its end.
static void *ender(void *unused) {
    mast_runtime_lock();
    mast_ios_exit(0);
    return unused;
}
static void end(int id, int signal) {
    pthread_attr_t a;
    pthread_t thread;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    mast_ios_busy();
    pthread_mutex_lock(&lock);
    if (running && !stopping && !killed && number == id && !mast_ios_thread(&thread, &a, ender, 0)) killed = signal & 127;
    pthread_mutex_unlock(&lock);
    mast_ios_free_to_stop();
    pthread_attr_destroy(&a);
}
static void hear(uint32_t kind, uint32_t code, uint32_t down, int32_t x, int32_t y) { mast_ios_own_hear(kind, code, down, x, y); }
static int begin(int id, char *const *given, char *const *environment, const int *descriptors) {
    return begin_guest(id, given, environment, descriptors, NULL, NULL);
}
const MastCopy mast_ios_own = {begin, end, mast_ios_take_event, mast_ios_own_layers, mast_ios_own_refreshed, hear, mast_ios_own_kept, mast_ios_take_native_event, mast_ios_socket_rows};

void mast_ios_stop_all(void) {
    for (int copy = MAST_COPIES - 1; copy >= 0; copy--) mast_ios_quiesce_engines(copy);
    for (int copy = MAST_COPIES - 1; copy >= 0; copy--) {
        int id = mast_ios_shared->id(copy);
        const MastCopy *calls = mast_ios_calls(copy);
        if (id > 0 && calls) calls->end(id, 15);
    }
}

#ifdef MAST_IOS_FOLDER_CATALOG
mast_status mast_folder_container(const char *exe_path, mast_container **out) {
    if (!exe_path || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    char program[PATH_MAX];
    if (!realpath(exe_path, program) || !mast_folder_find(program, NULL, 0)) return MAST_NOT_FOUND;

    return mast_container_for(program, out);
}
#endif

int mast_ios_run_in_folder(const char *container, const char *resources, const char *program, const char *folder,
                           int more, const char *const *others, int *status) {
    if (!container || !resources || !program || !status || more < 0 || more > 57 || (more && !others)) return EINVAL;
    char canonical_program[PATH_MAX], canonical_folder[PATH_MAX], game_folder[PATH_MAX + sizeof "MAST_FOLDER="] = "MAST_FOLDER=";
    char *start_in = NULL;
    const char *given[6 + MAST_FOLDER_ARGUMENTS + 57 + 1] = {"mast-host", container, resources, program, "", "-"};
    size_t next = 6;
    struct stat st;
    if (folder) {
        if (!realpath(folder, canonical_folder) || !realpath(program, canonical_program) ||
            stat(canonical_folder, &st) || !S_ISDIR(st.st_mode)) return EINVAL;
        size_t size = strlen(canonical_folder);
        if (size <= 1 || strncmp(canonical_program, canonical_folder, size) || canonical_program[size] != '/') return EINVAL;
        snprintf(game_folder, sizeof game_folder, "MAST_FOLDER=%s", canonical_folder);
        program = canonical_program;
    }
#ifdef MAST_IOS_FOLDER_CATALOG
    uint64_t options[0x10000 / sizeof(uint64_t)];
    char work[PATH_MAX + sizeof "MAST_START_IN=D:\\"];
    if (!folder && realpath(program, canonical_program)) {
        size_t length = mast_folder_find(canonical_program, options, sizeof options);
        if (length) {
            snprintf(game_folder, sizeof game_folder, "MAST_FOLDER=%.*s", (int)length, canonical_program);
            program = canonical_program;
            if (options[1] && !getenv("MAST_START_IN")) {
                snprintf(work, sizeof work, "MAST_START_IN=%s", (char *)(uintptr_t)options[1]);
                start_in = work;
            }
            for (size_t i = 2; options[i]; i++) given[next++] = (const char *)(uintptr_t)options[i];
        }
    }
#endif
    given[3] = program;
    for (int i = 0; i < more; i++) given[next++] = others[i];
    mast_ios_threads();
    int id, error = mast_ios_first(&id);
    if (error) return error;
    int report_pipe[2];
    if (pipe(report_pipe)) {
        error = errno;
        mast_ios_shared->ended(0, 0);
        return error;
    }
    fcntl(report_pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(report_pipe[1], F_SETFD, FD_CLOEXEC);
    char report[24];
    snprintf(report, sizeof report, "%d", report_pipe[1]);
    given[5] = report;
    make_folders(container, resources);
    unsetenv("MAST_INTERPRET");
    char bridges[1024];
    snprintf(bridges, sizeof bridges, "%s/bridges", resources);
    setenv("MAST_BRIDGE_FOLDER", bridges, 0);
    if (translating) mast_ios_get_jit();
    error = begin_guest(id, (char *const *)given, environ, NULL, game_folder, start_in);
    if (!error) {
        pthread_mutex_lock(&lock);
        while (running) pthread_cond_wait(&changed, &lock);
        *status = code;
        pthread_mutex_unlock(&lock);
        if (!left) mast_ios_no_threads(1);
    }
    close(report_pipe[1]);
    uint32_t reported;
    ssize_t bytes;
    do { bytes = read(report_pipe[0], &reported, sizeof reported); } while (bytes < 0 && errno == EINTR);
    if (!error && bytes == sizeof reported) *status = (int32_t)reported;
    close(report_pipe[0]);
    mast_ios_shared->ended(0, 0);
    return error;
}

int mast_ios_run(const char *container, const char *resources, const char *program, int more, const char *const *others, int *status) {
    return mast_ios_run_in_folder(container, resources, program, NULL, more, others, status);
}
