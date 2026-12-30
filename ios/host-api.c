// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#include "include/mast.h"
#include "ios/host-api.h"

extern mast_status mast_ios_core_mast_inspect(const char *, mast_image_info *);
extern int mast_ios_core_mast_is_addon(const char *);
extern mast_status mast_ios_core_mast_lacking(const char *, const char *, const char *, char **);
extern mast_status mast_ios_core_mast_container_open(const char *, mast_container **);
extern mast_status mast_ios_core_mast_container_for(const char *, mast_container **);
extern mast_status mast_ios_core_mast_check(const char *, mast_report **);

mast_status mast_inspect(const char *path, mast_image_info *info) {
    if (!path || !info) return MAST_INVALID_ARGUMENT;
    mast_status status = mast_ios_host_begin();
    if (status != MAST_OK) return status;
    status = mast_ios_core_mast_inspect(path, info);
    mast_ios_host_end();
    return status;
}

int mast_is_addon(const char *path) {
    if (!path || mast_ios_host_begin() != MAST_OK) return 0;
    int result = mast_ios_core_mast_is_addon(path);
    mast_ios_host_end();
    return result;
}

mast_status mast_lacking(const char *path, const char *place, const char *more, char **text) {
    if (!path || !text) return MAST_INVALID_ARGUMENT;
    *text = NULL;
    mast_status status = mast_ios_host_begin();
    if (status != MAST_OK) return status;
    status = mast_ios_core_mast_lacking(path, place, more, text);
    mast_ios_host_end();
    return status;
}

mast_status mast_container_open(const char *id, mast_container **out) {
    if (!id || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    mast_status status = mast_ios_host_begin();
    if (status != MAST_OK) return status;
    status = mast_ios_core_mast_container_open(id, out);
    mast_ios_host_end();
    return status;
}

mast_status mast_container_for(const char *path, mast_container **out) {
    if (!path || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    mast_status status = mast_ios_host_begin();
    if (status != MAST_OK) return status;
    status = mast_ios_core_mast_container_for(path, out);
    mast_ios_host_end();
    return status;
}

mast_status mast_check(const char *path, mast_report **out) {
    if (!path || !out) return MAST_INVALID_ARGUMENT;
    *out = NULL;
    mast_status status = mast_ios_host_begin();
    if (status != MAST_OK) return status;
    status = mast_ios_core_mast_check(path, out);
    mast_ios_host_end();
    return status;
}
