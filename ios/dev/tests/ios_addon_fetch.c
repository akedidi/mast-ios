// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/ios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int cancel_download(uint64_t done, uint64_t all, void *context) {
    int *calls = context;
    (*calls)++;
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    int valid = !strcmp(argv[1], "valid"), cancel = !strcmp(argv[1], "cancel"), calls = 0;
    mast_lack **list = calloc(1, sizeof *list);
    mast_lack *lack = list[0] = calloc(1, sizeof *lack);
    *lack = (mast_lack){
        .struct_size = sizeof *lack,
        .package = strdup("Microsoft Visual C++ 2015-2022 (x64)"),
        .download = strdup("https://aka.ms/vc14/vc_redist.x64.exe"),
    };
    mast_status status = mast_lack_fetch(lack, cancel ? cancel_download : NULL, &calls);
    mast_status expected = valid ? MAST_OK : cancel ? MAST_ACCESS_DENIED : MAST_NOT_A_PROGRAM;
    if (status != expected || (cancel && !calls)) {
        fprintf(stderr, "FETCH status=%d expected=%d cancellation callbacks=%d\n", status, expected, calls);
        return 1;
    }
    char *download = NULL;
    if (valid) {
        struct stat file;
        if (!lack->fetched || !lack->verified || !lack->installer || stat(lack->installer, &file) || (file.st_mode & 0777) != 0600) return 1;
        download = strdup(lack->installer);
    } else if (lack->installer || lack->fetched || lack->verified) return 1;
    mast_lacks_free(list, 1);
    if (download && !access(download, F_OK)) return 1;
    free(download);
    printf("PASS: fetch %s, status %d, temporary file cleanup\n", argv[1], status);
    return 0;
}
