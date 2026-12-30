// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What host/bridge-ui.m is on the Mac: windows, layers and the display for bridges, see include/mbi.h. A window that a
// bridge draws in has a CAMetalLayer, which the app shows above the picture of ios/desktop.c, where the window's client
// area is. The app asks for the places with each picture, so nothing here waits for its main thread. A layer is above all
// windows, also those that lie before its own.

#include "ios/layers.h"
#include "ios/bridges.h"
#include "ios/held.h"
#include "ios/shared.h"
#include "host/bridge.h"

#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern uint64_t mast_bridge_asks(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
extern uint64_t mast_bridge_ask(uint64_t thread, uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d);

typedef struct Listener { mbi_window_callback callback; void *context; struct Listener *next; } Listener;
typedef struct Layer {
    uint32_t hwnd;
    void *layer;                        // null while only events are wanted
    int64_t last[WINDOW_NUMBERS];
    int gone;
    Listener *listeners;
    struct Layer *next;
} Layer;
static Layer *layers;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static dispatch_queue_t events;         // where the bridges' callbacks run, one at a time
static const char on_events;            // a key that this queue alone has

// The app's, which each copy of Mast finds in the table.
void mast_ios_layer_kind(const MastLayerKind *kind) { mast_ios_table.kind = kind; }
#define kind mast_ios_shared->kind
static Layer *layer_of(uint64_t hwnd) { for (Layer *l = layers; l; l = l->next) if (l->hwnd == (uint32_t)hwnd && !l->gone) return l; return 0; }

void mast_ios_own_layers(void (*each)(void *layer, const MastLayerPlace *place)) {
    pthread_mutex_lock(&lock);
    for (Layer **at = &layers; *at;) {
        Layer *l = *at;
        MastLayerPlace p = {0};
        if (l->gone) {
            *at = l->next;
            p.gone = 1;
            if (l->layer) { each(l->layer, &p); kind->let_go(l->layer); }
            free(l);
            continue;
        }
        p.visible = l->layer && mast_ios_place((uint64_t)l->last[WINDOW_SLOT], l->last + WINDOW_X, &p) && l->last[WINDOW_VISIBLE];
        if (l->layer) each(l->layer, &p);
        at = &l->next;
    }
    pthread_mutex_unlock(&lock);
}

typedef struct { mbi_window_callback callback; void *context; uint64_t hwnd; mbi_window_event event; } Telling;
static void told(void *at) { Telling *t = at; t->callback(t->context, t->hwnd, t->event); free(t); }
static void tell(Layer *l, mbi_window_event event) {
    for (Listener *k = l->listeners; k && events; k = k->next) {
        Telling *t = malloc(sizeof *t);
        if (!t) continue;
        *t = (Telling){ k->callback, k->context, l->hwnd, event };
        dispatch_async_f(events, t, told);
    }
}
// Whether all of them have run, but for one that this is called in.
static void signal_it(void *done) { dispatch_semaphore_signal(done); }
static int wait_for_events(dispatch_time_t until) {
    if (!events || dispatch_get_specific(&on_events)) return 1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async_f(events, done, signal_it);
    if (dispatch_semaphore_wait(done, until)) return 0;
    dispatch_release(done);
    return 1;
}
static void end(Layer *l) {
    tell(l, MBI_WINDOW_DESTROYED);
    while (l->listeners) { Listener *k = l->listeners; l->listeners = k->next; free(k); }
    l->gone = 1;
}

// The runtime says that a window changed (0) or went (MBI_WINDOW_DESTROYED). It holds its lock.
uint64_t mast_bridge_window_event(uint64_t thread, uint64_t hwnd, uint64_t event) {
    int64_t now[WINDOW_NUMBERS] = {0};
    if (event == 0 && !mast_bridge_ask(thread, ASK_WINDOW, hwnd, (uint64_t)now, 0, 0)) return 0;
    pthread_mutex_lock(&lock);
    Layer *l = layer_of(hwnd);
    if (l && event == MBI_WINDOW_DESTROYED) end(l);
    else if (l) {
        int64_t *was = l->last;
        if (now[WINDOW_WIDTH] != was[WINDOW_WIDTH] || now[WINDOW_HEIGHT] != was[WINDOW_HEIGHT]) tell(l, MBI_WINDOW_RESIZED);
        if (now[WINDOW_VISIBLE] != was[WINDOW_VISIBLE]) tell(l, now[WINDOW_VISIBLE] ? MBI_WINDOW_SHOWN : MBI_WINDOW_HIDDEN);
        if (now[WINDOW_ACTIVE] != was[WINDOW_ACTIVE]) tell(l, now[WINDOW_ACTIVE] ? MBI_WINDOW_ACTIVATED : MBI_WINDOW_DEACTIVATED);
        memcpy(was, now, sizeof now);
    }
    pthread_mutex_unlock(&lock);
    return l != 0;
}

