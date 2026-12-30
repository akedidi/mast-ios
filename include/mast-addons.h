// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "mast-types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What a program hasn't got and Mast can't give it: a package that its maker gives out apart from Windows, or a DLL that nobody known has. */
enum {
    MAST_INSTALL_NEW = 0,        /* the installer hasn't run yet */
    MAST_INSTALL_BEGAN = 1,      /* it ran, and nobody saw its end */
    MAST_INSTALL_ENDED = 2,      /* it ended with exit_code, and the DLL still isn't there */
};
typedef struct mast_lack {
    uint32_t struct_size;        /* sizeof(mast_lack) */
    uint32_t needed;             /* 1: the program can't start without it. 0: it has the DLL's name, and may ask for it later */
    const char *dll;             /* one that is missing, in small letters */
    const char *package;         /* as mast_addon_name gives it, or NULL */
    const char *installer;       /* one in a folder beside the game, such as _Redist, that brings it, or NULL */
    uint32_t verified;           /* 1: its maker signed it, and it installs for every program. 0: that can't be checked */
    uint32_t state;              /* MAST_INSTALL_NEW, _BEGAN or _ENDED */
    int32_t exit_code;
    uint32_t fetched;            /* 1: mast_lack_fetch brought the installer, which goes with the list */
    const char *download;        /* where the package's maker gives its installer out, or NULL. Older versions end before it: see struct_size */
} mast_lack;
enum { MAST_LACKS_INSTALLABLE = 1 }; /* only what an installer beside the game brings: quick if there is none */

/* What a program lacks, with its container, which may be NULL. It runs nothing. The caller frees the list. */
mast_status mast_lacks(const char *exe_path, mast_container *container, uint32_t flags, mast_lack ***out, size_t *count);
void mast_lacks_free(mast_lack **list, size_t count);
/* Whether the person was asked about this program as it is now, or with `answer` that they were, and what they said. */
int mast_lacks_answer(const char *exe_path, mast_container *container, const char *answer);
enum { MAST_INSTALL_SHOWN = 1 }; /* with the installer's own windows, also if it can do without */
/* Runs the installer of a lack for a program, once the person has agreed, and waits for its end. One runs at a time in a container; if the
   DLL has come meanwhile, none does. `there`, which may be NULL as `exit_code` may, says whether the DLL is there now. */
mast_status mast_lack_install(const char *exe_path, mast_container *container, const mast_lack *lack, uint32_t flags, int *exit_code, int *there);
/* Downloads the installer of a lack from its maker, once the person has agreed, and waits for it. Only one that is the right package, with
   its maker's good signature, becomes the lack's `installer`, for mast_lack_install. `heard`, which may be NULL, is called on this thread
   several times a second with the bytes so far and in all, 0 if that isn't known; if it returns anything but 0, the download stops.
   MAST_NOT_FOUND: it can't be downloaded now. MAST_NOT_A_PROGRAM: what came isn't what it should be. MAST_ACCESS_DENIED: it was stopped. */
mast_status mast_lack_fetch(mast_lack *lack, int (*heard)(uint64_t done, uint64_t all, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
