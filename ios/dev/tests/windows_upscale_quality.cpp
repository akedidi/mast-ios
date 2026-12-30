// SPDX-License-Identifier: AGPL-3.0-only
// Interoperability of the public AMD quality queries through the real bridge.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define FFX_API_ENTRY
#include "../ports/amd-fidelityfx/sdk/Kits/FidelityFX/upscalers/include/ffx_upscale.h"
#include <cmath>
#include <cstdio>

int main() {
    HMODULE module = LoadLibraryW(L"amd_fidelityfx_loader_dx12.dll");
    if (!module) return 1;
    using Query = uint32_t (*)(void *, const ffxQueryDescHeader *);
    auto query = reinterpret_cast<Query>(GetProcAddress(module, "ffxQuery"));
    if (!query) return 2;
    float ratio = 0;
    ffxQueryDescUpscaleGetUpscaleRatioFromQualityMode q{};
    q.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETUPSCALERATIOFROMQUALITYMODE;
    q.qualityMode = 1; q.pOutUpscaleRatio = &ratio;
    if (query(nullptr, &q.header) || !std::isfinite(ratio) || ratio < 1 || ratio > 3) return 3;
    uint32_t width = 0, height = 0;
    ffxQueryDescUpscaleGetRenderResolutionFromQualityMode r{};
    r.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETRENDERRESOLUTIONFROMQUALITYMODE;
    r.displayWidth = 960; r.displayHeight = 540; r.qualityMode = 1;
    r.pOutRenderWidth = &width; r.pOutRenderHeight = &height;
    if (query(nullptr, &r.header) || width != uint32_t(960 / ratio) || height != uint32_t(540 / ratio)) return 4;
    q.qualityMode = 999;
    if (query(nullptr, &q.header) == 0) return 5;
    q.qualityMode = 1; q.pOutUpscaleRatio = nullptr;
    if (query(nullptr, &q.header) == 0) return 6;
    std::printf("MAST_UPSCALE_QUALITY: ratio=%.3f width=%u height=%u passed\n", ratio, width, height);
    return 0;
}