// The record of a window, made if there is none. `lock` is held after it.
static Layer *known(uint64_t hwnd, int64_t *numbers) {
    if (!mast_bridge_asks(ASK_WINDOW, hwnd, (uint64_t)numbers, 0, 0) || !mast_bridge_asks(ASK_LAYER, hwnd, 0, 0, 0)) return 0;
    pthread_mutex_lock(&lock);
    if (!events) {
        events = dispatch_queue_create("mast.windows", 0);
        dispatch_queue_set_specific(events, &on_events, (void *)&on_events, 0);
    }
    Layer *l = layer_of(hwnd);
    if (!l && (l = calloc(1, sizeof *l))) {
        l->hwnd = (uint32_t)hwnd;
        memcpy(l->last, numbers, sizeof l->last);
        l->next = layers;
        layers = l;
    }
    if (!l) pthread_mutex_unlock(&lock);
    return l;
}

static void *window_layer(mbi_hwnd window) {
    int64_t n[WINDOW_NUMBERS] = {0};
    Layer *l = kind ? known(window, n) : 0;
    if (!l) return 0;
    if (!l->layer) {
        // Making one may wait for the app's main thread, and that may wait for the lock.
        pthread_mutex_unlock(&lock);
        void *new = kind->make(n[WINDOW_WIDTH] > 0 ? (int)n[WINDOW_WIDTH] : 1, n[WINDOW_HEIGHT] > 0 ? (int)n[WINDOW_HEIGHT] : 1);
        pthread_mutex_lock(&lock);
        l = layer_of(window);
        if (l && !l->layer) l->layer = new; else if (new) kind->let_go(new);
    }
    void *layer = l ? l->layer : 0;
    if (layer) kind->keep(layer);
    pthread_mutex_unlock(&lock);
    return layer;
}
static mbi_status layer_configure(mbi_hwnd window, const mbi_layer_config *config) {
    pthread_mutex_lock(&lock);
    Layer *l = layer_of(window);
    void *layer = l ? l->layer : 0;
    if (layer) kind->keep(layer);
    pthread_mutex_unlock(&lock);
    if (!layer) return MBI_NOT_FOUND;
    kind->configure(layer, config);
    kind->let_go(layer);
    return MBI_OK;
}
static mbi_status window_events(mbi_hwnd window, mbi_window_callback callback, void *context) {
    int64_t n[WINDOW_NUMBERS] = {0};
    Listener *k = malloc(sizeof *k);
    Layer *l = k ? known(window, n) : 0;
    if (!l) { free(k); return MBI_NOT_FOUND; }
    *k = (Listener){ callback, context, l->listeners };
    l->listeners = k;
    pthread_mutex_unlock(&lock);
    return MBI_OK;
}
static void window_events_end(mbi_hwnd window, mbi_window_callback callback, void *context) {
    pthread_mutex_lock(&lock);
    Layer *l = layer_of(window);
    for (Listener **at = l ? &l->listeners : 0; at && *at; at = &(*at)->next)
        if ((*at)->callback == callback && (*at)->context == context) { Listener *k = *at; *at = k->next; free(k); break; }
    pthread_mutex_unlock(&lock);
    // One that is on its way still has the context, which the bridge frees next.
    wait_for_events(DISPATCH_TIME_FOREVER);
}

