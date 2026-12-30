// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct MastFrontendPadState {
    uint16_t buttons;
    uint8_t left, right;
    int16_t lx, ly, rx, ry;
} MastFrontendPadState;
int mast_frontend_pad_read(MastFrontendPadState *state);
void mast_frontend_pad_map(MastFrontendPadState *state);
void mast_frontend_pad_button(uint16_t mask, int down);
void mast_frontend_pad_axis(int axis, float value);
void mast_frontend_pad_reset(void);
void mast_frontend_pad_enable(int enabled);
void mast_frontend_pad_configure(const uint16_t *destinations, float deadzone, float sensitivity, int invert_y, int swap_sticks, int swap_triggers);
#ifdef __cplusplus
}
#endif
