// SPDX-License-Identifier: AGPL-3.0-only
#include "controller-state.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    MastFrontendPadState state;
    mast_frontend_pad_enable(1);
    mast_frontend_pad_button(32768, 1);
    for (int i = 0; i < 6; i++) mast_frontend_pad_axis(i, 0.8f);
    assert(mast_frontend_pad_read(&state) && state.buttons && state.lx && state.ry && state.left && state.right);
    mast_frontend_pad_enable(0);
    assert(!mast_frontend_pad_read(&state));
    assert(!state.buttons && !state.lx && !state.ly && !state.rx && !state.ry && !state.left && !state.right);
    mast_frontend_pad_enable(1);
    assert(mast_frontend_pad_read(&state) && !state.buttons && !state.lx && !state.right);
    mast_frontend_pad_axis(1, -1);
    mast_frontend_pad_button(512, 1);
    mast_frontend_pad_reset();
    assert(mast_frontend_pad_read(&state) && !state.buttons && !state.ly);
    puts("PASS: real native pad clears held buttons, both sticks and triggers on disable/reset; enable starts neutral");
    return 0;
}
