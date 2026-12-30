// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/ios.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

static const char *program, *resources, *container;
static int error, code;
static atomic_int complete;
static void *launch(void *unused) {
    const char *arguments[] = {"0xc0000135", "500"};
    error = mast_ios_run(container, resources, program, 2, arguments, &code);
    atomic_store(&complete, 1);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    program = argv[1]; resources = argv[2]; container = argv[3];
    mast_ios_translate(0);
    pthread_t thread;
    if (pthread_create(&thread, NULL, launch, NULL)) return 1;
    int busy = 0;
    while (!atomic_load(&complete)) {
        mast_lack **list = NULL;
        size_t count = 0;
        mast_status status = mast_lacks(program, NULL, 0, &list, &count);
        mast_lacks_free(list, count);
        if (status == MAST_CONTAINER_IN_USE) busy = 1;
        usleep(10000);
    }
    pthread_join(thread, NULL);
    if (!busy || error || (uint32_t)code != 0xc0000135) {
        fprintf(stderr, "HOST busy=%d error=%d code=%x\n", busy, error, (unsigned)code);
        return 1;
    }
    mast_lack **list = NULL;
    size_t count = 0;
    if (mast_lacks(program, NULL, 0, &list, &count) != MAST_OK || count) return 1;
    mast_lacks_free(list, count);
    puts("PASS: host API rejects a running guest, recovers after exit and preserves the full Windows error code");
    return 0;
}
