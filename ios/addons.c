// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
// Installed component lookup, matching host/addons.m without its macOS
// container/installer API. Downloads and installer approval remain unavailable.
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "host/addon-catalog.h"
#include "ios/ios.h"

#ifdef MAST_IOS_SIGNER
#include "ios/held.h"
#endif

const char *mast_addon_name(const char *dll, uint32_t machine) {
    return addon_name(dll, machine);
}

static int leaf(const char *name) {
    return name && *name && !strchr(name, '/') && !strchr(name, '\\') && strcmp(name, ".") && strcmp(name, "..");
}
static int readable(char *to, const char *folder, const char *name) {
    int size = snprintf(to, 1024, "%s/%s", folder, name);
    if (size < 0 || size >= 1024) { to[0] = 0; return 0; }
    struct stat st;
    if (!stat(to, &st) && S_ISREG(st.st_mode) && !access(to, R_OK)) return 1;
    DIR *directory = opendir(folder);
    int found = 0;
    for (struct dirent *entry; directory && (entry = readdir(directory));) {
        if (strcasecmp(entry->d_name, name)) continue;
        size = snprintf(to, 1024, "%s/%s", folder, entry->d_name);
        found = size > 0 && size < 1024 && !stat(to, &st) && S_ISREG(st.st_mode) && !access(to, R_OK);
        if (found) break;
    }
    if (directory) closedir(directory);
    return found;
}
int64_t mast_dll_at(const char *folder, const char *place, const char *dll, int64_t wide, char *to) {
    if (!to) return 0;
    to[0] = 0;
    if (!leaf(dll)) return 0;
    char where[1024];
    if (place && *place) {
        int n = snprintf(where, sizeof where, "%s/Windows/%s", place, wide ? "System32" : "SysWOW64");
        if (n > 0 && (size_t)n < sizeof where && readable(to, where, dll)) return 1;
    }
    const char *dot = strrchr(dll, '.');
    if (!dot || dot - dll <= 2 || (strncmp(dot - 2, "80", 2) && strncmp(dot - 2, "90", 2))) { to[0] = 0; return 0; }
    for (int i = 0; i < 2; i++) {
        if (i && !(place && *place)) break;
        int n = i ? snprintf(where, sizeof where, "%s/Windows/WinSxS", place) : snprintf(where, sizeof where, "%s", folder && *folder ? folder : ".");
        if (n < 0 || (size_t)n >= sizeof where) continue;
        DIR *d = opendir(where);
        const char *starts = i ? wide ? "amd64_" : "x86_" : "Microsoft.VC";
        for (struct dirent *e; d && (e = readdir(d));) {
            if (strncasecmp(e->d_name, starts, strlen(starts))) continue;
            char assembly[1024];
            n = snprintf(assembly, sizeof assembly, "%s/%s", where, e->d_name);
            if (n > 0 && (size_t)n < sizeof assembly && readable(to, assembly, dll)) { closedir(d); return 1; }
        }
        if (d) closedir(d);
    }
    to[0] = 0;
    return 0;
}

#ifdef MAST_IOS_SIGNER
int mast_verify_pe_signer(const char *path, char *name, size_t space);

int mast_signer(const char *path, char *name, size_t space) {
    if (!path || !name || !space) return 0;
    mast_ios_busy();
    int found = mast_verify_pe_signer(path, name, space);
    mast_ios_free_to_stop();
    return found;
}
#endif
