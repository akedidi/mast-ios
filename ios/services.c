// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/services.h"
#include "ios/shared.h"
#include "ios/held.h"
#include "host/print.h"
#include <errno.h>
#include <stdatomic.h>
extern void mast_runtime_lock(void), mast_runtime_unlock(void);
static _Atomic(MastNativeHandler) handler;
void mast_ios_set_native_handler(MastNativeHandler value) { atomic_store(&handler, value); }
uint64_t mast_ios_native_dispatch(int owner, const MastNativeCall *call) {
    MastNativeHandler service = atomic_load(&handler);
    if (!service || !call || owner < 0 || owner >= MAST_COPIES) { errno = ENOTSUP; return 0; }
    mast_ios_busy();
    uint64_t result = service(owner, call);
    mast_ios_free_to_stop();
    return result;
}
uint64_t mast_ios_native_call(uint64_t group, uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    MastNativeCall call = {group, what, a, b, c, d, e, f};
    return mast_ios_shared->ui(mast_ios_copy, MAST_UI_NATIVE, (uint64_t)&call, 0, 0, 0);
}
void mast_ios_native_cancel(void) { mast_ios_native_call(MAST_NATIVE_CANCEL, 0, 0, 0, 0, 0, 0, 0); }
void mast_ios_native_reset(void) { mast_ios_native_call(MAST_NATIVE_RESET, 0, 0, 0, 0, 0, 0, 0); }
uint64_t mast_print(uint64_t what, uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    int waits = what == PRINT_END || what == PRINT_RAW || what == PRINT_ASK;
    if (waits) { mast_runtime_unlock(); mast_ios_busy(); }
    uint64_t result = mast_ios_native_call(MAST_NATIVE_PRINT, what, a, b, c, d, 0, 0);
    if (waits) { mast_ios_free_to_stop(); mast_runtime_lock(); }
    return result;
}
