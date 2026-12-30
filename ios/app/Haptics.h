// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#include <stdint.h>
void mast_haptics_configure(NSDictionary *settings);
void mast_haptics_touch(void);
void mast_haptics_test(void);
NSDictionary *mast_haptics_snapshot(void);
// Host entry points for the separate input bridge. Gain is also applied to
// physical-controller motors; only the virtual controller calls rumble.
float mast_frontend_haptics_gain(void);
void mast_frontend_rumble(uint16_t low, uint16_t high);
