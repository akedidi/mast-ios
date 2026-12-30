// SPDX-License-Identifier: AGPL-3.0-only
#include "controller-state.h"
#include <math.h>
#include <pthread.h>
#include <string.h>

static pthread_mutex_t router_lock = PTHREAD_MUTEX_INITIALIZER;
static MastFrontendPadState touch;
static int enabled, inverted, sticks_swapped, triggers_swapped;
static float dead_zone = 0.12f, stick_gain = 1;
static uint16_t mapping[16] = {1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768};
static float clamp(float value) { return fmaxf(-1, fminf(1, value)); }
static int16_t axis_value(float value) { value = clamp(value); return (int16_t)lrintf(value * (value < 0 ? 32768 : 32767)); }
int mast_frontend_pad_read(MastFrontendPadState *state) {
    pthread_mutex_lock(&router_lock);
    *state = touch;
    int yes = enabled;
    pthread_mutex_unlock(&router_lock);
    return yes;
}
void mast_frontend_pad_enable(int yes) { pthread_mutex_lock(&router_lock); enabled = yes; if (!yes) memset(&touch, 0, sizeof touch); pthread_mutex_unlock(&router_lock); }
void mast_frontend_pad_reset(void) { pthread_mutex_lock(&router_lock); memset(&touch, 0, sizeof touch); pthread_mutex_unlock(&router_lock); }
void mast_frontend_pad_button(uint16_t mask, int down) {
    pthread_mutex_lock(&router_lock);
    if (down) touch.buttons |= mask; else touch.buttons &= (uint16_t)~mask;
    pthread_mutex_unlock(&router_lock);
}
void mast_frontend_pad_axis(int axis, float value) {
    pthread_mutex_lock(&router_lock);
    switch (axis) {
    case 0: touch.lx = axis_value(value); break; case 1: touch.ly = axis_value(value); break;
    case 2: touch.rx = axis_value(value); break; case 3: touch.ry = axis_value(value); break;
    case 4: touch.left = (uint8_t)lrintf(fmaxf(0, fminf(1, value)) * 255); break;
    case 5: touch.right = (uint8_t)lrintf(fmaxf(0, fminf(1, value)) * 255); break;
    default: break;
    }
    pthread_mutex_unlock(&router_lock);
}
void mast_frontend_pad_configure(const uint16_t *destinations, float deadzone, float sensitivity, int invert_y, int swap_sticks, int swap_triggers) {
    pthread_mutex_lock(&router_lock);
    if (destinations) memcpy(mapping, destinations, sizeof mapping);
    dead_zone = fmaxf(0, fminf(0.4f, deadzone)); stick_gain = fmaxf(0.25f, fminf(2, sensitivity));
    inverted = invert_y; sticks_swapped = swap_sticks; triggers_swapped = swap_triggers;
    pthread_mutex_unlock(&router_lock);
}
static void stick(int16_t *x, int16_t *y) {
    float a = *x / 32768.0f, b = *y / 32768.0f, length = hypotf(a, b);
    if (length <= dead_zone) { *x = *y = 0; return; }
    float factor = fminf(1, (length - dead_zone) / (1 - dead_zone)) * stick_gain / length;
    *x = axis_value(a * factor); *y = axis_value(b * factor);
}
void mast_frontend_pad_map(MastFrontendPadState *state) {
    pthread_mutex_lock(&router_lock);
    uint16_t buttons = 0;
    for (int i = 0; i < 16; i++) if (state->buttons & (1u << i)) buttons |= mapping[i];
    state->buttons = buttons;
    stick(&state->lx, &state->ly); stick(&state->rx, &state->ry);
    if (inverted) state->ry = state->ry == -32768 ? 32767 : -state->ry;
    if (sticks_swapped) { int16_t a = state->lx, b = state->ly; state->lx = state->rx; state->ly = state->ry; state->rx = a; state->ry = b; }
    if (triggers_swapped) { uint8_t a = state->left; state->left = state->right; state->right = a; }
    pthread_mutex_unlock(&router_lock);
}
