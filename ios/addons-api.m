// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
#include "include/mast.h"
#include "ios/ios.h"
#include "ios/host-api.h"

extern int64_t mast_folder_fits(const char *);

const char *mast_ios_default_resources(void) {
    static char path[PATH_MAX];
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *folder = [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"MastResources"];
        if (folder.length) snprintf(path, sizeof path, "%s", folder.fileSystemRepresentation);
    });
    return path;
}

size_t mast_folder_above(const char *path, size_t size) {
    if (!path || !size || size >= PATH_MAX) return 0;
    while (size && path[size - 1] == '/') size--;
    while (size && path[size - 1] != '/') size--;
    if (size < 2) return 0;
    char folder[PATH_MAX];
    memcpy(folder, path, size - 1);
    folder[size - 1] = 0;
    return mast_folder_fits(folder) == 0 ? size : 0;
}

mast_status mast_ios_install_addon(const char *program, const mast_container *where,
                                    const char *const *arguments, int *code) {
    const char *resources = getenv("MAST_RESOURCES");
    if (!resources || !*resources) resources = mast_ios_default_resources();
    int count = 0;
    while (arguments[count]) count++;
    int error = mast_ios_run(mast_container_path(where), resources, program, count, arguments, code);
    switch (error) {
        case 0: return MAST_OK;
        case EBUSY: return MAST_CONTAINER_IN_USE;
        case EINVAL: return MAST_INVALID_ARGUMENT;
        case ENOENT: return MAST_NOT_FOUND;
        case EACCES: return MAST_ACCESS_DENIED;
        default: return MAST_SYSTEM_ERROR;
    }
}
