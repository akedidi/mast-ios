// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include "ios/cache-policy.h"
#include "cache-identity.h"
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

int mast_ios_translation_path(char *to, size_t room, unsigned bits) {
    @autoreleasepool {
        if (!to || !room) return 0;
        to[0] = 0;
        if (bits != 39 && bits != 47) return 0;
        NSURL *base = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
        if (!base) return 0;
        NSString *name = [NSString stringWithFormat:@"Mast/Translations/ios-%s-%u", MAST_IOS_CACHE_IDENTITY, bits];
        NSURL *directory = [base URLByAppendingPathComponent:name isDirectory:YES];
        // Never redirect this executable cache through an existing symlink.
        NSURL *walk = base;
        for (NSString *part in name.pathComponents) {
            walk = [walk URLByAppendingPathComponent:part isDirectory:YES];
            struct stat st;
            if (lstat(walk.fileSystemRepresentation, &st)) {
                if (mkdir(walk.fileSystemRepresentation, 0700) && errno != EEXIST) return 0;
                if (lstat(walk.fileSystemRepresentation, &st)) return 0;
            }
            if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode) || st.st_uid != getuid()) return 0;
        }
        [directory setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
        const char *path = directory.fileSystemRepresentation;
        if (!path || strlen(path) + 1 > room) return 0;
        memcpy(to, path, strlen(path) + 1);
        return 1;
    }
}
