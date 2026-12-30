// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// What host/ui.m is on the Mac: shows the windows whose state the runtime keeps. iOS has no windows for programs to
// place, so this file lays them out itself, with title bars of its own, and makes one picture of them all, which the
// app shows. It needs nothing of UIKit's, so the test in the cloud runs it too.
//
// The runtime calls mast_ui with its lock held, and `lock` is taken inside of that. What the person does goes the other
// way through a pipe, to a thread of the program's that takes the runtime's lock: the app never waits for a program.
//
// The screen is the app's. A copy of Mast (ios/shared.h) asks for it through the table, so its windows are here too, with that copy
// as their owner, and what the person does in them goes back to the copy.

#include "ios/desktop.h"
#include "ios/held.h"
#include "ios/layers.h"
#include "ios/shared.h"
#include "host/tape.h"

#include <dispatch/dispatch.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ios/services.h"

extern void mast_runtime_lock(void), mast_runtime_unlock(void);

// The numbers of host/ui.m.
enum {
    UI_START = 1, UI_WINDOW_NEW, UI_WINDOW_SHOW, UI_WINDOW_FRAME, UI_WINDOW_TITLE, UI_WINDOW_DESTROY, UI_UNUSED,
    UI_PRESENT, UI_CURSOR, UI_SCREEN, UI_ACTIVATE, UI_ALERT, UI_PANEL, UI_CLIP_GET, UI_CLIP_SET, UI_CLIP_COUNT,
    UI_BEEP, UI_SNAPSHOT, UI_WINDOW_ORDER, UI_TICK, UI_CURSOR_IMAGE, UI_ALPHA = 29, UI_CURSOR_PLACE = 32, UI_CURSOR_CLIP,
    UI_RAW, UI_WINDOW_STYLE, UI_FULL, UI_MODE, UI_AWAKE, UI_LOOK, UI_SHAPE = 42, UI_SOON = 62, UI_LIMITS = 64, UI_IDLE,
    // Not the runtime's, but what a copy of Mast asks of the app's, which alone has the screen: see `through`.
    UI_CLEAR = 1000, UI_ASK, UI_PLACE, UI_SIZE
};
enum { EV_MOUSE = 1, EV_KEY, EV_WHEEL, EV_RESIZE, EV_MOVE, EV_CLOSE, EV_ACTIVATE, EV_MINIMIZE = 10, EV_RAW = 13, EV_SOON = 16 };
enum { W_TITLED = 1, W_RESIZABLE = 2, W_CLOSABLE = 4, W_MINIMIZABLE = 8, W_TOPMOST = 32, W_QUIET = 128, W_THROUGH = 256 };

#define SLOTS 1024
#define TITLE 28        // a title bar's height, and the width of each of its buttons
#define GRIP 18         // the corner that sizes a window
#define ICON 180        // the width of a minimized window

typedef struct { int64_t x, y, w, h; } Box;
typedef struct {
    int used, visible, low, zoomed;
    int owner;                      // the copy of Mast whose program has it: see ios/shared.h
    uint64_t id, flags;
    Box at, before;                 // of the content; and where it was before it filled the screen
    int64_t least_w, least_h, most_w, most_h; // the sizes that the person can give it; the largest is 0 if the program said none
    int64_t full_width, full_height; // the size that the program thinks the screen has, if the window fills it
    uint32_t *pixels;
    int64_t width, height;          // of the pixels
    int opacity, alphas;
    uint32_t key;
    int64_t *shape;
    size_t shapes;
    int shaped, dark, colored;
    uint32_t color;
    uint16_t title[128];
    int title_length;
} Slot;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Slot slots[SLOTS];
static int order[SLOTS], count;     // the slots from the back to the front
static int active = -1, changed = 1;
static int next_width = 1024, next_height = 768, screen_width = 1024, screen_height = 768;
static uint32_t *picture;
static size_t picture_room;
static uint16_t *clip;
static uint64_t clip_length, clip_count;

// Events.

static int ends[2] = { -1, -1 };
static uint64_t record;
// In the app's: which copies' programs take events, and how often each has been cleared.
static int takes[MAST_COPIES], turns[MAST_COPIES];
static int taking(void) { int n = 0; for (int i = 0; i < MAST_COPIES; i++) n += takes[i]; return n; }
// A program that takes no events loses them once the pipe is full. One of these goes whole or not at all.
static int put(const MastEvent *e) {
    if (!record || ends[1] < 0) return 0;
    ssize_t n; do { n = write(ends[1], e, sizeof *e); } while (n < 0 && errno == EINTR);
    return n == (ssize_t)sizeof *e;
}
// The app's desktop has an event for this copy's program.
void mast_ios_take_event(const MastEvent *event) { put(event); }
int mast_ios_take_native_event(const MastEvent *event) {
    if (!event) return 0;
    if (event->kind != 22 || !event->c) return put(event);
    // WebKit owns ordinary malloc data; the runtime releases event text with
    // its per-copy tracked allocator. Transfer through that allocator here,
    // in the receiving copy, before the event becomes visible to its thread.
    if (event->d > 16 * 1024 * 1024) return 0;
    void *text = mast_ios_malloc((size_t)event->d);
    if (!text) return 0;
    memcpy(text, (void *)event->c, (size_t)event->d);
    MastEvent local = *event; local.c = (uint64_t)text;
    int accepted = put(&local);
    if (accepted) free((void *)event->c); else mast_ios_free(text);
    return accepted;
}
int mast_ios_native_event(int owner, const MastEvent *event) {
    if (owner < 0 || owner >= MAST_COPIES || !event) return 0;
    pthread_mutex_lock(&lock);
    const MastCopy *copy = takes[owner] ? mast_ios_calls(owner) : NULL;
    int accepted = copy && copy->native_event ? copy->native_event(event) : 0;
    pthread_mutex_unlock(&lock);
    return accepted;
}
static void to_owner(int owner, uint64_t kind, uint64_t id, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    MastEvent e = { kind, id, a, b, c, d };
    if (mast_ios_kept(kind == EV_KEY ? 2 : kind == EV_MOUSE || kind == EV_WHEEL ? 1 : 0)) return;
    if (!owner) put(&e); else if (takes[owner]) mast_ios_calls(owner)->event(&e);
}
// The keyboard and the pointer as they are, for the bridges and for a program that has registered for raw input. A finger
// that comes down somewhere else hasn't moved a mouse; one that is dragged has.
static int raw, raw_owner;
static uint64_t touched;    // when there was any
static uint64_t now_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }
static void hear(mbi_input_kind kind, uint32_t number, uint32_t down, int64_t x, int64_t y) {
    touched = now_ms();
    if (raw) to_owner(raw_owner, EV_RAW, 0, kind, number | (uint64_t)down << 32, (uint64_t)x, (uint64_t)y);
    mast_ios_hear(kind, number, down, (int32_t)x, (int32_t)y);
}
static void *deliver(void *unused) {
    MastEvent e;
    for (;;) {
        ssize_t n = read(ends[0], &e, sizeof e);
        if (n < 0 && errno == EINTR) continue;
        if (n != sizeof e) return unused;
        mast_runtime_lock();
        mast_tape_event(record, e.kind, e.id, e.a, e.b, e.c, e.d);
        mast_runtime_unlock();
    }
}
static int start(uint64_t a) {
    if (ends[0] < 0) {
        if (pipe(ends)) return 0;
        fcntl(ends[1], F_SETFL, O_NONBLOCK);
        fcntl(ends[0], F_SETFD, FD_CLOEXEC);
        fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    }
    record = a;
    pthread_attr_t attributes;
    pthread_t thread;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 0x1000000);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    int error = mast_ios_thread(&thread, &attributes, deliver, 0);
    pthread_attr_destroy(&attributes);
    return !error;
}

