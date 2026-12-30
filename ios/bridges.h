// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
void mast_ios_quiesce_engines(int copy);

// The graphics engines and Mast's other bridges on iOS: see ios/bridges.c, ios/faces.c and ios/ends.c.

#include <pthread.h>
#include <stdint.h>

// For ios/broker.c, which gives these to each copy of Mast: see ios/shared.h.
void *mast_ios_engine(int copy, const char *name);
void mast_ios_engines_leave(int copy, void (*end)(void));
void mast_ios_engines_back(int copy);

// What native code calls the program by: a function's door, an object's face, and what is behind either. At the program's end all are gone.
uint64_t mast_ios_door(uint64_t function);
uint64_t mast_ios_face_of(uint64_t object);
uint64_t mast_ios_behind(uint64_t at);
void mast_ios_close_doors(void);

// Threads: ios/threads.c. The first gives how often the thread is busy, and it isn't until the second.
int mast_ios_not_busy(void);
void mast_ios_busy_again(int times);
// One that isn't the program's, such as the system's for blocks or an engine's, calls the program between these two. It can't once the
// program ends, and the end waits for those that are here. Such a thread can outlive the program that it has records of, and
// mast_ios_program tells one program from the next.
int mast_ios_visit(void);
void mast_ios_leave(void);
int mast_ios_no_visitors(void);
int mast_ios_program(void);
// The key by which the system tells that such a thread ends: one for all programs.
pthread_key_t mast_ios_visitors_key(void (*ends)(void *));

// host/bridge.c, as the program ends: the engines' tables have their own functions again, where it had hooked one.
void mast_ios_forget_hooks(void);
