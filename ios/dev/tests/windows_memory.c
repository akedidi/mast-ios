// SPDX-License-Identifier: AGPL-3.0-only
// Documented VirtualAlloc/VirtualFree behavior, exercised by a real x86 guest.
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const SIZE_T host_page = 0x4000, whole = 4 * host_page;
    unsigned char *p = VirtualAlloc(NULL, whole, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!p) return 1;
    memset(p, 0x5a, whole);
    if (VirtualAlloc(p, host_page, MEM_RESET, PAGE_READWRITE) != p) return 2;
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(p, &info, sizeof info) || info.State != MEM_COMMIT || info.Protect != PAGE_READWRITE) return 3;
    // MEM_RESET does not guarantee the former contents, but keeps the pages writable.
    for (SIZE_T i = 0; i < host_page; i++) p[i] = (unsigned char)i;
    for (SIZE_T i = 0; i < host_page; i++) if (p[i] != (unsigned char)i) return 4;
    if (VirtualAlloc(p + host_page + 0x1000, 0x1000, MEM_RESET, PAGE_READWRITE) != p + host_page + 0x1000) return 5;
    if (p[host_page + 0xfff] != 0x5a || p[host_page + 0x2000] != 0x5a) return 6;
    if (!VirtualFree(p + 2 * host_page, host_page, MEM_DECOMMIT)) return 7;
    if (VirtualAlloc(p + 2 * host_page, host_page, MEM_COMMIT, PAGE_READWRITE) != p + 2 * host_page) return 8;
    for (SIZE_T i = 2 * host_page; i < 3 * host_page; i++) if (p[i]) return 9;
    if (p[3 * host_page] != 0x5a) return 10;
    if (!VirtualFree(p, 0, MEM_RELEASE)) return 11;
    puts("MAST_IOS_MEMORY: MEM_RESET accessibility and neighboring pages; decommit/recommit passed");
    return 0;
}
