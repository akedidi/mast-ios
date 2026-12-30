// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// ios/build.sh puts this before host/tape.c, through which the runtime asks the system: what a program gets from there is noted,
// so that it can be given back, a descriptor may be one that the program was handed, see ios/held.c, and other processes are
// programs of this app's, see ios/processes.c. The system's own headers come first, as they have these names too.

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/attr.h>
#include <sys/event.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>
#include "ios/held.h"

#define malloc mast_ios_malloc
#define calloc mast_ios_calloc
#define realloc mast_ios_realloc
#define posix_memalign mast_ios_posix_memalign
#define free mast_ios_free
#define munmap mast_ios_munmap
#define close mast_ios_close
#define closedir mast_ios_closedir
#define dup mast_ios_dup
#define dup2 mast_ios_dup2
#define pipe mast_ios_pipe
#define socketpair mast_ios_socketpair
#define socket mast_ios_socket
#define accept mast_ios_accept
#define kqueue mast_ios_kqueue
#define openpty mast_ios_openpty
#define recvmsg mast_ios_recvmsg
#define sendmsg mast_ios_sendmsg
#define bind mast_ios_bind
#define connect mast_ios_connect
#define getsockopt mast_ios_getsockopt
#define poll mast_ios_poll
#define kevent(...) mast_ios_kevent(__VA_ARGS__)
#define mkdir mast_ios_mkdir
#define getenv mast_ios_getenv
#define posix_spawn mast_ios_spawn
#define waitpid mast_ios_waitpid
#define wait4 mast_ios_wait4
#define kill mast_ios_kill
#define getpid mast_ios_getpid

// These only have to know the descriptor.
#define read(fd, ...) read(mast_ios_real(fd), __VA_ARGS__)
#define write(fd, ...) write(mast_ios_real(fd), __VA_ARGS__)
#define pread(fd, ...) pread(mast_ios_real(fd), __VA_ARGS__)
#define pwrite(fd, ...) pwrite(mast_ios_real(fd), __VA_ARGS__)
#define lseek(fd, ...) lseek(mast_ios_real(fd), __VA_ARGS__)
#define ftruncate(fd, ...) ftruncate(mast_ios_real(fd), __VA_ARGS__)
#define fsync(fd) fsync(mast_ios_real(fd))
#define flock(fd, ...) flock(mast_ios_real(fd), __VA_ARGS__)
#define futimens(fd, ...) futimens(mast_ios_real(fd), __VA_ARGS__)
#define fchflags(fd, ...) fchflags(mast_ios_real(fd), __VA_ARGS__)
#define fchmod(fd, ...) fchmod(mast_ios_real(fd), __VA_ARGS__)
#define isatty(fd) isatty(mast_ios_real(fd))
#define fpathconf(fd, ...) fpathconf(mast_ios_real(fd), __VA_ARGS__)
#define tcgetattr(fd, ...) tcgetattr(mast_ios_real(fd), __VA_ARGS__)
#define tcsetattr(fd, ...) tcsetattr(mast_ios_real(fd), __VA_ARGS__)
#define fgetxattr(fd, ...) fgetxattr(mast_ios_real(fd), __VA_ARGS__)
#define fsetxattr(fd, ...) fsetxattr(mast_ios_real(fd), __VA_ARGS__)
#define fsetattrlist(fd, ...) fsetattrlist(mast_ios_real(fd), __VA_ARGS__)
#define fstat(fd, ...) fstat(mast_ios_real(fd), __VA_ARGS__)
#define fstatat(fd, ...) fstatat(mast_ios_real(fd), __VA_ARGS__)
#define fstatfs(fd, ...) fstatfs(mast_ios_real(fd), __VA_ARGS__)
#define mkdirat(fd, ...) mkdirat(mast_ios_real(fd), __VA_ARGS__)
#define unlinkat(fd, ...) unlinkat(mast_ios_real(fd), __VA_ARGS__)
#define fchmodat(fd, ...) fchmodat(mast_ios_real(fd), __VA_ARGS__)
#define getattrlistat(fd, ...) getattrlistat(mast_ios_real(fd), __VA_ARGS__)
#define fdopendir(fd) fdopendir(mast_ios_real(fd))
#define listen(fd, ...) listen(mast_ios_real(fd), __VA_ARGS__)
#define shutdown(fd, ...) shutdown(mast_ios_real(fd), __VA_ARGS__)
#define setsockopt(fd, ...) setsockopt(mast_ios_real(fd), __VA_ARGS__)
#define getsockname(fd, ...) getsockname(mast_ios_real(fd), __VA_ARGS__)
#define getpeername(fd, ...) getpeername(mast_ios_real(fd), __VA_ARGS__)
#define send(fd, ...) send(mast_ios_real(fd), __VA_ARGS__)
#define recv(fd, ...) recv(mast_ios_real(fd), __VA_ARGS__)
#define renameat(fd, from, other, to) renameat(mast_ios_real(fd), from, mast_ios_real(other), to)
#define linkat(fd, from, other, to, how) linkat(mast_ios_real(fd), from, mast_ios_real(other), to, how)