#define DISPLAY 1
static mbi_status window_info(mbi_hwnd window, mbi_window *out) {
    int64_t n[WINDOW_NUMBERS] = {0};
    if (!mast_bridge_asks(ASK_WINDOW, window, (uint64_t)n, 0, 0)) return MBI_NOT_FOUND;
    MastLayerPlace p = {0};
    int there = mast_ios_place((uint64_t)n[WINDOW_SLOT], n + WINDOW_X, &p);
    mbi_window w = { out->size, (int32_t)n[WINDOW_WIDTH], (int32_t)n[WINDOW_HEIGHT], (int32_t)n[WINDOW_SCREEN_X], (int32_t)n[WINDOW_SCREEN_Y],
        n[WINDOW_VISIBLE] != 0, n[WINDOW_ACTIVE] != 0, there == 2, 0, n[WINDOW_TOP] != 0, 1,
        (int32_t)n[WINDOW_OUTER_X], (int32_t)n[WINDOW_OUTER_Y], (int32_t)n[WINDOW_OUTER_WIDTH], (int32_t)n[WINDOW_OUTER_HEIGHT], DISPLAY };
    memcpy(out, &w, out->size < sizeof w ? out->size : sizeof w);
    return MBI_OK;
}
static mbi_status window_full_screen(mbi_hwnd window, int on, const mbi_display_mode *mode) {
    return mast_bridge_asks(ASK_FULL, window, on != 0, mode && mode->width ? mode->width | (uint64_t)mode->height << 32 : 0, 0) ? MBI_OK : MBI_NOT_FOUND;
}
static mbi_status window_resize(mbi_hwnd window, uint32_t width, uint32_t height) {
    return mast_bridge_asks(ASK_RESIZE, window, width, height, 0) ? MBI_OK : MBI_NOT_FOUND;
}

// The display. There is one, and its modes are the sizes that programs know, as what is drawn is scaled to it.

static pthread_mutex_t refresh_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t refreshed = PTHREAD_COND_INITIALIZER;
static uint64_t refresh_count, refresh_time;
static int refresh_rate = 60;
void mast_ios_own_refreshed(uint64_t time, int rate) {
    pthread_mutex_lock(&refresh_lock);
    refresh_count++;
    refresh_time = time;
    if (rate > 0) refresh_rate = rate;
    pthread_cond_broadcast(&refreshed);
    pthread_mutex_unlock(&refresh_lock);
}
static mbi_status display_wait(uint32_t number, uint64_t *time) {
    if (number) return MBI_NOT_FOUND;
    pthread_mutex_lock(&refresh_lock);
    uint64_t before = refresh_count;
    struct timespec limit = { 0, 100000000 };
    int r = 0;
    while (refresh_count == before && !r) r = pthread_cond_timedwait_relative_np(&refreshed, &refresh_lock, &limit);
    if (time) {
        static mach_timebase_info_data_t base;
        if (!base.denom) mach_timebase_info(&base);
        *time = (uint64_t)((__uint128_t)refresh_time * base.numer / base.denom);
    }
    pthread_mutex_unlock(&refresh_lock);
    return r ? MBI_TIMEOUT : MBI_OK;
}
static mbi_status wait_for_refresh(mbi_hwnd window, uint64_t *time) { return display_wait(0, time); }

static const uint16_t sizes[][2] = {
    {640,480},{800,600},{1024,768},{1152,864},{1280,720},{1280,768},{1280,800},{1280,960},{1280,1024},{1360,768},{1366,768},{1440,900},
    {1600,900},{1600,1200},{1680,1050},{1920,1080},{1920,1200},{2048,1536},{2560,1440} };
