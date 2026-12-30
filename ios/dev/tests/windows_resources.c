// SPDX-License-Identifier: AGPL-3.0-only
#include <windows.h>
#include <stdio.h>
int main(void) {
    ULARGE_INTEGER available, total, free_space;
    MEMORYSTATUSEX memory = {0};
    memory.dwLength = sizeof memory;
    if (!GetDiskFreeSpaceExW(L"C:\\", &available, &total, &free_space)) return 1;
    if (!GlobalMemoryStatusEx(&memory)) return 2;
    printf("MAST_IOS_RESOURCES: available_bytes=%llu total_bytes=%llu physical_memory_bytes=%llu\n", available.QuadPart, total.QuadPart, memory.ullTotalPhys);
    return 0;
}
