// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

#ifdef MAST_APPLE_SDK
#include "../../bridges/media/movie.mm"
#else
#include "../../bridges/media/movie.hpp"

namespace movie {
std::unique_ptr<Movie> Movie::make(const std::string &) { return nullptr; }
}
#endif
