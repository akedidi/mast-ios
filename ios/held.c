// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The descriptors, allocations and mappings that the runtime has for a program, and the signals that it asked for.
// ios/build.sh gives the runtime these functions in place of the system's, so that all of it goes when the program ends and
// the app goes on.

#include "ios/held.h"
#include "ios/shared.h"
#include "ios/host-api.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/event.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// Protect the list of owned descriptors while another guest walks it.
static pthread_mutex_t descriptors_lock = PTHREAD_MUTEX_INITIALIZER;
static void enter(void) { mast_ios_busy(); pthread_mutex_lock(&lock); }
static void leave(void) { pthread_mutex_unlock(&lock); mast_ios_free_to_stop(); }

// A process that is started finds what it is handed at the numbers that the other one chose. The app has only one table of
// descriptors, so here such a number stands for another one: handed[i] is the app's number of the program's own i, or -1 if that is
// closed. What the program opens itself has the app's number, which then is none of these.
static int handed[MAST_HANDED];
static volatile int hands; // how many of these numbers there are
void mast_ios_hand(const int *given) {
    pthread_mutex_lock(&descriptors_lock);
    int n = 0;
    for (int i = 0; i < MAST_HANDED; i++) if ((handed[i] = given[i]) >= 0) n = i + 1;
    __atomic_store_n(&hands, n, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&descriptors_lock);
}
static int is_handed(int fd) { return fd >= 0 && fd < hands; }
int mast_ios_real(int fd) { return is_handed(fd) ? handed[fd] : fd; }

// As many as host/priority.c asks the system for. One above them isn't noted and stays open.
#define MOST 65536
static uint8_t held[MOST];

static int hold(int fd) {
    if (is_handed(fd)) {
        int low = fd, flags = fcntl(low, F_GETFD);
        fd = fcntl(low, flags & FD_CLOEXEC ? F_DUPFD_CLOEXEC : F_DUPFD, hands);
        int error = errno;
        close(low);
        errno = error;
    }
    if (fd >= 0 && fd < MOST) {
        pthread_mutex_lock(&descriptors_lock);
        held[fd] = 1;
        pthread_mutex_unlock(&descriptors_lock);
    }
    return fd;
}
// A descriptor that comes from a call, which a stopped thread leaves with EINTR.
#define HOLD(call) ({ mast_ios_busy(); int fd_ = hold(call); mast_ios_free_to_stop(); fd_; })
static int both(int r, int *fds) {
    if (!r) { fds[0] = hold(fds[0]); fds[1] = hold(fds[1]); }
    return r;
}
const char *mast_ios_session_path(const char *path, char *room); // ios/processes.c
int mast_ios_open(const char *path, int flags, ...) {
    va_list rest;
    va_start(rest, flags);
    int mode = flags & O_CREAT ? va_arg(rest, int) : 0;
    va_end(rest);
    char room[PATH_MAX];
    return HOLD(open(mast_ios_session_path(path, room), flags, mode));
}
int mast_ios_mkstemp(char *path) { return HOLD(mkstemp(path)); }
int mast_ios_openat(int folder, const char *path, int flags, ...) {
    va_list rest;
    va_start(rest, flags);
    int mode = flags & O_CREAT ? va_arg(rest, int) : 0;
    va_end(rest);
    return HOLD(openat(mast_ios_real(folder), path, flags, mode));
}
int mast_ios_fcntl(int fd, int what, ...) {
    va_list rest;
    va_start(rest, what);
    void *with = va_arg(rest, void *);
    va_end(rest);
    fd = mast_ios_real(fd);
    if (what == F_DUPFD || what == F_DUPFD_CLOEXEC) return HOLD(fcntl(fd, what, with));
    return fcntl(fd, what, with);
}
int mast_ios_dup(int fd) { return HOLD(dup(mast_ios_real(fd))); }
int mast_ios_socket(int family, int kind, int protocol) { return HOLD(socket(family, kind, protocol)); }
int mast_ios_accept(int fd, struct sockaddr *from, socklen_t *size) {
    mast_ios_busy();
    int r = hold(accept(mast_ios_real(fd), from, size)), error = errno;
    if (r >= 0) mast_ios_shared->accepted(r);
    mast_ios_free_to_stop();
    errno = error;
    return r;
}
int mast_ios_kqueue(void) { return HOLD(kqueue()); }
int mast_ios_pipe(int *fds) { mast_ios_busy(); int r = both(pipe(fds), fds); mast_ios_free_to_stop(); return r; }
int mast_ios_socketpair(int family, int kind, int protocol, int *fds) {
    mast_ios_busy();
    int r = both(socketpair(family, kind, protocol, fds), fds);
    if (!r) for (int i = 0; i < 2; i++) mast_ios_shared->meets(fds[i], mast_ios_getpid());
    mast_ios_free_to_stop();
    return r;
}
extern int openpty(int *main, int *other, char *name, void *settings, void *size); // ios/stubs.c
int mast_ios_openpty(int *main, int *other, char *name, void *settings, void *size) {
    mast_ios_busy();
    int r = openpty(main, other, name, settings, size);
    if (!r) { *main = hold(*main); *other = hold(*other); }
    mast_ios_free_to_stop();
    return r;
}
// Descriptors go in a message, and come in one. These are where they are in it.
#define EACH_SENT(message, to) \
    for (struct cmsghdr *c = CMSG_FIRSTHDR(message); c; c = CMSG_NXTHDR(message, c)) \
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) \
            for (int *to = (int *)CMSG_DATA(c); (char *)(to + 1) <= (char *)c + c->cmsg_len; to++)
