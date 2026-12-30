// SPDX-License-Identifier: AGPL-3.0-only
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
void mast_statistics_enable(BOOL enabled);
void mast_statistics_record(id<MTLCommandBuffer> buffer);
NSDictionary *mast_statistics_snapshot(void);
void mast_statistics_new_session(void);
void mast_statistics_metal4_submission(void);