// Where things are.

static int64_t bar_of(const Slot *s) { return s->flags & W_TITLED && !s->full_width ? TITLE : 0; }
static Box fit(const Slot *s, int64_t w, int64_t h) {
    // As large as fits, in the middle.
    Box b = { 0, 0, screen_width, screen_height };
    if (w * screen_height > h * screen_width) b.h = h * screen_width / w; else b.w = w * screen_height / h;
    b.x = (screen_width - b.w) / 2;
    b.y = (screen_height - b.h) / 2;
    return b;
}
// The place on the screen of a minimized window: they lie along the bottom.
static Box icon_of(int slot) {
    int n = 0, across = screen_width / ICON;
    if (across < 1) across = 1;
    for (int i = 0; i < slot; i++) n += slots[i].used && slots[i].low;
    return (Box){ n % across * ICON, screen_height - TITLE * (n / across + 1), ICON, TITLE };
}
static int in(Box b, int64_t x, int64_t y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }
static void raise_to(int slot, int front) {
    int at = 0;
    while (at < count && order[at] != slot) at++;
    if (at < count) { memmove(order + at, order + at + 1, sizeof *order * (size_t)(count - at - 1)); count--; }
    // The topmost ones stay in front of the others.
    int lowest = 0, highest = count;
    for (int i = 0; i < count; i++) if (!(slots[order[i]].flags & W_TOPMOST)) lowest = i + 1;
    if (slots[slot].flags & W_TOPMOST) at = front ? highest : lowest; else at = front ? lowest : 0;
    memmove(order + at + 1, order + at, sizeof *order * (size_t)(count - at));
    order[at] = slot;
    count++;
    changed = 1;
}
static void activate(int slot) {
    if (slot >= 0 && slots[slot].flags & W_QUIET) return;
    if (slot == active) return;
    if (active >= 0 && slots[active].id) to_owner(slots[active].owner, EV_ACTIVATE, slots[active].id, 0, 0, 0, 0);
    active = slot;
    if (slot >= 0) to_owner(slots[slot].owner, EV_ACTIVATE, slots[slot].id, 1, 0, 0, 0);
    changed = 1;
}
// The window that has the keyboard has gone: the next one gets it.
static void leave(int slot) {
    if (slot != active) return;
    int next = -1;
    for (int i = count - 1; i >= 0 && next < 0; i--) {
        Slot *s = &slots[order[i]];
        if (order[i] != slot && s->visible && !s->low && !(s->flags & W_QUIET)) next = order[i];
    }
    activate(next);
}
static void place(Slot *s, Box b) {
    int moved = b.x != s->at.x || b.y != s->at.y, sized = b.w != s->at.w || b.h != s->at.h;
    s->at = b;
    if (moved) to_owner(s->owner, EV_MOVE, s->id, (uint64_t)b.x, (uint64_t)b.y, 0, 0);
    if (sized) to_owner(s->owner, EV_RESIZE, s->id, (uint64_t)b.w, (uint64_t)b.h, 0, 0);
    changed = 1;
}
static void zoom(Slot *s, int on) {
    if (s->zoomed == on) return;
    s->zoomed = on;
    if (on) { s->before = s->at; place(s, (Box){ 0, bar_of(s), screen_width, screen_height - bar_of(s) }); }
    else place(s, s->before);
}
// The program hears only of what the person did: of its own it knows, and may have changed its mind since.
static void minimize(int slot, int on, int person) {
    Slot *s = &slots[slot];
    if (s->low == on) return;
    s->low = on;
    if (person) to_owner(s->owner, EV_MINIMIZE, s->id, (uint64_t)on, 0, 0, 0);
    if (on) leave(slot); else { raise_to(slot, 1); activate(slot); }
    changed = 1;
}

// The picture.