ssize_t mast_ios_sendmsg(int fd, const struct msghdr *message, int flags) {
    struct msghdr m = *message;
    char some[1024];
    if (m.msg_controllen > sizeof some) { errno = EMSGSIZE; return -1; }
    if (m.msg_controllen) {
        m.msg_control = memcpy(some, m.msg_control, m.msg_controllen);
        EACH_SENT(&m, one) *one = mast_ios_real(*one);
    }
    return sendmsg(mast_ios_real(fd), &m, flags);
}
ssize_t mast_ios_recvmsg(int fd, struct msghdr *message, int flags) {
    mast_ios_busy();
    ssize_t r = recvmsg(mast_ios_real(fd), message, flags);
    if (r >= 0) EACH_SENT(message, one) *one = hold(*one);
    mast_ios_free_to_stop();
    return r;
}
// One that isn't the program's, such as the app's standard output, stays open.
static int let_go(int fd) {
    if (fd < 0 || fd >= MOST) return 1;
    int owned = held[fd];
    held[fd] = 0;
    return owned;
}
int mast_ios_close(int fd) {
    mast_ios_busy();
    pthread_mutex_lock(&descriptors_lock);
    int r;
    if (is_handed(fd)) {
        int real = __atomic_exchange_n(&handed[fd], -1, __ATOMIC_RELAXED);
        r = close(real);
    } else r = let_go(fd) ? close(fd) : 0;
    pthread_mutex_unlock(&descriptors_lock);
    mast_ios_free_to_stop();
    return r;
}
// Another file for one of the program's own numbers. The app's own streams, which are for all programs, stay what they are.
int mast_ios_dup2(int fd, int to) {
    if (!is_handed(to)) return to;
    mast_ios_busy();
    pthread_mutex_lock(&descriptors_lock);
    int r = -1, error = EBADF;
    if (handed[to] >= 0) { r = dup2(mast_ios_real(fd), handed[to]); error = errno; }
    pthread_mutex_unlock(&descriptors_lock);
    mast_ios_free_to_stop();
    errno = error;
    return r < 0 ? -1 : to;
}
int mast_ios_closedir(DIR *folder) {
    mast_ios_busy();
    pthread_mutex_lock(&descriptors_lock);
    int fd = dirfd(folder);
    for (int i = 0; i < hands; i++) if (handed[i] == fd) handed[i] = -1;
    let_go(fd);
    pthread_mutex_unlock(&descriptors_lock);
    int r = closedir(folder);
    mast_ios_free_to_stop();
    return r;
}

