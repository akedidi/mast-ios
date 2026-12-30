// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/ios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, const char **argv) {
    if (argc != 7) return 2;
    const char *resources = argv[1], *folder = argv[2], *program = argv[3];
    mast_container *game = NULL, *inner = NULL, *other = NULL, *nested = NULL;
    mast_status game_status = mast_folder_container(program, &game);
    mast_status inner_status = mast_folder_container(argv[4], &inner);
    mast_status other_status = mast_folder_container(argv[5], &other);
    mast_status nested_status = mast_folder_container(argv[6], &nested);
    if (game_status != MAST_OK || inner_status != MAST_OK || other_status != MAST_NOT_FOUND || nested_status != MAST_OK) {
        fprintf(stderr, "FOLDER lookup status: %d %d %d %d\n", game_status, inner_status, other_status, nested_status);
        return 3;
    }
    if (strcmp(mast_container_id(game), "0123456789abcdef0123456789abcdef") ||
        strcmp(mast_container_path(game), mast_container_path(inner)) ||
        strcmp(mast_container_id(nested), "abcdef0123456789abcdef0123456789")) return 4;
    puts("FOLDER shared container, unrelated program and nested override");

    mast_ios_translate(0);
    const char *args[] = {"--caller"};
    int status = 0;
    int error = mast_ios_run(mast_container_path(game), resources, program, 1, args, &status);
    if (error || status) { fprintf(stderr, "FOLDER catalog launch: %d/%d\n", error, status); return 5; }
    args[0] = "--explicit";
    error = mast_ios_run_in_folder(mast_container_path(game), resources, program, folder, 1, args, &status);
    if (error || status) { fprintf(stderr, "FOLDER explicit launch: %d/%d\n", error, status); return 6; }
    mast_container_free(nested);
    mast_container_free(inner);
    mast_container_free(game);
    return 0;
}
