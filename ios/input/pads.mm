// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// bridges/input/pads.mm for an app that runs several programs, each with a library of this engine. A controller has one
// valueChangedHandler for the whole app, so the program that asked last would be the only one that hears of its buttons: a
// launcher would have none after its game. Here that handler tells all of them.
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>
#include <atomic>
#include <unistd.h>
#include <vector>

using MastChange = void (^)(GCExtendedGamepad *, GCControllerElement *);
static NSString *const changed = @"MastControllerChanged";
static std::vector<id> watches;                 // what this program hears of
static std::atomic<int> inside;                 // how many threads tell it now
static std::atomic<bool> gone;

struct MastHandler {
    GCExtendedGamepad *pad;
    MastChange operator=(MastChange own) {
        watches.push_back([NSNotificationCenter.defaultCenter addObserverForName:changed object:pad queue:nil usingBlock:^(NSNotification *n) {
            inside++;
            if (!gone) own(n.object, nil);
            inside--;
        }]);
        return ^(GCExtendedGamepad *p, GCControllerElement *) { [NSNotificationCenter.defaultCenter postNotificationName:changed object:p]; };
    }
};
#define valueChangedHandler valueChangedHandler = MastHandler{g}
#include "../../bridges/input/pads.mm"
#undef valueChangedHandler

// The end of this library after its program: see ios/ends.c. Nothing of the system's calls into it from here on.
// Drain input callbacks while the guest's host services are still available.
// A forced return to the library must do this before stopping guest threads.
namespace hid { void leave(); }
void setup_leave();
extern "C" __attribute__((visibility("default"))) void mast_engine_quiesce(void) {
    hid::leave();
    pads::leave();
    setup_leave();
}
extern "C" int mast_engine_over(void) {
    @autoreleasepool {
        mast_engine_quiesce();
        NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
        for (id w : watches) [center removeObserver:w];
        if (pads::arrivals) [center removeObserver:pads::arrivals];
        if (pads::departures) [center removeObserver:pads::departures];
        gone = true;
        for (int i = 0; inside; i++) { if (i == 400) return 0; usleep(5000); }
        if (pads::queue) dispatch_sync(pads::queue, ^{});
        // The motors stop as they are let go of.
        for (auto &p : pads::all) p = {};
        watches.clear();
        pads::arrivals = pads::departures = nil;
    }
    return 1;
}