static inline uint32_t mix(uint32_t under, uint32_t over, uint32_t alpha) { // over's own alpha is in it already
    uint32_t rest = 255 - alpha, r = 0xFF000000;
    for (int k = 0; k < 24; k += 8) {
        uint32_t v = (over >> k & 255) + ((under >> k & 255) * rest + 127) / 255;
        r |= (v > 255 ? 255 : v) << k;
    }
    return r;
}
static void fill(Box b, uint32_t color) {
    int64_t l = b.x < 0 ? 0 : b.x, t = b.y < 0 ? 0 : b.y, r = b.x + b.w, e = b.y + b.h;
    if (r > screen_width) r = screen_width;
    if (e > screen_height) e = screen_height;
    for (int64_t y = t; y < e; y++) for (int64_t x = l; x < r; x++) picture[y * screen_width + x] = 0xFF000000 | color;
}
// A line of a button's sign, two points wide.
static void slant(int64_t x, int64_t y, int64_t dx, int64_t dy, int n, uint32_t color) {
    for (int i = 0; i < n; i++) fill((Box){ x + dx * i, y + dy * i, 2, 2 }, color);
}
// A part of the window's pixels, clipped to the content's box and the screen.
static void draw_part(const Slot *s, int64_t l, int64_t t, int64_t r, int64_t b) {
    if (l < 0) l = 0;
    if (t < 0) t = 0;
    if (r > s->width) r = s->width;
    if (b > s->height) b = s->height;
    if (r > s->at.w) r = s->at.w;
    if (b > s->at.h) b = s->at.h;
    if (l < -s->at.x) l = -s->at.x;
    if (t < -s->at.y) t = -s->at.y;
    if (r > screen_width - s->at.x) r = screen_width - s->at.x;
    if (b > screen_height - s->at.y) b = screen_height - s->at.y;
    for (int64_t y = t; y < b; y++) {
        const uint32_t *from = s->pixels + y * s->width;
        uint32_t *to = picture + (s->at.y + y) * screen_width + s->at.x;
        if (!s->alphas && s->opacity == 255) { for (int64_t x = l; x < r; x++) to[x] = 0xFF000000 | from[x]; continue; }
        for (int64_t x = l; x < r; x++) {
            uint32_t p = from[x], alpha = s->alphas == 1 ? p >> 24 : 255;
            if (s->alphas == 2 && (p & 0xFFFFFF) == s->key) continue;
            if (s->opacity != 255) {
                uint32_t q = 0;
                for (int k = 0; k < 24; k += 8) q |= (p >> k & 255) * (uint32_t)s->opacity / 255 << k;
                p = q;
                alpha = alpha * (uint32_t)s->opacity / 255;
            }
            to[x] = mix(to[x], p, alpha);
        }
    }
}
static void draw_full(const Slot *s) {
    fill((Box){ 0, 0, screen_width, screen_height }, 0);
    if (!s->pixels) return;
    int64_t w = s->width < s->full_width ? s->width : s->full_width, h = s->height < s->full_height ? s->height : s->full_height;
    Box b = fit(s, s->full_width, s->full_height);
    if (b.w <= 0 || b.h <= 0) return;
    for (int64_t y = 0; y < b.h; y++) {
        int64_t v = y * s->full_height / b.h;
        if (v >= h) break;
        const uint32_t *from = s->pixels + v * s->width;
        uint32_t *to = picture + (b.y + y) * screen_width + b.x;
        uint64_t step = ((uint64_t)s->full_width << 32) / (uint64_t)b.w, u = step / 2;
        for (int64_t x = 0; x < b.w && (int64_t)(u >> 32) < w; x++, u += step) to[x] = 0xFF000000 | from[u >> 32];
    }
}
static void write_title(const Slot *s, Box b, uint32_t color) {
    static CTFontRef font;
    static CGColorSpaceRef space;
    if (!font) { font = CTFontCreateWithName(CFSTR("Helvetica Neue"), 14, 0); space = CGColorSpaceCreateDeviceRGB(); }
    CGContextRef to = font && s->title_length ? CGBitmapContextCreate(picture, (size_t)screen_width, (size_t)screen_height, 8, 4 * (size_t)screen_width, space, kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst) : 0;
    if (!to) return;
    CGGlyph glyphs[128];
    CGSize wide[128];
    CGPoint at[128];
    CTFontGetGlyphsForCharacters(font, s->title, glyphs, s->title_length);
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, glyphs, wide, s->title_length);
    double x = (double)b.x, y = (double)(screen_height - (b.y + b.h / 2)) - 5;
    for (int i = 0; i < s->title_length; i++) { at[i] = CGPointMake(x, y); x += wide[i].width; }
    CGContextClipToRect(to, CGRectMake((double)b.x, (double)(screen_height - b.y - b.h), (double)b.w, (double)b.h));
    CGContextSetTextMatrix(to, CGAffineTransformIdentity);
    CGContextSetRGBFillColor(to, (color >> 16 & 255) / 255.0, (color >> 8 & 255) / 255.0, (color & 255) / 255.0, 1);
    CTFontDrawGlyphs(font, glyphs, at, (size_t)s->title_length, to);
    CGContextRelease(to);
}
static void draw_bar(int slot, Box b) {
    const Slot *s = &slots[slot];
    int on = slot == active;
    uint32_t back = s->colored ? s->color : s->dark ? (on ? 0x2B2B2B : 0x3A3A3A) : on ? 0xDCE6F2 : 0xECECEC;
    uint32_t bright = (back >> 16 & 255) * 3 + (back >> 8 & 255) * 6 + (back & 255);
    uint32_t text = bright > 1280 ? (on ? 0x101010 : 0x808080) : on ? 0xFFFFFF : 0xA0A0A0;
    fill(b, back);
    int64_t right = b.x + b.w, m = b.y + b.h / 2;
    if (s->flags & W_CLOSABLE) { right -= TITLE; slant(right + 10, m - 6, 1, 1, 12, text); slant(right + 21, m - 6, -1, 1, 12, text); }
    if (!s->low) {
        if (s->flags & W_RESIZABLE) {
            right -= TITLE;
            fill((Box){ right + 10, m - 6, 13, 13 }, text);
            fill((Box){ right + 12, m - 4, 9, 9 }, back);
        }
        if (s->flags & W_MINIMIZABLE) { right -= TITLE; fill((Box){ right + 10, m, 13, 2 }, text); }
    }
    write_title(s, (Box){ b.x + 10, b.y, right - b.x - 14, b.h }, text);
}
static void draw(int slot) {
    const Slot *s = &slots[slot];
    if (!s->visible || s->low) return;
    if (s->full_width) { draw_full(s); return; }
    if (bar_of(s)) {
        fill((Box){ s->at.x - 1, s->at.y - TITLE - 1, s->at.w + 2, s->at.h + TITLE + 2 }, 0x707070);
        draw_bar(slot, (Box){ s->at.x, s->at.y - TITLE, s->at.w, TITLE });
        fill(s->at, 0xFFFFFF);
    }
    if (!s->pixels) return;
    if (!s->shaped) { draw_part(s, 0, 0, s->width, s->height); return; }
    for (size_t i = 0; i < s->shapes; i++) { const int64_t *r = s->shape + 4 * i; draw_part(s, r[0], r[1], r[2], r[3]); }
}
const uint32_t *mast_ios_frame(int *width, int *height) {
    pthread_mutex_lock(&lock);
    size_t size = 4 * (size_t)screen_width * (size_t)screen_height;
    if (size > picture_room) { free(picture); picture = malloc(size); picture_room = picture ? size : 0; changed = 1; }
    int new = changed && picture;
    if (new) {
        int first = 0;
        for (int i = 0; i < count; i++) if (slots[order[i]].visible && !slots[order[i]].low && slots[order[i]].full_width) first = i;
        fill((Box){ 0, 0, screen_width, screen_height }, 0x2F5D7C);
        for (int i = first; i < count; i++) draw(order[i]);
        for (int i = 0; i < SLOTS; i++) if (slots[i].used && slots[i].low) draw_bar(i, icon_of(i));
        changed = 0;
        *width = screen_width;
        *height = screen_height;
    }
    pthread_mutex_unlock(&lock);
    return new ? picture : 0;
}
int mast_ios_windows(void) {
    int n = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < count; i++) n += slots[order[i]].visible;
    pthread_mutex_unlock(&lock);
    return n;
}
void mast_ios_screen(int width, int height) {
    if (width < 320 || height < 200 || width > 8192 || height > 8192) return;
    pthread_mutex_lock(&lock);
    next_width = width;
    next_height = height;
    if (!taking()) { screen_width = width; screen_height = height; changed = 1; }
    pthread_mutex_unlock(&lock);
}
static uint64_t through(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
// This and mast_ios_place are asked of the app's desktop, by ios/layers.c of any copy of Mast.
void mast_ios_screen_size(int *width, int *height, int *next_w, int *next_h) {
    int four[4] = { 1024, 768, 1024, 768 };
    through(UI_SIZE, (uint64_t)four, 0, 0, 0);
    *width = four[0]; *height = four[1]; *next_w = four[2]; *next_h = four[3];
}
// Where a part of a window's content is on the screen: x, y, width and height in the program's pixels. 0 if the window
// can't be seen, 2 if it fills the screen, else 1.
int mast_ios_place(uint64_t slot, const int64_t *box, MastLayerPlace *out) { return (int)through(UI_PLACE, slot, (uint64_t)box, (uint64_t)out, 0); }
// With the lock.
static int place_of(int owner, uint64_t slot, const int64_t *box, MastLayerPlace *out) {
    int r = 0;
    const Slot *s = slot && slot <= SLOTS ? &slots[slot - 1] : 0;
    if (s && s->used && s->owner == owner && s->visible && !s->low) {
        double x = s->at.x, y = s->at.y, scale = 1;
        r = 1;
        if (s->full_width) {
            Box b = fit(s, s->full_width, s->full_height);
            x = b.x; y = b.y; scale = (double)b.w / s->full_width;
            r = 2;
        }
        out->x = x + box[0] * scale;
        out->y = y + box[1] * scale;
        out->width = box[2] * scale;
        out->height = box[3] * scale;
    }
    return r;
}
static void empty(Slot *s) {
    free(s->pixels);
    free(s->shape);
    memset(s, 0, sizeof *s);
}

// The pointer.

static int held = -1, holding;      // the window that a press began in; what the press does: one of these
enum { TO_PROGRAM, MOVES, SIZES, NOTHING };
static uint32_t buttons;
static int64_t from_x, from_y, was_x, was_y;
static int64_t at_x = 512, at_y = 384;      // the pointer. A finger takes it along, and a mouse moves it from where it is
static Box from;
static struct { int slot, button; int64_t x, y; struct timespec when; } last = { .slot = -1 };

static void to_its(const Slot *s, int64_t *x, int64_t *y) {
    if (s->full_width) {
        Box b = fit(s, s->full_width, s->full_height);
        *x = (*x - b.x) * s->full_width / (b.w > 0 ? b.w : 1);
        *y = (*y - b.y) * s->full_height / (b.h > 0 ? b.h : 1);
    } else { *x -= s->at.x; *y -= s->at.y; }
}
static void to_program(int slot, uint64_t what, int64_t x, int64_t y) {
    Slot *s = &slots[slot];
    to_its(s, &x, &y);
    to_owner(s->owner, EV_MOUSE, s->id, what, (uint64_t)x, (uint64_t)y, buttons);
}
// The front window at a point, or -1, and the part of it.
static int hit(int64_t x, int64_t y, int *part) {
    *part = TO_PROGRAM;
    for (int i = 0; i < SLOTS; i++) if (slots[i].used && slots[i].low && in(icon_of(i), x, y)) { *part = NOTHING; return i; }
    for (int i = count - 1; i >= 0; i--) {
        Slot *s = &slots[order[i]];
        if (!s->visible || s->low || s->flags & W_THROUGH) continue;
        if (s->full_width) return order[i];
        int64_t bar = bar_of(s);
        if (bar && in((Box){ s->at.x, s->at.y - bar, s->at.w, bar }, x, y)) { *part = MOVES; return order[i]; }
        if (s->flags & W_RESIZABLE && bar && !s->zoomed && in((Box){ s->at.x + s->at.w - GRIP / 2, s->at.y + s->at.h - GRIP / 2, GRIP, GRIP }, x, y)) { *part = SIZES; return order[i]; }
        if (!in(s->at, x, y)) continue;
        if (s->shaped) {
            int inside = 0;
            for (size_t k = 0; k < s->shapes && !inside; k++) { const int64_t *r = s->shape + 4 * k; inside = in((Box){ r[0], r[1], r[2] - r[0], r[3] - r[1] }, x - s->at.x, y - s->at.y); }
            if (!inside) continue;
        }
        return order[i];
    }
    return -1;
}
static void press(int button, int64_t x, int64_t y) {
    int part, slot = hit(x, y, &part);
    if (slot < 0) return;
    Slot *s = &slots[slot];
    if (part == NOTHING) { minimize(slot, 0, 1); return; }
    if (!(s->flags & W_QUIET)) { raise_to(slot, 1); activate(slot); }
    held = slot;
    holding = part;
    from = s->at;
    from_x = x;
    from_y = y;
    if (part == MOVES) {
        int64_t n = (s->at.x + s->at.w - 1 - x) / TITLE;    // which button from the right
        int k = 0;
        holding = NOTHING;
        if (s->flags & W_CLOSABLE && k++ == n) { to_owner(s->owner, EV_CLOSE, s->id, 0, 0, 0, 0); return; }
        if (s->flags & W_RESIZABLE && k++ == n) { zoom(s, !s->zoomed); return; }
        if (s->flags & W_MINIMIZABLE && k++ == n) { minimize(slot, 1, 1); return; }
        holding = s->zoomed ? NOTHING : MOVES;
    }
    if (part != TO_PROGRAM) return;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double since = (double)(now.tv_sec - last.when.tv_sec) + (double)(now.tv_nsec - last.when.tv_nsec) / 1e9;
    int twice = last.slot == slot && last.button == button && since < 0.5 && llabs(x - last.x) < 24 && llabs(y - last.y) < 24;
    last.slot = twice ? -1 : slot;
    last.button = button;
    last.x = x;
    last.y = y;
    last.when = now;
    to_program(slot, 0, x, y);
    buttons |= 16u << button;
    hear(MBI_INPUT_BUTTON, (uint32_t)button - 1, 1, 0, 0);
    to_program(slot, (uint64_t)button + (twice ? 6 : 0), x, y);
}
// What the program in front does with the pointer. It keeps the pointer in a box with ClipCursor, in one of its windows; and it
// puts it somewhere, as one does that turns its view by how far the pointer went from the middle.
static Box clip_box;
static int clip_slot = -1;
static struct timespec placed;
static Box on_screen(const Slot *s, Box b) {
    if (!s->full_width) return b;
    Box f = fit(s, s->full_width, s->full_height);
    return (Box){ f.x + b.x * f.w / s->full_width, f.y + b.y * f.h / s->full_height, b.w * f.w / s->full_width, b.h * f.h / s->full_height };
}
static int64_t between(int64_t v, int64_t least, int64_t most) { return v < least ? least : v > most ? most : v; }
static void go_to(int64_t x, int64_t y) {
    Box b = { 0, 0, screen_width, screen_height };
    if (clip_slot >= 0 && clip_slot == active && clip_box.w > 0 && clip_box.h > 0) b = clip_box;
    at_x = between(x, b.x, b.x + b.w - 1);
    at_y = between(y, b.y, b.y + b.h - 1);
}
// What each copy's program shows as its pointer.
static struct { int number, w, h, hot_x, hot_y; uint64_t shape; uint32_t *pixels; } cursors[MAST_COPIES];
static int cursor_number;
static void no_cursor(int owner) { free(cursors[owner].pixels); memset(&cursors[owner], 0, sizeof cursors[owner]); }
static int is_hidden(int owner) { return cursors[owner].number && !cursors[owner].shape && !cursors[owner].pixels; }
// The view of a program that hides its pointer and puts it back again and again turns by how far a finger went, wherever that
// is, as by a mouse. To any other program a finger is where it is.
static int is_turned(void) {
    if (active < 0 || !is_hidden(slots[active].owner) || !placed.tv_sec) return 0;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)(now.tv_sec - placed.tv_sec) + (double)(now.tv_nsec - placed.tv_nsec) / 1e9 < 0.5;
}
// The pointer is at a point, and a button may have changed.
static void now_at(int what, int button, int64_t x, int64_t y) {
    int part;
    if (what == 1) press(button, x, y);
    else if (held >= 0 && slots[held].used && slots[held].id) {
        Slot *s = &slots[held];
        if (holding == TO_PROGRAM) {
            if (what == 2) { buttons &= ~(16u << button); hear(MBI_INPUT_BUTTON, (uint32_t)button - 1, 0, 0, 0); }
            to_program(held, what == 2 ? (uint64_t)button + 3 : 0, x, y);
        } else if (holding == MOVES) {
            // The bar stays where a finger gets at it.
            Box b = from;
            b.x += x - from_x;
            b.y += y - from_y;
            if (b.y < TITLE) b.y = TITLE;
            if (b.y > screen_height) b.y = screen_height;
            place(s, b);
        } else if (holding == SIZES) {
            Box b = from;
            b.w += x - from_x;
            b.h += y - from_y;
            if (s->most_w && b.w > s->most_w) b.w = s->most_w;
            if (s->most_h && b.h > s->most_h) b.h = s->most_h;
            if (b.w < s->least_w) b.w = s->least_w;
            if (b.h < s->least_h) b.h = s->least_h;
            if (b.w < 120) b.w = 120;
            if (b.h < 20) b.h = 20;
            place(s, b);
        }
    } else if (what == 0) {
        int slot = hit(x, y, &part);
        if (slot >= 0 && part == TO_PROGRAM) to_program(slot, 0, x, y);
    }
    if (what == 2 && !(buttons & ~(16u << button))) { held = -1; buttons = 0; }
}
void mast_ios_pointer(int what, int button, double px, double py) {
    int64_t x = (int64_t)px, y = (int64_t)py;
    if (button < 1 || button > 3) button = 1;
    pthread_mutex_lock(&lock);
    int64_t by_x = what != 1 ? x - was_x : 0, by_y = what != 1 ? y - was_y : 0;
    if (by_x || by_y) hear(MBI_INPUT_MOVE, 0, 0, by_x, by_y);
    was_x = x;
    was_y = y;
    if (is_turned()) go_to(at_x + by_x, at_y + by_y); else { at_x = x; at_y = y; }
    now_at(what, button, at_x, at_y);
    pthread_mutex_unlock(&lock);
}
void mast_ios_mouse(int right, int down) {
    pthread_mutex_lock(&lock);
    if (right || down) {
        hear(MBI_INPUT_MOVE, 0, 0, right, down);
        go_to(at_x + right, at_y + down);
        now_at(0, 1, at_x, at_y);
    }
    pthread_mutex_unlock(&lock);
}
void mast_ios_mouse_button(int button, int down) {
    int part;
    if (button < 1 || button > 5) return;
    pthread_mutex_lock(&lock);
    if (button < 4) now_at(down ? 1 : 2, button, at_x, at_y);
    else {
        int slot = held >= 0 ? held : hit(at_x, at_y, &part);
        hear(MBI_INPUT_BUTTON, (uint32_t)button - 1, down != 0, 0, 0);
        if (down) buttons |= 16u << button; else buttons &= ~(16u << button);
        if (slot >= 0 && slots[slot].id && (held < 0 ? part : holding) == TO_PROGRAM) to_program(slot, (uint64_t)(button == 4 ? 10 : 13) + !down, at_x, at_y);
    }
    pthread_mutex_unlock(&lock);
}
void mast_ios_mouse_wheel(int right, int up) {
    int part;
    pthread_mutex_lock(&lock);
    if (right || up) {
        hear(MBI_INPUT_WHEEL, 0, 0, right, up);
        int slot = hit(at_x, at_y, &part);
        if (slot >= 0 && slots[slot].id && part == TO_PROGRAM) {
            int64_t x = at_x, y = at_y;
            to_its(&slots[slot], &x, &y);
            to_owner(slots[slot].owner, EV_WHEEL, slots[slot].id, (uint32_t)x | (uint64_t)(uint32_t)y << 32, (uint32_t)up | (uint64_t)(uint32_t)-right << 32, buttons, 0);
        }
    }
    pthread_mutex_unlock(&lock);
}
// The pointers of ours: # is black and + white.
static const char *const arrow[] = {
    "#", "##", "#+#", "#++#", "#+++#", "#++++#", "#+++++#", "#++++++#", "#+++++++#", "#++++++++#", "#+++++#####", "#++#++#", "#+# #++#", "##  #++#", "#    #++#", "     #++#", "      ##", 0 };
