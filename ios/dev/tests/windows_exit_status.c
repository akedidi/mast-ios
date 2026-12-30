// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    Sleep((DWORD)strtoul(argv[2], NULL, 0));
    return (int)strtoul(argv[1], NULL, 0);
}
