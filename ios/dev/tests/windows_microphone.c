// SPDX-License-Identifier: AGPL-3.0-only
// Run with the host's microphone opt-in disabled.
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>

int main(void) {
    unsigned inputs = waveInGetNumDevs();
    unsigned outputs = waveOutGetNumDevs();
    printf("Windows audio devices: %u input, %u output\n", inputs, outputs);
    return inputs != 0 || outputs != 1;
}