static const char *const beam[] = {
    "### ###", "#++#++#", "###+###", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "  #+#", "###+###", "#++#++#", "### ###", 0 };
static const char *const cross[] = {
    "       ###", "       #+#", "       #+#", "       #+#", "       #+#", "       #+#", "       ###", "####### # #######", "#+++++# # #+++++#", "####### # #######",
    "       ###", "       #+#", "       #+#", "       #+#", "       #+#", "       #+#", "       ###", 0 };
int mast_ios_cursor(MastCursor *to) {
    static uint32_t drawn[24 * 24];
    pthread_mutex_lock(&lock);
    int part, slot = held >= 0 && holding == TO_PROGRAM ? held : hit(at_x, at_y, &part), its = slot >= 0 && (held >= 0 ? holding : part) == TO_PROGRAM ? slots[slot].owner : -1;
    to->x = (int)at_x;
    to->y = (int)at_y;
    int shown = its < 0 || !is_hidden(its), number = to->number;
    if (shown && its >= 0 && cursors[its].pixels) {
        to->number = cursors[its].number;
        to->pixels = cursors[its].pixels;
        to->width = cursors[its].w; to->height = cursors[its].h;
        to->hot_x = cursors[its].hot_x; to->hot_y = cursors[its].hot_y;
    } else if (shown) {
        uint64_t shape = its >= 0 ? cursors[its].shape : 0;
        const char *const *from = shape == 32513 ? beam : shape == 32515 ? cross : arrow;
        to->number = from == beam ? -2 : from == cross ? -3 : -1;
        if (to->number != number) {
            memset(drawn, 0, sizeof drawn);
            for (int y = 0; from[y]; y++) for (int x = 0; from[y][x]; x++) if (from[y][x] != ' ') drawn[24 * y + x] = from[y][x] == '#' ? 0xFF000000 : 0xFFFFFFFF;
        }
        to->pixels = drawn;
        to->width = to->height = 24;
        to->hot_x = from == beam ? 3 : from == cross ? 8 : 0;
        to->hot_y = from == arrow ? 0 : 8;
    }
    // The pixels are the caller's until it asks again, and the program may have others by then.
    if (shown && to->number != number) {
        static uint32_t *copy;
        size_t size = 4 * (size_t)to->width * (size_t)to->height;
        free(copy);
        copy = malloc(size);
        if (copy) memcpy(copy, to->pixels, size);
        to->pixels = copy;
    } else to->pixels = 0;
    pthread_mutex_unlock(&lock);
    return shown;
}