// The broker holds the calling thread busy until this method returns. Only
// descriptors owned by this copy are visible, including inherited sockets.
uint64_t mast_ios_socket_rows(int udp, MastSocketRow *rows, uint64_t most) {
    enum { MAX_ROWS = 1024 };
    ino_t inodes[MAX_ROWS];
    uint64_t count = 0;
    if (most > MAX_ROWS) most = MAX_ROWS;
    pthread_mutex_lock(&descriptors_lock);
    for (int i = -hands; i < MOST && count < most; i++) {
        int fd = i < 0 ? handed[i + hands] : held[i] ? i : -1;
        struct stat st;
        if (fd < 0 || fstat(fd, &st) || !S_ISSOCK(st.st_mode)) continue;
        uint64_t first = 0;
        if (st.st_ino) {
            while (first < count && inodes[first] != st.st_ino) first++;
            if (first < count) continue; // Another descriptor for this socket.
        }
        if (mast_ios_socket_row(fd, udp, &rows[count])) inodes[count++] = st.st_ino;
    }
    pthread_mutex_unlock(&descriptors_lock);
    return count;
}

// These name descriptors inside of what they are given.
int mast_ios_poll(struct pollfd *all, nfds_t count, int wait) {
    if (!hands) return poll(all, count, wait);
    struct pollfd few[64], *real = count <= 64 ? few : mast_ios_malloc(count * sizeof *real);
    if (!real) return -1;
    for (nfds_t i = 0; i < count; i++) { real[i] = all[i]; real[i].fd = mast_ios_real(all[i].fd); }
    int r = poll(real, count, wait), error = errno;
    for (nfds_t i = 0; i < count; i++) all[i].revents = real[i].revents;
    if (real != few) mast_ios_free(real);
    errno = error;
    return r;
}
static int names_one(const struct kevent *e) { return e->filter == EVFILT_READ || e->filter == EVFILT_WRITE || e->filter == EVFILT_VNODE; }
int mast_ios_kevent(int queue, const struct kevent *changes, int count, struct kevent *events, int most, const struct timespec *wait) {
    if (!hands) return kevent(queue, changes, count, events, most, wait);
    struct kevent few[32], *real = count <= 32 ? few : mast_ios_malloc((size_t)count * sizeof *real);
    if (!real) return -1;
    for (int i = 0; i < count; i++) { real[i] = changes[i]; if (names_one(&real[i])) real[i].ident = (uintptr_t)mast_ios_real((int)real[i].ident); }
    int r = kevent(mast_ios_real(queue), real, count, events, most, wait), error = errno;
    for (int i = 0; i < r; i++) if (names_one(&events[i])) for (int k = 0; k < hands; k++) if (handed[k] >= 0 && (uintptr_t)handed[k] == events[i].ident) { events[i].ident = (uintptr_t)k; break; }
    if (real != few) mast_ios_free(real);
    errno = error;
    return r;
}
int mast_ios_ioctl(int fd, unsigned long what, ...) {
    va_list rest;
    va_start(rest, what);
    void *with = va_arg(rest, void *);
    va_end(rest);
    return ioctl(mast_ios_real(fd), what, with);
}

