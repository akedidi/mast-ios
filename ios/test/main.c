// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// main CONTAINER RESOURCES PROGRAM [ARGUMENTS] [+ PROGRAM [ARGUMENTS]]...: runs one program after another with ios/entry.c, in
// place of an app. The last one's exit code is this one's, and how they ran goes to standard error. After each, the app has to have as
// many descriptors open as after the first one, and from the first window on two more, the pipe of ios/desktop.c. A program with a window
// finds a person here: see ios/test/windowed.c.

#include "ios/desktop.h"
#include "ios/ios.h"
#include "ios/jit.h"
#include "ios/layers.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int descriptors(void) {
    int n = 0;
    for (int i = 0; i < 4096; i++) n += fcntl(i, F_GETFD) != -1;
    return n;
}

// Layers that are nothing but a count of who has them.
static int there;
static void *make(int width, int height) { int *l = malloc(sizeof *l); there++; *l = 1; return l; }
static void configure(void *layer, const mbi_layer_config *config) {}
static void keep(void *layer) { __atomic_add_fetch((int *)layer, 1, __ATOMIC_SEQ_CST); }
static void let_go(void *layer) { __atomic_sub_fetch((int *)layer, 1, __ATOMIC_SEQ_CST); }
static uint64_t gpu(void) { return 1; }
static const MastLayerKind kind = {make, configure, keep, let_go, gpu, 0};
static MastLayerPlace seen;
static void see(void *layer, const MastLayerPlace *place) { seen = *place; if (place->gone) there--; }

// The person: waits for what the screen has to show, does something, and waits for what comes of it.
static uint32_t color_at(int x, int y) {
    static const uint32_t *picture;
    static int width, height;
    const uint32_t *new = mast_ios_frame(&width, &height);
    if (new) picture = new;
    return picture ? picture[y * width + x] : 0;
}
#define UNTIL(what) for (int i_ = 0; !(what); i_++) { if (i_ == 6000) { fprintf(stderr, "main: the person waits for %s\n", #what); _exit(124); } usleep(5000); }
static void *person(void *unused) {
    UNTIL(color_at(250, 250) == 0xFFCC0000)
    if (color_at(110, 80) == color_at(20, 20)) fprintf(stderr, "main: the window has no title bar\n");
    mast_ios_layers(see);
    if (!seen.visible || seen.x != 100 || seen.y != 100 || seen.width != 300 || seen.height != 200)
        fprintf(stderr, "main: the layer is at %g, %g, %g x %g, visible %d\n", seen.x, seen.y, seen.width, seen.height, seen.visible);
    mast_ios_pointer(1, 1, 150, 160);
    mast_ios_pointer(2, 1, 150, 160);
    UNTIL(color_at(250, 250) == 0xFF00CC00)
    mast_ios_mouse(10, 0);
    mast_ios_mouse_wheel(0, -120);
    mast_ios_key(0x04, 1, 0, 'a', 0);
    mast_ios_key(0x04, 0, 0, 0, 0);
    mast_ios_type('M');
    MastQuestion q;
    int number;
    UNTIL(number = mast_ios_question(&q))
    if (q.text_length != 6 || q.text[0] != 'G' || q.buttons != 2 || strcmp(q.names[1], "No")) fprintf(stderr, "main: another question\n");
    mast_ios_answer(number, 1);
    UNTIL(color_at(250, 250) == 0xFF0000CC)
    // By its title bar, and then the button at the bar's end.
    mast_ios_pointer(1, 1, 150, 90);
    mast_ios_pointer(0, 1, 160, 95);
    mast_ios_pointer(2, 1, 170, 100);
    UNTIL(color_at(415, 305) == 0xFF0000CC)
    mast_ios_pointer(1, 1, 410, 96);
    mast_ios_pointer(2, 1, 410, 96);
    return 0;
}

int main(int count, char **arguments) {
    if (count < 4) return 2;
    int status = 0, open = 0, pipe = 0;
    mast_ios_layer_kind(&kind);
    for (int at = 3; at < count;) {
        int more = 1;
        while (at + more < count && strcmp(arguments[at + more], "+")) more++;
        pthread_t someone;
        int windows = strstr(arguments[at], "windowed") && !pthread_create(&someone, 0, person, 0);
        int error = mast_ios_run(arguments[1], arguments[2], arguments[at], more - 1, (const char *const *)arguments + at + 1, &status);
        if (error) { fprintf(stderr, "main: error %d\n", error); return 125; }
        if (mast_ios_others()) { fprintf(stderr, "main: %d programs run that others started\n", mast_ios_others()); return 125; }
        if (windows) pthread_join(someone, 0);
        mast_ios_layers(see);
        if (there || mast_ios_windows()) { fprintf(stderr, "main: %d layers and %d windows are left\n", there, mast_ios_windows()); return 125; }
        if (windows) pipe = 2;
        int now = descriptors() - pipe;
        if (open && now != open) { fprintf(stderr, "main: %d descriptors are open, and %d were\n", now, open); return 125; }
        open = now;
        at += more + 1;
    }
    int why = mast_ios_get_jit();
    if (why) fprintf(stderr, "main: interpreted, %d in ios/jit.h\n", why);
    else fprintf(stderr, "main: translated, %u accesses across 16 bytes\n", mast_ios_crossings());
    return status;
}
