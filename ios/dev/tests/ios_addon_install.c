// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/ios.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); return 1; } } while (0)

int main(int argc, char **argv) {
    CHECK(argc == 5);
    const char *program = argv[1], *resources = argv[2], *fail = argv[3], *unrelated = argv[4];
    mast_container *container = NULL;
    CHECK(mast_container_for(program, &container) == MAST_OK);
    char *path = strdup(mast_container_path(container));
    CHECK(path);
    mast_lack **list = NULL;
    size_t count = 0;
    CHECK(mast_lacks(program, container, 0, &list, &count) == MAST_OK);
    CHECK(count == 1 && !strcmp(list[0]->dll, "openal32.dll") && list[0]->needed);
    CHECK(list[0]->installer && !list[0]->verified && list[0]->state == MAST_INSTALL_NEW);
    char *installer = strdup(list[0]->installer);
    CHECK(installer);
    CHECK(mast_lacks_answer(program, container, NULL) == 0);
    CHECK(mast_lacks_answer(program, container, "install") == 1);
    CHECK(mast_lacks_answer(program, container, NULL) == 1);
    int code = -1, there = -1;
    mast_ios_translate(0);
    CHECK(mast_lack_install(program, container, list[0], MAST_INSTALL_SHOWN, &code, &there) == MAST_OK);
    fprintf(stderr, "ADDON first code=%d there=%d\n", code, there);
    CHECK(code == 5 && !there);
    CHECK(!strcmp(path, mast_container_path(container)));
    mast_lacks_free(list, count);
    CHECK(mast_lacks(program, container, 0, &list, &count) == MAST_OK);
    CHECK(count == 1 && list[0]->state == MAST_INSTALL_ENDED && list[0]->exit_code == 5);
    CHECK(unlink(fail) == 0);
    CHECK(mast_lack_install(program, container, list[0], MAST_INSTALL_SHOWN, &code, &there) == MAST_OK);
    fprintf(stderr, "ADDON retry code=%d there=%d\n", code, there);
    CHECK(code == 3010 && there);
    CHECK(!strcmp(path, mast_container_path(container)));
    CHECK(mast_ios_run(path, resources, program, 0, NULL, &code) == 0 && code == 0);
    CHECK(mast_lack_install(program, container, list[0], MAST_INSTALL_SHOWN, &code, &there) == MAST_OK);
    CHECK(code == 0 && there);
    mast_lacks_free(list, count);
    CHECK(mast_lacks(program, container, 0, &list, &count) == MAST_OK && count == 0);
    mast_lacks_free(list, count);
    CHECK(mast_lacks(unrelated, NULL, 0, &list, &count) == MAST_OK);
    CHECK(count == 1 && !list[0]->installer && !strcmp(list[0]->dll, "openal32.dll"));
    mast_lacks_free(list, count);
    mast_container *shared = NULL, *other = NULL;
    CHECK(mast_container_open("shared", &shared) == MAST_OK);
    mast_lack shared_lack = {.struct_size = sizeof shared_lack, .dll = "openal32.dll", .installer = installer};
    CHECK(mast_lack_install(unrelated, shared, &shared_lack, MAST_INSTALL_SHOWN, &code, &there) == MAST_OK);
    CHECK(code == 3010 && there);
    CHECK(mast_container_for(unrelated, &other) == MAST_OK);
    CHECK(mast_ios_run(mast_container_path(other), resources, unrelated, 0, NULL, &code) == 0 && code == 0);
    mast_container_free(other);
    mast_container_free(shared);
    CHECK(mast_lack_fetch(NULL, NULL, NULL) == MAST_INVALID_ARGUMENT);
    mast_container_free(container);
    free(installer);
    free(path);
    puts("PASS: missing DLL, installer discovery, recorded approval, failed install, retry, reboot exit code, installed DLL, idempotence, container lifetime, isolation and explicit shared installation");
    return 0;
}