// Each allocation has this before it, and `all` is where the system has it from.
typedef struct Piece { struct Piece *next, *before; void *all; size_t size; } Piece;
static Piece pieces = {.next = &pieces, .before = &pieces};
static void *piece(size_t whole, size_t size, int zeros) {
    size_t before = whole > sizeof(Piece) ? whole : sizeof(Piece);
    void *all = 0;
    if (size > SIZE_MAX - before) { errno = ENOMEM; return 0; }
    enter();
    if (whole) { if (posix_memalign(&all, whole, before + size)) all = 0; }
    else all = zeros ? calloc(1, before + size) : malloc(before + size);
    Piece *p = 0;
    if (all) {
        p = (Piece *)((char *)all + before) - 1;
#ifdef MAST_IOS_FOLDER_CATALOG
        if (mast_ios_host_active()) {
            *p = (Piece){p, p, all, size};
            leave();
            return p + 1;
        }
#endif
        *p = (Piece){pieces.next, &pieces, all, size};
        pieces.next->before = p;
        pieces.next = p;
    }
    leave();
    return p ? p + 1 : 0;
}
void *mast_ios_malloc(size_t size) { return piece(0, size, 0); }
void *mast_ios_calloc(size_t count, size_t size) {
    size_t all;
    if (__builtin_mul_overflow(count, size, &all)) { errno = ENOMEM; return 0; }
    return piece(0, all, 1);
}
int mast_ios_posix_memalign(void **to, size_t whole, size_t size) { return (*to = piece(whole, size, 0)) ? 0 : ENOMEM; }
void mast_ios_free(void *at) {
    if (!at) return;
    Piece *p = (Piece *)at - 1;
    enter();
    p->next->before = p->before;
    p->before->next = p->next;
    free(p->all);
    leave();
}
void *mast_ios_realloc(void *at, size_t size) {
    if (!at) return mast_ios_malloc(size);
    Piece *p = (Piece *)at - 1;
    if (p->all == p) {
        if (size > SIZE_MAX - sizeof(Piece)) { errno = ENOMEM; return 0; }
        enter();
        int detached = p->next == p;
        Piece *q = realloc(p, sizeof(Piece) + size);
        if (q) {
            if (detached) q->next = q->before = q;
            else q->next->before = q->before->next = q;
            q->all = q;
            q->size = size;
        }
        leave();
        return q ? q + 1 : 0;
    }
    void *to = mast_ios_malloc(size);
    if (!to) return 0;
    memcpy(to, at, p->size < size ? p->size : size);
    mast_ios_free(at);
    return to;
}

typedef struct { uint64_t at, size; } Map;
static Map *maps;
static size_t count, room;
static void put(uint64_t at, uint64_t size) {
    if (count == room) {
        Map *more = realloc(maps, (room * 2 + 64) * sizeof *more);
        if (!more) return;
        maps = more;
        room = room * 2 + 64;
    }
    maps[count++] = (Map){at, size};
}
static uint64_t pages(uint64_t size) { return (size + 0x3FFF) & ~0x3FFFull; }
void mast_ios_keep_map(void *at, size_t size) { enter(); put((uint64_t)at, pages(size)); leave(); }
int mast_ios_munmap(void *address, size_t size) {
    uint64_t at = (uint64_t)address, end = at + pages(size);
    enter();
    int r = munmap(address, size);
    for (size_t i = 0; !r && i < count;) {
        Map m = maps[i];
        if (m.at >= end || m.at + m.size <= at) { i++; continue; }
        maps[i] = maps[--count];
        if (m.at < at) put(m.at, at - m.at);
        if (m.at + m.size > end) put(end, m.at + m.size - end);
    }
    leave();
    return r;
}

// The runtime ignores signals that it hears of in another way. How they were before the program asked. They are the app's, whose own
// program asks for the same as any that it starts.
static struct sigaction before[NSIG];
static uint32_t asked;
void *mast_ios_signal(int number, void *what) {
    if (mast_ios_copy) return 0;
    if (number > 0 && number < NSIG && !(asked >> number & 1)) { sigaction(number, 0, &before[number]); asked |= 1u << number; }
    return (void *)signal(number, (void (*)(int))what);
}

void mast_ios_give_back(void) {
    enter();
    pthread_mutex_lock(&descriptors_lock);
    for (int fd = 0; fd < MOST; fd++) if (held[fd]) { held[fd] = 0; close(fd); }
    for (int i = 0; i < hands; i++) if (handed[i] >= 0) close(handed[i]);
    hands = 0;
    pthread_mutex_unlock(&descriptors_lock);
    while (pieces.next != &pieces) { Piece *p = pieces.next; pieces.next = p->next; free(p->all); }
    pieces.before = &pieces;
    for (size_t i = 0; i < count; i++) munmap((void *)maps[i].at, maps[i].size);
    count = 0;
    for (int i = 1; i < NSIG; i++) if (asked >> i & 1) sigaction(i, &before[i], 0);
    asked = 0;
    leave();
}
