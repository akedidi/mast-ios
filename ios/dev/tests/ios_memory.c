// SPDX-License-Identifier: AGPL-3.0-only
// Exercise the iOS 4-KiB guest / 16-KiB host mapping adapter on Apple silicon.
#include <assert.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ios/memory.c"

uint64_t x86_address_bits = 39;
void mast_ios_busy(void) {}
void mast_ios_free_to_stop(void) {}
int mast_ios_real(int fd) { return fd; }
void mast_ios_keep_map(void *at, size_t size) { (void)at; (void)size; }
uint64_t mast_clock_page(uint64_t state, uint64_t page) { (void)state; return page; }
uint64_t mast_runtime_lock(void) { return 0; }
uint64_t mast_runtime_unlock(void) { return 0; }
void mast_write_clocks(uint64_t page) { (void)page; }

static void exercise(void) {
    block_size = 4 * HOST_PAGE;
    void *p = mmap(0, block_size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    assert(p != MAP_FAILED);
    block = (uint64_t)p;
    used = calloc(block_size / HOST_PAGE, 1);
    assert(used);
    unsigned char *bytes = p;
    assert(!mast_ios_mprotect(p, block_size, PROT_READ | PROT_WRITE));
    memset(bytes, 0x5a, block_size);
    // MEM_RESET drops data but keeps committed pages accessible.
    assert(mast_ios_mmap(p, HOST_PAGE, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == p);
    for (size_t i = 0; i < HOST_PAGE; i++) assert(bytes[i] == 0);
    bytes[HOST_PAGE - 1] = 0xa5;
    // A partial host-page reset must preserve both neighboring guest pages.
    unsigned char *middle = bytes + HOST_PAGE + 0x1000;
    assert(mast_ios_mmap(middle, 0x1000, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == middle);
    assert(middle[-1] == 0x5a && middle[0x1000] == 0x5a);
    for (size_t i = 0; i < 0x1000; i++) assert(middle[i] == 0);
    // Decommit then recommit returns zeros while leaving other host pages whole.
    unsigned char *third = bytes + 2 * HOST_PAGE;
    assert(mast_ios_mmap(third, HOST_PAGE, PROT_NONE,
                        MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == third);
    assert(!mast_ios_mprotect(third, HOST_PAGE, PROT_READ | PROT_WRITE));
    for (size_t i = 0; i < HOST_PAGE; i++) assert(third[i] == 0);
    assert(bytes[3 * HOST_PAGE] == 0x5a);
    // A requested accessible mapping must work even on a previously unused page.
    mast_ios_empty_guest();
    assert(mast_ios_mmap(p, HOST_PAGE, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == p);
    bytes[0] = 1;
    assert(bytes[0] == 1);
    munmap(p, block_size);
    free(used);
}

int main(void) {
    pid_t child = fork();
    assert(child >= 0);
    if (!child) { exercise(); _exit(0); }
    int status;
    assert(waitpid(child, &status, 0) == child);
    if (!WIFEXITED(status) || WEXITSTATUS(status)) {
        fprintf(stderr, "iOS memory adapter failed: wait status=%d\n", status);
        return 1;
    }
    puts("PASS: iOS reset, partial host page, decommit/recommit, fresh mapping");
}
