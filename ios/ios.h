// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>
#include "include/mast-types.h"
#include "include/mast-addons.h"

// Runs a console program and waits until it ends: 0, and its exit code in *status. The container is a folder that can
// be written, and the resources are the folder that ios/build.sh makes. What the program prints goes to descriptor 1.
// Another number is an error of the system's: 12 (ENOMEM) if iOS has no room for a program's memory, 22 (EINVAL) for more
// than 57 arguments, and 16 (EBUSY) while another program runs, or if one left a thread that couldn't be stopped.
//
// Programs that this one starts run beside it, each in a library of the app's: Frameworks/libmast-copyN.dylib, with N from 1 on and
// up to 7, as ios/build.sh makes them. An app with fewer of them has that many such programs at a time, and one more isn't started.
// A registered game folder supplies D:, default arguments and the starting directory. The caller picks C:.
int mast_ios_run(const char *container, const char *resources, const char *program, int more, const char *const *arguments, int *status);
// The same launch with an explicit program directory mounted as D:. It must
// contain the executable. It overrides the registered game folder and its defaults.
int mast_ios_run_in_folder(const char *container, const char *resources, const char *program,
                           const char *folder, int more, const char *const *arguments, int *status);
// The container shared by a program's registered game folder. The SDK build
// reads folders.conf beside MAST_CONTAINERS. Query while the app's guest is idle.
// A caller frees a successful result.
mast_status mast_folder_container(const char *exe_path, mast_container **out);
mast_status mast_container_for(const char *exe_path, mast_container **out);
mast_status mast_container_open(const char *id, mast_container **out);
const char *mast_container_id(const mast_container *container);
const char *mast_container_path(const mast_container *container);
void mast_container_free(mast_container *container);
// How many of those run. They may go on when the first one has ended.
int mast_ios_others(void);
// Whether the program is translated, if iOS lets it, which it is at first: see ios/jit.h. Those that it starts are as it is.
void mast_ios_translate(int on);
// End the app's Windows programs through their normal iOS runtime cleanup,
// keeping the app process and its JIT allocation available for the library.
void mast_ios_stop_all(void);
// Opt in to the host microphone for the next session and its child programs.
// Obtain iOS recording permission in the host app before enabling it.
void mast_ios_microphone(int on);
// Known redistributable for a Windows DLL and PE machine. The caller owns no
// storage. A non-null result remains valid until this thread's next call.
const char *mast_addon_name(const char *dll, uint32_t machine);