// Keys.

// Those of a US keyboard's places, by their USB usages from 4 on: Windows' virtual key, and the scan code, with 0x100 for
// the prefix E0.
static const uint8_t usage_vk[] = {
    'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z',
    '1','2','3','4','5','6','7','8','9','0', 0x0D,0x1B,0x08,0x09,0x20, 0xBD,0xBB,0xDB,0xDD,0xDC,0xDC,0xBA,0xDE,0xC0,0xBC,0xBE,0xBF, 0x14,
    0x70,0x71,0x72,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x7B, 0x2C,0x91,0x13,0x2D,0x24,0x21,0x2E,0x23,0x22,0x27,0x25,0x28,0x26,
    0x90,0x6F,0x6A,0x6D,0x6B,0x0D,0x61,0x62,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x60,0x6E, 0xE2,0x5D
};
static const uint16_t usage_scan[] = {
    0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C,
    0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B, 0x1C,0x01,0x0E,0x0F,0x39, 0x0C,0x0D,0x1A,0x1B,0x2B,0x2B,0x27,0x28,0x29,0x33,0x34,0x35, 0x3A,
    0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x41,0x42,0x43,0x44,0x57,0x58, 0x137,0x46,0x45,0x152,0x147,0x149,0x153,0x14F,0x151,0x14D,0x14B,0x150,0x148,
    0x145,0x135,0x37,0x4A,0x4E,0x11C,0x4F,0x50,0x51,0x4B,0x4C,0x4D,0x47,0x48,0x49,0x52,0x53, 0x56,0x15D
};
// From usage 0xE0 on: left control, shift, alt and Windows, and the right ones.
static const uint8_t side_vk[] = { 0x11, 0x10, 0x12, 0x5B, 0x11, 0x10, 0x12, 0x5C };
static const uint16_t side_scan[] = { 0x1D, 0x2A, 0x38, 0x15B, 0x11D, 0x36, 0x138, 0x15C };

