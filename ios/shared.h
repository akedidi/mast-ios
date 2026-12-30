// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// Several Windows programs at a time. iOS gives an app one process, so each program that another one starts runs in a copy of Mast:
// the same code once more, as a library with its own state of the runtime's, its own threads and its own memory for the program.
// What there is only once is the app's: which programs run and the numbers that stand for their processes, in ios/broker.c, the
// memory for translated code, in ios/jit.c, and the signal that stops a thread, in ios/threads.c. A copy asks for it through this
// table. The app itself is copy 0 and uses the same one.

#include <pthread.h>
#include <stdint.h>
#include <sys/types.h>

#define MAST_COPIES 8    // with the app's own; ios/build.sh makes the other seven
#define MAST_HANDED 256  // the descriptors that a program can be started with have numbers below this, see ios/held.c

struct MastEvent;      // ios/desktop.h
struct MastLayerPlace; // ios/layers.h, and the next
struct MastLayerKind;

// Same row as host/sockets.c and runtime/src/net_more.rt.
typedef struct {
    uint32_t owner, family, state, local_port, remote_port, scope;
    uint8_t local[16], remote[16];
} MastSocketRow;

typedef struct MastShared {
    pthread_key_t key; // of a program's threads
    // posix_spawn, waitpid, kill and getpid among the programs. descriptors[i] is what the new one has as i, or -1.
    int (*spawn)(int copy, int *id, char *const *arguments, char *const *environment, const int *descriptors);
    int (*wait)(int id, int *status, int options);
    int (*kill)(int id, int number);
    int (*id)(int copy);
    // When that program ends, sets *flag to 1, adds one to *word and wakes who sleeps there, unless this copy's own has ended before.
    void (*tell_end)(int copy, int id, uint32_t *flag, uint32_t *word);
    // This copy's program has stopped, and what it has goes next. Then all of it is gone.
    void (*stopped)(int copy);
    void (*ended)(int copy, int status);
    // A part of the memory for translated code, until it is given back: where it runs, how far from there it is written and its size. 0
    // if there is none.
    uint64_t (*code)(int copy, uint64_t *at, uint64_t *across);
    void (*code_back)(int copy);
    // Binds or connects a local socket of this program's, whose path may be too long for its address. Then who is at the other end of
    // one, for which the system would name the app: `meets` says that it is that program, accept gave `accepted` one, and `peer` tells
    // the program's number, or 0.
    int (*reach)(int id, int fd, const char *path, int connects);
    void (*meets)(int fd, int id);
    void (*accepted)(int fd);
    // The library of an engine that this program has for as long as it runs, or 0. As it ends, its threads that wait in an engine are woken
    // and call `end`, which ends them, and then its engines are the next program's: see ios/bridges.c.
    void *(*engine)(int copy, const char *name);
    void (*engines_leave)(int copy, void (*end)(void));
    void (*engines_back)(int copy);
    int (*peer)(int fd);
    // The screen, ios/desktop.c, for host/ui.m's mast_ui, and how the app makes layers, ios/layers.h, or 0.
    uint64_t (*ui)(int copy, uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
    const struct MastLayerKind *kind;
    uint64_t (*sockets)(int id, int udp, MastSocketRow *rows, uint64_t most);
} MastShared;

// What the app calls in a copy.
typedef struct {
    // Starts the program, whose number is `id`, and has the descriptors from then on: 0, or an error's number and it has none.
    int (*begin)(int id, char *const *arguments, char *const *environment, const int *descriptors);
    // Ends that one from outside, as a signal does.
    void (*end)(int id, int number);
    // What the person did in a window of its program, and for its bridges what ios/layers.h says.
    void (*event)(const struct MastEvent *event);
    void (*layers)(void (*each)(void *layer, const struct MastLayerPlace *place));
    void (*refreshed)(uint64_t time, int rate);
    void (*hear)(uint32_t kind, uint32_t code, uint32_t down, int32_t x, int32_t y);
    int (*kept)(uint32_t devices);
    int (*native_event)(const struct MastEvent *event);
    uint64_t (*sockets)(int udp, MastSocketRow *rows, uint64_t most);
} MastCopy;

extern const MastShared *mast_ios_shared;
extern int mast_ios_copy;
extern MastShared mast_ios_table; // the app's: ios/broker.c
extern const MastCopy mast_ios_own; // ios/entry.c
const MastCopy *mast_ios_calls(int copy); // ios/broker.c, for the app: 0 if that copy wasn't loaded
// The one function of a copy that is seen from outside.
void mast_ios_join(const MastShared *shared, int copy, MastCopy *to);

int mast_ios_first(int *id);       // the app starts a program itself: its number
unsigned mast_ios_take_code(void); // ios/jit.c: this copy's program gets its part, of so many megabytes for the translator
void mast_ios_leave_code(void);
uint64_t mast_ios_code_part(int copy, uint64_t *at, uint64_t *across);
void mast_ios_code_back(int copy);
int mast_ios_reach(int id, int fd, const char *path, int connects); // ios/sockets.c
void mast_ios_meets(int fd, int id);
void mast_ios_accepted(int fd);
int mast_ios_peer(int fd);
int mast_ios_socket_row(int fd, int udp, MastSocketRow *row);
uint64_t mast_ios_socket_rows(int udp, MastSocketRow *rows, uint64_t most);