enum { SIZES = sizeof sizes / sizeof *sizes };
static uint32_t modes(uint32_t wanted, mbi_display_mode *out, mbi_display_mode *current) {
    int now_w, now_h, w, h;
    mast_ios_screen_size(&now_w, &now_h, &w, &h);
    uint32_t top = (uint32_t)refresh_rate, n = 0, own = 0;
    if (current) *current = (mbi_display_mode){ (uint32_t)w, (uint32_t)h, top, 1 };
    for (int i = 0; i <= SIZES; i++) {
        uint32_t mw = (uint32_t)w, mh = (uint32_t)h;
        if (i < SIZES) { mw = sizes[i][0]; mh = sizes[i][1]; own |= mw == (uint32_t)w && mh == (uint32_t)h; }
        else if (own) break;
        for (int k = 0; k < (top == 60 ? 1 : 2); k++, n++) if (n == wanted && out) *out = (mbi_display_mode){ mw, mh, k ? top : 60, 1 };
    }
    return n;
}
// For ios/desktop.c, as host/ui.m has it: a mode, by its number or, with -1, the one there is; with -2 the adapter's LUID;
// with -3 the display's place, twice; with -4 whether it is built in.
uint64_t mast_bridge_mode(uint64_t which, uint64_t *out, uint64_t number) {
    if (which == UINT64_MAX - 1) { *out = kind ? __builtin_bswap64(kind->gpu()) : 1; return 1; }
    if (which == UINT64_MAX - 3) return !number;
    mbi_display_mode m = {0};
    if (number > (which == UINT64_MAX - 2 ? 0 : 1)) return which == UINT64_MAX - 2;
    uint32_t n = which == UINT64_MAX ? modes(UINT32_MAX, 0, &m) : modes((uint32_t)which, &m, 0);
    if (which == UINT64_MAX - 2) {
        if (!out) return 1;
        modes(UINT32_MAX, 0, &m);
        memset(out, 0, 64);
        out[2] = out[6] = m.width;
        out[3] = out[7] = m.height;
        return 1;
    }
    if (out) { out[0] = m.width; out[1] = m.height; out[2] = m.refresh_numerator; out[3] = 0; }
    return n;
}
static mbi_status display_mode(uint32_t number, uint32_t mode, mbi_display_mode *out) { return !number && mode < modes(mode, out, 0) ? MBI_OK : MBI_NOT_FOUND; }
static mbi_status display_info(uint32_t number, mbi_display *out) {
    if (number) return MBI_NOT_FOUND;
    mbi_display d = { .size = out->size, .id = DISPLAY, .monitor = 0x4D4F4E31, // see host/bridge-ui.m
        .sdr_nits = 100, .max_nits = 100, .max_full_nits = 100, .min_nits = 0.005f, .headroom = 1,
        .red = {0.640f, 0.330f}, .green = {0.300f, 0.600f}, .blue = {0.150f, 0.060f}, .white = {0.3127f, 0.3290f} };
    static const char name[] = "\\\\.\\DISPLAY1";
    for (size_t i = 0; i < sizeof name; i++) d.name[i] = (uint8_t)name[i];
    if (kind && kind->display) kind->display(&d);
    d.mode_count = modes(UINT32_MAX, 0, &d.mode);
    // The mode that the program gave its screen.
    uint64_t asked = mast_bridge_asks(ASK_SCREEN, 0, 0, 0, 0);
    if (asked) { d.mode.width = (uint32_t)asked; d.mode.height = (uint32_t)(asked >> 32); }
    d.width = (int32_t)d.mode.width;
    d.height = (int32_t)d.mode.height;
    memcpy(out, &d, out->size < sizeof d ? out->size : sizeof d);
    return MBI_OK;
}

// The keyboard and the pointer, from ios/desktop.c, whose lock is held as these are told.
static struct { mbi_input_callback callback; void *context; } hearers[8];
static pthread_mutex_t hearing = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t kept;
static mbi_status input_events(mbi_input_callback callback, void *context) {
    mbi_status r = MBI_FAILED;
    pthread_mutex_lock(&hearing);
    for (int i = 0; i < 8 && r; i++) if (!hearers[i].callback) { hearers[i].callback = callback; hearers[i].context = context; r = MBI_OK; }
    pthread_mutex_unlock(&hearing);
    return r;
}
static void input_events_end(mbi_input_callback callback, void *context) {
    pthread_mutex_lock(&hearing);
    for (int i = 0; i < 8; i++) if (hearers[i].callback == callback && hearers[i].context == context) { hearers[i].callback = 0; break; }
    pthread_mutex_unlock(&hearing);
}
static void input_exclusive(uint32_t devices) { kept = devices; }
int mast_ios_own_kept(uint32_t devices) { return (kept & devices) != 0; }
void mast_ios_own_hear(mbi_input_kind what, uint32_t code, uint32_t down, int32_t x, int32_t y) {
    mbi_input i = { sizeof i, what, code, down, x, y, clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 100 };
    pthread_mutex_lock(&hearing);
    for (int k = 0; k < 8; k++) if (hearers[k].callback) hearers[k].callback(hearers[k].context, &i);
    pthread_mutex_unlock(&hearing);
}

void mast_bridge_ui(mbi_host *host) {
    host->window_info = window_info;
    host->window_layer = window_layer;
    host->layer_configure = layer_configure;
    host->window_events = window_events;
    host->window_events_end = window_events_end;
    host->window_full_screen = window_full_screen;
    host->window_resize = window_resize;
    host->wait_for_refresh = wait_for_refresh;
    host->display_info = display_info;
    host->display_mode = display_mode;
    host->display_wait = display_wait;
    host->input_events = input_events;
    host->input_events_end = input_events_end;
    host->input_exclusive = input_exclusive;
}

// The program ends, and its lock is free: the app lets its layers go. Whether no callback of it runs any more.
int mast_ios_clear_layers(void) {
    kept = 0;
    pthread_mutex_lock(&hearing);
    memset(hearers, 0, sizeof hearers);
    pthread_mutex_unlock(&hearing);
    pthread_mutex_lock(&lock);
    for (Layer *l = layers; l; l = l->next) if (!l->gone) end(l);
    pthread_mutex_unlock(&lock);
    return wait_for_events(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
}
