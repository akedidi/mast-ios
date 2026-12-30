// SPDX-License-Identifier: AGPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "ios/app/controller-state.h"

int main(void) {
    MastFrontendPadState state = {0};
    uint16_t map[16];
    for (int i = 0; i < 16; i++) map[i] = (uint16_t)(1u << i);
    assert(!mast_frontend_pad_read(&state));
    mast_frontend_pad_enable(1);
    mast_frontend_pad_button(4096, 1);
    mast_frontend_pad_axis(0, 0.5f);
    mast_frontend_pad_axis(1, -1);
    mast_frontend_pad_axis(4, 1);
    assert(mast_frontend_pad_read(&state));
    assert(state.buttons == 4096 && state.lx == 16384 && state.ly == -32768 && state.left == 255);
    mast_frontend_pad_axis(0, 0.05f); mast_frontend_pad_axis(1, 0);
    mast_frontend_pad_read(&state);
    mast_frontend_pad_configure(map, 0.1f, 1, 0, 0, 0);
    mast_frontend_pad_map(&state);
    assert(state.lx == 0 && state.ly == 0);
    map[12] = 8192;
    mast_frontend_pad_configure(map, 0, 1, 1, 0, 1);
    mast_frontend_pad_axis(3, -1);
    mast_frontend_pad_read(&state); mast_frontend_pad_map(&state);
    assert(state.buttons == 8192 && state.ry == 32767 && state.left == 0 && state.right == 255);
    // Remapping changes the next sample without reconnecting the controller.
    map[12] = 16384;
    mast_frontend_pad_configure(map, 0, 1, 0, 1, 0);
    mast_frontend_pad_read(&state); mast_frontend_pad_map(&state);
    assert(state.buttons == 16384 && state.ly == -32768);
    mast_frontend_pad_reset(); mast_frontend_pad_read(&state);
    assert(!state.buttons && !state.left && !state.right && !state.lx && !state.ly && !state.rx && !state.ry);
    mast_frontend_pad_enable(0);
    assert(!mast_frontend_pad_read(&state));
    puts("PASS: virtual controller, analog limits, deadzone, live remapping, inversion, swaps, release/disconnect");
}
