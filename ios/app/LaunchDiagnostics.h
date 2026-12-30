// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include <stdint.h>
void mast_launch_begin(NSString *program, int mode, BOOL jit_ready);
void mast_launch_phase(const char *phase);
uint64_t mast_launch_generation(void);
void mast_launch_presented(uint64_t generation, double time);
void mast_launch_end(const char *reason, int status, int error);
NSDictionary *mast_launch_snapshot(void);