static void key(uint64_t vk, uint64_t scan, uint64_t how, uint64_t character, uint64_t modifiers) {
    touched = now_ms();
    // The runtime gets the virtual key too, and one that is held again and again.
    if (raw && scan) to_owner(raw_owner, EV_RAW, 0, MBI_INPUT_KEY, scan | (uint64_t)(how != 0) << 32, vk, 0);
    if (scan && how != 2) mast_ios_hear(MBI_INPUT_KEY, (uint32_t)scan, how != 0, 0, 0);
    if (active >= 0 && slots[active].id) to_owner(slots[active].owner, EV_KEY, slots[active].id, vk | scan << 16, how, character, modifiers | buttons);
}
void mast_ios_key(int usage, int down, int again, uint16_t character, int modifiers) {
    uint64_t vk = 0, scan = 0;
    if (usage >= 4 && usage < 4 + (int)sizeof usage_vk) { vk = usage_vk[usage - 4]; scan = usage_scan[usage - 4]; }
    if (usage >= 0xE0 && usage < 0xE8) { vk = side_vk[usage - 0xE0]; scan = side_scan[usage - 0xE0]; character = 0; }
    if (!vk) return;
    if (vk == 0x0D) character = 13;
    if (vk == 0x08) character = 8;
    if (character >= 0xF700 && character < 0xF900) character = 0; // Apple's for keys without one
    pthread_mutex_lock(&lock);
    key(vk, scan, !down ? 0 : again ? 2 : 1, down ? character : 0, (uint64_t)modifiers & 7);
    pthread_mutex_unlock(&lock);
}
void mast_ios_type(uint16_t character) {
    static const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\33\b\t -=[]\\\0;'`,./";
    static const char shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\0\0\0\0\0_+{}|\0:\"~<>?";
    uint64_t vk = 0xFF, scan = 0, shift = 0; // no key of Windows', for one without a key
    if (character == '\r') character = '\n';
    for (size_t i = 0; character && character < 128 && i < sizeof plain - 1; i++) {
        if (plain[i] != character && shifted[i] != character) continue;
        shift = plain[i] != character;
        vk = usage_vk[i];
        scan = usage_scan[i];
        break;
    }
    if (character == '\n') character = '\r';
    pthread_mutex_lock(&lock);
    if (shift) key(0x10, 0x2A, 1, 0, 1);
    key(vk, scan, 1, 1ull << 33 | character, shift);
    key(vk, scan, 0, 0, shift);
    if (shift) key(0x10, 0x2A, 0, 0, 0);
    pthread_mutex_unlock(&lock);
}

// Message boxes. The record is the runtime's: the texts, MessageBox's type, and where the answer goes.

typedef struct { uint64_t title, title_length, text, text_length, type, answer; } Alert;
static const struct { int count; const char *names[3]; uint8_t ids[3]; } boxes[7] = {
    { 1, { "OK" }, { 1 } }, { 2, { "OK", "Cancel" }, { 1, 2 } }, { 3, { "Abort", "Retry", "Ignore" }, { 3, 4, 5 } }, { 3, { "Yes", "No", "Cancel" }, { 6, 7, 2 } },
    { 2, { "Yes", "No" }, { 6, 7 } }, { 2, { "Retry", "Cancel" }, { 4, 2 } }, { 3, { "Cancel", "Try Again", "Continue" }, { 2, 10, 11 } }
};
typedef struct { MastQuestion shown; int number, kind, owner; volatile int answer; uint16_t texts[]; } Asked;
static Asked *asked;    // one at a time, as with modal windows; another thread's waits for its turn
static int asked_last;

static uint64_t ask(Alert *a) {
    size_t n = a->title ? a->title_length : 0, m = a->text ? a->text_length : 0;
    int kind = (int)(a->type & 15);
    if (kind > 6) kind = 0;
    int normal = (int)(a->type >> 8 & 15);
    if (normal >= boxes[kind].count) normal = 0;
    mast_ios_busy();
    Asked *q = calloc(1, sizeof *q + 2 * (n + m + 1));
    if (!q) { mast_ios_free_to_stop(); return a->answer = boxes[kind].ids[normal]; }
    if (n) memcpy(q->texts, (const void *)a->title, 2 * n);
    if (m) memcpy(q->texts + n, (const void *)a->text, 2 * m);
    q->shown = (MastQuestion){ q->texts, q->texts + n, (long)n, (long)m, boxes[kind].count, normal, { boxes[kind].names[0], boxes[kind].names[1], boxes[kind].names[2] } };
    q->kind = kind;
    q->answer = -1;
    mast_runtime_unlock();
    int in = 0, answer = -1;
    while (answer < 0) {
        answer = (int)through(UI_ASK, (uint64_t)q, (uint64_t)&in, 0, 0) - 1;
        if (answer >= 0) break;
        // Here the program can end. What was asked is taken back then.
        mast_ios_free_to_stop();
        nanosleep(&(struct timespec){ 0, 10000000 }, 0);
        mast_ios_busy();
    }
    free(q);
    mast_ios_free_to_stop();
    mast_runtime_lock();
    return a->answer = boxes[kind].ids[answer];
}
int mast_ios_question(MastQuestion *to) {
    pthread_mutex_lock(&lock);
    int number = asked && asked->answer < 0 ? asked->number : 0;
    if (number) *to = asked->shown;
    pthread_mutex_unlock(&lock);
    return number;
}
void mast_ios_answer(int number, int button) {
    pthread_mutex_lock(&lock);
    if (asked && asked->number == number && asked->answer < 0 && button >= 0 && button < asked->shown.buttons) asked->answer = button;
    pthread_mutex_unlock(&lock);
}

