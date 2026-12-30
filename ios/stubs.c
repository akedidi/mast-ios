// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What the runtime can ask of the Mac's host and iOS has no answer to yet, such as a network. Each says no, so that a program is told of an error.

#include "ios/held.h"
#include "ios/ios.h"

#include <dlfcn.h>
#include <errno.h>
#include <ifaddrs.h>
#include <mach/mach_vm.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NO(name) uint64_t name(void) { return 0; }
#define FAILS(name) uint64_t name(void) { errno = ENOTSUP; return ~0ull; }
#ifndef MAST_IOS_TLS
NO(mast_tls)
#endif
#ifndef MAST_IOS_SIGNER
NO(mast_signer)
#endif
#ifndef MAST_IOS_CHANGES
NO(mast_changes)
#endif
#ifndef MAST_IOS_LOCALE
NO(mast_keychain_quiet) FAILS(mast_own_key)
NO(mast_locale)
#endif
NO(mast_own_code)
FAILS(mast_events_start) FAILS(mast_embed_start)
// The apps that the Mac gets for programs, and its Dock.
NO(mast_apps_update) NO(mast_apps_tell) NO(mast_app_add) NO(mast_out_of_dock)
const char *mast_host_home(const char *root) { return root; }

// ARM64 programs run as they are at their own addresses, with a register that iOS takes for itself.
NO(mast_ec_start) NO(mast_ec_helper) NO(mast_ec_put_thunk) NO(mast_ec_code) NO(mast_ec_data) NO(mast_ec_library) NO(mast_ec_breaks) NO(mast_ec_gone)
NO(mast_arm_start) FAILS(mast_arm_stop) NO(mast_arm_code) NO(mast_arm_view) NO(mast_arm_clocks) NO(mast_arm_apart)
uint64_t mast_arm_run(uint64_t thread, uint64_t unused) { return 4; } // STOP_ILLEGAL, see cpu/state.h

// host/confine.c. An app is in iOS's own sandbox, and nothing can keep a program from the network: 1 says that.
size_t mast_game_folder(const char *program) {
    const char *folder = mast_ios_getenv("MAST_FOLDER");
    size_t size = folder ? strlen(folder) : 0;
    return size > 1 && !strncmp(program, folder, size) && program[size] == '/' ? size + 1 : 0;
}
int64_t mast_confine(const char *container, const char *resources, const char *program, const char *work) {
    const char *network = mast_ios_getenv("MAST_NETWORK");
    if (network && !strcmp(network, "off")) return 1;
    return (int64_t)mast_game_folder(program) << 8;
}
NO(mast_offline)
int64_t mast_interfaces(struct ifaddrs **list) { return getifaddrs(list); }
// Whoever starts a program names its container, so its folder says nothing: each is by itself.
int64_t mast_is_loose(const char *program) { return 1; }
#ifndef MAST_IOS_FOLDER_CATALOG
NO(mast_folder_find) NO(mast_folder_fits) NO(mast_folders_tell)
mast_status mast_folder_container(const char *exe_path, mast_container **out) {
    if (!exe_path || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    return MAST_UNSUPPORTED;
}
#endif

// host/addons.m, for packages that a program lacks, and host/sockets.c's settings of the network.
NO(mast_lacks_say)
#ifndef MAST_IOS_NETWORK
uint64_t mast_network(void *to, uint64_t most, char *domain, uint64_t room) {
    if (room) memset(domain, 0, room);
    return 0;
}
#endif

// host/ui.m has these for MAST_TRACE_LATER.
volatile int mast_trace_waits;
int64_t mast_trace_held(int64_t unused) { return 0; }

// There is no screen of the Mac's kind, and none of its lists of certificates.
NO(CGMainDisplayID) NO(CGDisplayPixelsWide) NO(CGDisplayPixelsHigh)
FAILS(mast_trusted)

// The Mac's kernel gives a thread x86's memory ordering, and iOS doesn't: see ios/jit.c.
kern_return_t thread_set_x86_64_compat(uint32_t on) { return KERN_SUCCESS; }
int posix_spawnattr_set_4k_page_size_np(void *attributes) { return ENOTSUP; }

// Functions of the Mac's that Apple's headers don't offer for iOS. A program that names one that isn't there doesn't
// start, so they are looked up only when they are called. They have the system's names here, for the runtime and host/ to find them, so
// they aren't to be seen from outside, where dlsym would find them first, and they look in the system's library alone.
#define HIDDEN __attribute__((visibility("hidden")))
HIDDEN void pthread_jit_write_protect_np(int on) {}
HIDDEN kern_return_t mach_vm_deallocate(vm_map_t task, mach_vm_address_t at, mach_vm_size_t size) { return vm_deallocate(task, at, size); }
HIDDEN kern_return_t mach_vm_read_overwrite(vm_map_read_t task, mach_vm_address_t at, mach_vm_size_t size, mach_vm_address_t to, mach_vm_size_t *done) {
    vm_size_t n = 0;
    kern_return_t r = vm_read_overwrite(task, at, size, to, &n);
    *done = n;
    return r;
}
static void *systems(const char *name) {
    void *library = dlopen("/usr/lib/libSystem.B.dylib", RTLD_LAZY | RTLD_NOLOAD);
    return library ? dlsym(library, name) : 0;
}
HIDDEN int openpty(int *main, int *other, char *name, void *settings, void *size) {
    int (*real)(int *, int *, char *, void *, void *) = systems("openpty");
    if (real) return real(main, other, name, settings, size);
    errno = ENOTSUP;
    return -1;
}
HIDDEN int proc_pidinfo(int process, int what, uint64_t of, void *to, int size) {
    int (*real)(int, int, uint64_t, void *, int) = systems("proc_pidinfo");
    if (real) return real(process, what, of, to, size);
    errno = ENOTSUP;
    return 0;
}
// Each program is told what the whole app used, and nothing of another program.
HIDDEN int proc_pid_rusage(int process, int kind, void *to) {
    int (*real)(int, int, void *) = systems("proc_pid_rusage");
    if (real && process == mast_ios_getpid()) return real(getpid(), kind, to);
    errno = ENOTSUP;
    return -1;
}
