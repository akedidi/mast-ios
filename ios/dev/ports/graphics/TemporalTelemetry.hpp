// SPDX-License-Identifier: LGPL-2.1-or-later
// Counts public upscaler API dispatches. These are submissions, not presented frames.
#pragma once
#ifdef MULLION_IOS
#include <cstdint>
#include <dlfcn.h>
inline void mast_temporal_dispatch(int source, int feature, bool accepted,
                                   unsigned width, unsigned height, unsigned outWidth, unsigned outHeight) {
  using Epoch = uint64_t (*)();
  using Event = void (*)(uint64_t, int, int, int, unsigned, unsigned, unsigned, unsigned);
  static auto epoch = reinterpret_cast<Epoch>(dlsym(RTLD_DEFAULT, "mast_graphics_session_id"));
  static auto event = reinterpret_cast<Event>(dlsym(RTLD_DEFAULT, "mast_graphics_temporal_dispatch"));
  if (epoch && event) event(epoch(), source, feature, accepted, width, height, outWidth, outHeight);
}
#endif