// UI_SOON: the window hears of it a frame later, if the program and the window are still there.
typedef struct { uint64_t id; int turn, owner; } Soon;
static void soon(void *given) {
    Soon n = *(Soon *)given;
    free(given);
    pthread_mutex_lock(&lock);
    if (takes[n.owner] && n.turn == turns[n.owner]) for (int i = 0; i < SLOTS; i++) if (slots[i].used && slots[i].owner == n.owner && slots[i].id == n.id) { to_owner(n.owner, EV_SOON, n.id, 0, 0, 0, 0); break; }
    pthread_mutex_unlock(&lock);
}
// What one copy's program had, in the app's. The screen is as it was asked to be once no program is left.
static void clear_of(int owner) {
    takes[owner] = 0;
    turns[owner]++;
    if (asked && asked->owner == owner) { free(asked); asked = 0; }
    int kept = 0;
    for (int i = 0; i < count; i++) if (slots[order[i]].owner != owner) order[kept++] = order[i];
    count = kept;
    for (int i = 0; i < SLOTS; i++) if (slots[i].used && slots[i].owner == owner) {
        if (active == i) active = -1;
        if (held == i) { held = -1; buttons = 0; }
        if (last.slot == i) last.slot = -1;
        empty(&slots[i]);
    }
    if (raw_owner == owner) raw = 0;
    no_cursor(owner);
    if (clip_slot >= 0 && !slots[clip_slot].used) clip_slot = -1;
    if (!taking() && !count) {
        active = held = last.slot = -1;
        buttons = 0;
        raw = 0;
        screen_width = next_width;
        screen_height = next_height;
    }
    changed = 1;
}
void mast_ios_clear_desktop(void) {
    through(UI_CLEAR, 0, 0, 0, 0);
    pthread_mutex_lock(&lock);
    record = 0;
    if (ends[0] >= 0) {
        // What the program didn't take.
        char some[4096];
        fcntl(ends[0], F_SETFL, O_NONBLOCK);
        while (read(ends[0], some, sizeof some) > 0) {}
        fcntl(ends[0], F_SETFL, 0);
    }
    pthread_mutex_unlock(&lock);
}

