// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace mullion::mast {
inline float configuredUpscaleRatio(uint32_t mode, const char *profile) {
  constexpr std::array<float, 5> values{1, 1.5f, 1.7f, 2, 3};
  if (mode >= values.size()) return 0;
  const std::string_view selected = profile ? profile : "game";
  if (selected == "performance") return 2;
  if (selected == "balanced") return 1.7f;
  if (selected == "quality") return 1.5f;
  return values[mode];
}
}
