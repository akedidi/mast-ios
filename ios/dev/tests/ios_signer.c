// SPDX-License-Identifier: AGPL-3.0-only
#include <stdio.h>

void mast_ios_threads(void);
int mast_signer(const char *path, char *name, size_t space);

// Supply a trusted signed PE, an unsigned PE, and a test copy of the signed PE with corrupt content.
int main(int argc, char **argv) {
    if (argc != 4) return 2;
    mast_ios_threads();
    const int expected[] = {1, 0, -1};
    for (int i = 0; i < 3; i++) {
        char signer[256] = {0};
        int result = mast_signer(argv[i + 1], signer, sizeof signer);
        if (result != expected[i] || (result == 1 && !*signer)) {
            fprintf(stderr, "Fixture %d: got %d, expected %d\n", i + 1, result, expected[i]);
            return 1;
        }
    }
    puts("PASS: recognises trusted signer, distinguishes unsigned file, rejects corrupt signed content");
    return 0;
}