static uint64_t to_slot(uint64_t what, Slot *s, int i, uint64_t b, uint64_t c, uint64_t d) {
    switch (what) {
    case UI_WINDOW_SHOW:
        switch (b) {
        case 0: s->visible = 0; leave(i); break;
        case 1: case 2: if (!s->visible) raise_to(i, 1); s->visible = 1; if (b == 1) { raise_to(i, 1); activate(i); } break;
        case 3: minimize(i, 1, 0); break;
        case 4: s->visible = 1; zoom(s, 1); raise_to(i, 1); activate(i); break;
        case 5: if (s->low) minimize(i, 0, 0); else zoom(s, 0); break;
        }
        break;
    case UI_WINDOW_FRAME:
        s->at = (Box){ (int32_t)b, (int32_t)(b >> 32), (int32_t)c, (int32_t)(c >> 32) };
        break;
    case UI_WINDOW_STYLE:
        d = s->flags ^ b;
        s->flags = b;
        if (d & W_TOPMOST) raise_to(i, 1);
        break;
    case UI_WINDOW_TITLE:
        s->title_length = c < 128 ? (int)c : 128;
        memcpy(s->title, (const void *)b, 2 * (size_t)s->title_length);
        break;
    case UI_WINDOW_ORDER: raise_to(i, b != 0); break;
    case UI_WINDOW_DESTROY: {
        s->id = 0;
        leave(i);
        int at = 0;
        while (at < count && order[at] != i) at++;
        if (at < count) { memmove(order + at, order + at + 1, sizeof *order * (size_t)(count - at - 1)); count--; }
        if (held == i) { held = -1; buttons = 0; }
        if (last.slot == i) last.slot = -1;
        empty(s);
        break;
    }
    case UI_PRESENT: {
        int64_t w = (uint32_t)c, h = (uint32_t)(c >> 32);
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return 0;
        if (w != s->width || h != s->height) {
            uint32_t *p = realloc(s->pixels, 4 * (size_t)w * (size_t)h);
            if (!p) return 0;
            s->pixels = p;
            s->width = w;
            s->height = h;
        }
        for (int64_t y = 0; y < h; y++) memcpy(s->pixels + y * w, (const char *)b + y * (int64_t)d, 4 * (size_t)w);
        break;
    }
    case UI_ACTIVATE: if (s->visible) { raise_to(i, 1); activate(i); } break;
    // With c it is for the Mac's log alone.
    case UI_FULL: if (c) break; s->full_width = (int64_t)(b & 0xFFFFFFFF); s->full_height = (int64_t)(b >> 32); if (!s->full_height) s->full_width = 0; break;
    case UI_LIMITS:
        s->least_w = (int32_t)b; s->least_h = (int32_t)(b >> 32);
        s->most_w = (int32_t)c; s->most_h = (int32_t)(c >> 32);
        break;
    case UI_LOOK: s->dark = b != 0; s->colored = c != 0; s->color = (uint32_t)d & 0xFFFFFF; break;
    case UI_ALPHA: s->opacity = (int)(b & 255); s->alphas = (int)c; s->key = (uint32_t)d & 0xFFFFFF; break;
    case UI_SHAPE: {
        int64_t *shape = c ? malloc(32 * c) : 0;
        if (shape) memcpy(shape, (const void *)b, 32 * c);
        free(s->shape);
        s->shape = shape;
        s->shapes = shape ? c : 0;
        s->shaped = d != 0;
        break;
    }
    }
    changed = 1;
    return 1;
}
// The desktop, for the program of one copy of Mast. This is the app's: a copy asks for it through ios/shared.h.
uint64_t mast_ios_ui(int owner, uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    if (what == MAST_UI_NATIVE) return mast_ios_native_dispatch(owner, (const MastNativeCall *)a);
    uint64_t r = 0;
    MastNativeCall notify = {0};
    if (owner < 0 || owner >= MAST_COPIES) return 0;
    pthread_mutex_lock(&lock);
    switch (what) {
    // A copy has its own pipe and its own thread for events, and has started them before this.
    case UI_START: r = owner ? 1 : (uint64_t)start(a); takes[owner] = r != 0; break;
    case UI_CLEAR: clear_of(owner); r = 1; break;
    case UI_PLACE: r = (uint64_t)place_of(owner, a, (const int64_t *)b, (MastLayerPlace *)c); break;
    case UI_SIZE: { int *o = (int *)a; o[0] = screen_width; o[1] = screen_height; o[2] = next_width; o[3] = next_height; r = 1; break; }
    // A question's turn: a is what is asked, b whether it is shown already. One more than the answer, once there is one.
    case UI_ASK: {
        Asked *q = (Asked *)a;
        int *in = (int *)b;
        if (!*in && !asked) { asked = q; q->owner = owner; q->number = ++asked_last; *in = 1; }
        if (*in && q->answer >= 0) { r = (uint64_t)q->answer + 1; asked = 0; }
        break;
    }
    case UI_SCREEN: {
        int64_t *o = (int64_t *)a;
        o[0] = screen_width; o[1] = screen_height; o[2] = o[3] = 0; o[4] = TITLE; o[5] = 1;
        r = 1;
        break;
    }
    case UI_WINDOW_NEW: {
        int i = 0;
        while (i < SLOTS && slots[i].used) i++;
        if (i == SLOTS) break;
        slots[i] = (Slot){ .used = 1, .owner = owner, .id = a, .flags = d, .opacity = 255, .at = { (int32_t)b, (int32_t)(b >> 32), (int32_t)c, (int32_t)(c >> 32) } };
        raise_to(i, 1);
        r = (uint64_t)i + 1;
        notify = (MastNativeCall){.group = MAST_NATIVE_UI, .what = 2, .a = a};
        break;
    }
    case UI_WINDOW_SHOW: case UI_WINDOW_FRAME: case UI_WINDOW_TITLE: case UI_WINDOW_DESTROY: case UI_PRESENT: case UI_ACTIVATE:
    case UI_WINDOW_ORDER: case UI_WINDOW_STYLE: case UI_FULL: case UI_LIMITS: case UI_LOOK: case UI_ALPHA: case UI_SHAPE:
        if (a && a <= SLOTS && slots[a - 1].used && slots[a - 1].owner == owner) {
            if (what == UI_WINDOW_DESTROY) notify = (MastNativeCall){.group = MAST_NATIVE_UI, .what = 6, .a = slots[a - 1].id};
            r = to_slot(what, &slots[a - 1], (int)a - 1, b, c, d);
        }
        break;
    // Between programs of the app's only; iOS's own clipboard comes with the keyboard.
    case UI_CLIP_SET: {
        uint16_t *text = a && b ? malloc(2 * b) : 0;
        if (text) memcpy(text, (const void *)a, 2 * b);
        free(clip);
        clip = text;
        clip_length = text ? b : 0;
        r = ++clip_count;
        break;
    }
    case UI_SOON: {
        Soon *n = a && a <= SLOTS && slots[a - 1].used && slots[a - 1].owner == owner ? malloc(sizeof *n) : 0;
        if (!n) break;
        *n = (Soon){slots[a - 1].id, turns[owner], owner};
        dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 60), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), n, soon);
        r = 1;
        break;
    }
    case UI_CLIP_GET: if (a && b && clip) memcpy((void *)a, clip, 2 * (b < clip_length ? b : clip_length)); r = clip_length; break;
    case UI_CLIP_COUNT: r = clip_count; break;
    case UI_RAW: raw = a != 0; raw_owner = owner; r = 1; break;
    // a is one of IDC_'s numbers, or 0 for none. The pointer is drawn for a mouse, see mast_ios_cursor.
    case UI_CURSOR: no_cursor(owner); cursors[owner].shape = a; cursors[owner].number = ++cursor_number; r = 1; break;
    // a: 32-bit pixels of premultiplied alpha; b: width | height << 32; c: hot spot x | y << 32. Of an animated one it is the first.
    case UI_CURSOR_IMAGE: {
        uint64_t w = b & 0xFFFFFFFF, h = b >> 32;
        uint32_t *copy = a && w && h && w <= 256 && h <= 256 ? malloc(4 * w * h) : 0;
        if (!copy) break;
        memcpy(copy, (const void *)a, 4 * w * h);
        no_cursor(owner);
        cursors[owner].pixels = copy;
        cursors[owner].w = (int)w; cursors[owner].h = (int)h;
        cursors[owner].hot_x = (int)(c & 0xFFFFFFFF); cursors[owner].hot_y = (int)(c >> 32);
        cursors[owner].number = ++cursor_number;
        r = 1;
        break;
    }
    // SetCursorPos, which counts from the program in front.
    case UI_CURSOR_PLACE: {
        r = 1;
        if (active < 0 || slots[active].owner != owner) break;
        Box to = on_screen(&slots[active], (Box){ (int64_t)a, (int64_t)b, 1, 1 });
        go_to(to.x, to.y);
        clock_gettime(CLOCK_MONOTONIC, &placed);
        break;
    }
    // ClipCursor. a: one more than the slot of the program's window that is active, or 0 for none; b and c: the corner of the
    // box and its size, x | y << 32.
    case UI_CURSOR_CLIP: {
        r = 1;
        if (!a) { if (clip_slot >= 0 && slots[clip_slot].owner == owner) clip_slot = -1; break; }
        if (a > SLOTS || !slots[a - 1].used || slots[a - 1].owner != owner) break;
        clip_slot = (int)a - 1;
        clip_box = on_screen(&slots[clip_slot], (Box){ (int32_t)(uint32_t)b, (int32_t)(b >> 32), (uint32_t)c, (int64_t)(c >> 32) });
        break;
    }
    case UI_IDLE: r = touched ? now_ms() - touched : 0; break;
    // The screen stays on.
    case UI_BEEP: case UI_AWAKE: case UI_TICK: r = 1; break;
    }
    pthread_mutex_unlock(&lock);
    if (notify.group) mast_ios_native_dispatch(owner, &notify);
    return r;
}
static uint64_t through(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    return mast_ios_shared->ui(mast_ios_copy, what, a, b, c, d);
}
uint64_t mast_ui(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    if (what == UI_PANEL || what == 63 || what == 67) {
        if (what == UI_PANEL) { mast_runtime_unlock(); mast_ios_busy(); }
        uint64_t result = mast_ios_native_call(MAST_NATIVE_UI, what, a, b, c, d, e, f);
        if (what == UI_PANEL) { mast_ios_free_to_stop(); mast_runtime_lock(); }
        return result;
    }
    if (what == UI_ALERT) return ask((Alert *)a);
    if (what == UI_MODE) return mast_bridge_mode(a, (uint64_t *)b, c);
    if (what >= UI_CLEAR) return 0;
    if (what == UI_START && mast_ios_copy) {
        pthread_mutex_lock(&lock);
        int started = start(a);
        pthread_mutex_unlock(&lock);
        if (!started) return 0;
    }
    return through(what, a, b, c, d);
}
