// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What a Windows program holds of the app's process. On the Mac all of it ends with the process; here ios/entry.c gives it
// back when the program ends.

#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/event.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/types.h>

// Between these two a thread of the program's isn't stopped, as it may have a lock of the app's or hold what isn't noted yet.
void mast_ios_busy(void);
void mast_ios_free_to_stop(void);

// Once for each copy of Mast, before any of the others here.
void mast_ios_threads(void);
// In place of pthread_create for the program's threads: ios/threads.c.
int mast_ios_thread(pthread_t *to, const pthread_attr_t *how, void *(*run)(void *), void *with);
// Stops all of the program's threads but the one that calls it, which has the runtime's lock. Whether they are gone.
int mast_ios_stop_threads(void);
// Waits until the last one is gone, or not at all.
int mast_ios_no_threads(int wait);

void mast_ios_give_back(void);   // descriptors, allocations, mappings and signals: ios/held.c
void mast_ios_empty_guest(void); // the guest's memory: ios/memory.c

// Mappings outside the guest's memory.
void mast_ios_keep_map(void *at, size_t size);
int mast_ios_munmap(void *at, size_t size);

// A program that another one started has some descriptors by numbers of its own, see ios/held.c. All of them, below MAST_HANDED:
void mast_ios_hand(const int *given);
int mast_ios_real(int fd); // the app's number of one

// The program's environment, for the runtime and the translator, which isn't the app's.
char *mast_ios_getenv(const char *name);

// The system's functions of these names, for the runtime: see ios/tape.h.
void *mast_ios_malloc(size_t size);
void *mast_ios_calloc(size_t count, size_t size);
void *mast_ios_realloc(void *at, size_t size);
int mast_ios_posix_memalign(void **to, size_t whole, size_t size);
void mast_ios_free(void *at);
void mast_ios_keep_host_allocation(void *at);
int mast_ios_open(const char *path, int flags, ...);
int mast_ios_mkstemp(char *path);
int mast_ios_openat(int folder, const char *path, int flags, ...);
int mast_ios_fcntl(int fd, int what, ...);
int mast_ios_close(int fd);
int mast_ios_closedir(DIR *folder);
int mast_ios_dup(int fd);
int mast_ios_dup2(int fd, int to);
int mast_ios_pipe(int *fds);
int mast_ios_socketpair(int family, int kind, int protocol, int *fds);
int mast_ios_socket(int family, int kind, int protocol);
int mast_ios_accept(int fd, struct sockaddr *from, socklen_t *size);
int mast_ios_kqueue(void);
int mast_ios_openpty(int *main, int *other, char *name, void *settings, void *size);
ssize_t mast_ios_sendmsg(int fd, const struct msghdr *message, int flags);
ssize_t mast_ios_recvmsg(int fd, struct msghdr *message, int flags);
int mast_ios_poll(struct pollfd *all, nfds_t count, int wait);
int mast_ios_kevent(int queue, const struct kevent *changes, int count, struct kevent *events, int most, const struct timespec *wait);
int mast_ios_ioctl(int fd, unsigned long what, ...);
// ios/processes.c
int mast_ios_mkdir(const char *path, mode_t mode);
int mast_ios_bind(int fd, const struct sockaddr *to, socklen_t size);
int mast_ios_connect(int fd, const struct sockaddr *to, socklen_t size);
int mast_ios_getsockopt(int fd, int level, int what, void *to, socklen_t *size);
int mast_ios_spawn(pid_t *id, const char *path, void *const *list, const void *attributes, char *const arguments[], char *const environment[]);
pid_t mast_ios_waitpid(pid_t id, int *status, int options);
pid_t mast_ios_wait4(pid_t id, int *status, int options, struct rusage *used);
int mast_ios_kill(pid_t id, int number);
pid_t mast_ios_getpid(void);
