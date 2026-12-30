// SPDX-License-Identifier: LGPL-2.1-or-later
// Native graphics bridge for AMD's public FidelityFX API. This is outside Mast's Windows core.
// API layouts: GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, Kits/FidelityFX/*/include.
#include "mast_tables_made.hpp"
#include "mast_types.hpp"
#include "d3d12_interfaces.hpp"
#include "MastFrameGeneration.hpp"
#include "UpscaleQuality.hpp"
#include "../graphics/TemporalTelemetry.hpp"
#include "com/com_pointer.hpp"
#define FFX_API_ENTRY
#include "sdk/Kits/FidelityFX/upscalers/include/ffx_upscale.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <new>
#include <unordered_set>

namespace mullion::mast {
namespace {
struct Context {
  uint32_t flags;
  IMTLD3D12Upscaler *upscaler = nullptr;
  uint64_t dispatches = 0;
  ~Context() { if (upscaler) upscaler->Destroy(); }
};
std::mutex lock;
std::unordered_set<Context *> contexts;
constexpr uint64_t version = 0x4d41535400040102ull;
const char *provider_name() {
  const char *fsr4 = std::getenv("MAST_IOS_FSR4");
  return fsr4 && fsr4[0] == '1' ? "Mast iOS FSR 4.1.2 INT8 Lite (native Metal)" : "Mast iOS MetalFX Temporal (AMD API compatibility)";
}
void event(const char *what, uint64_t type, uint32_t code) {
  fprintf(stderr, "Mast FidelityFX: %s type=0x%llx result=%u\n", what, (unsigned long long)type, code);
}
template<class T> T *native(void *p) {
  return p ? static_cast<T *>(mast_host->object_from_program((mbi_addr)p, Table<T>::at)) : nullptr;
}
float ratio(uint32_t quality) {
  return configuredUpscaleRatio(quality, std::getenv("MAST_IOS_UPSCALE_QUALITY"));
}
float halton(int index, int base) {
  float value = 0, unit = 1;
  for (; index > 0; index /= base) { unit /= base; value += unit * (index % base); }
  return value;
}
uint32_t create(ffxContext *out, ffxCreateContextDescHeader *header, const ffxAllocationCallbacks *) {
  if (!out || !header) return FFX_API_RETURN_ERROR_PARAMETER;
  // Only descriptors explicitly implemented here are accepted; a real game can keep its own API for other effects.
  const ffxCreateContextDescUpscale *desc = nullptr;
  unsigned n = 0;
  for (auto *p = header; p && n++ < 32; p = p->pNext)
    if (p->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) desc = reinterpret_cast<const ffxCreateContextDescUpscale *>(p);
  if (!desc) { event("unsupported create", header->type, FFX_API_RETURN_NO_PROVIDER); return FFX_API_RETURN_NO_PROVIDER; }
  if (!desc->maxRenderSize.width || !desc->maxRenderSize.height || !desc->maxUpscaleSize.width || !desc->maxUpscaleSize.height)
    return FFX_API_RETURN_ERROR_PARAMETER;
  auto *c = new (std::nothrow) Context{desc->flags};
  if (!c) return FFX_API_RETURN_ERROR_MEMORY;
  std::lock_guard guard(lock); contexts.insert(c); *out = c;
  event("create upscale", header->type, 0);
  return 0;
}
uint32_t destroy(ffxContext *value, const ffxAllocationCallbacks *) {
  if (!value) return FFX_API_RETURN_ERROR_PARAMETER;
  std::lock_guard guard(lock);
  auto *c = static_cast<Context *>(*value);
  if (!contexts.erase(c)) return FFX_API_RETURN_ERROR_PARAMETER;
  fprintf(stderr, "Mast FidelityFX: destroy after %llu temporal dispatches\n", (unsigned long long)c->dispatches);
  ForgetFrameGenerationInputs(c);
  delete c; *value = nullptr; return 0;
}
uint32_t query(ffxContext *, const ffxQueryDescHeader *header) {
  if (!header) return FFX_API_RETURN_ERROR_PARAMETER;
  switch (header->type) {
  case FFX_API_QUERY_DESC_TYPE_GET_VERSIONS: {
    auto *d = (ffxQueryDescGetVersions *)header;
    if (!d->outputCount) return FFX_API_RETURN_ERROR_PARAMETER;
    if (d->createDescType != FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) { *d->outputCount = 0; return 0; }
    uint64_t capacity = *d->outputCount;
    if (capacity && d->versionIds) d->versionIds[0] = version;
    if (capacity && d->versionNames) d->versionNames[0] = provider_name();
    *d->outputCount = 1; event("query upscale versions", header->type, 0); return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION: {
    auto *d = (ffxQueryGetProviderVersion *)header; d->versionId = version; d->versionName = provider_name(); return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_UPSCALE_GETUPSCALERATIOFROMQUALITYMODE: {
    auto *d = (ffxQueryDescUpscaleGetUpscaleRatioFromQualityMode *)header;
    if (!d->pOutUpscaleRatio || !ratio(d->qualityMode)) return FFX_API_RETURN_ERROR_PARAMETER;
    *d->pOutUpscaleRatio = ratio(d->qualityMode); return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_UPSCALE_GETRENDERRESOLUTIONFROMQUALITYMODE: {
    auto *d = (ffxQueryDescUpscaleGetRenderResolutionFromQualityMode *)header;
    if (!d->pOutRenderWidth || !d->pOutRenderHeight || !ratio(d->qualityMode)) return FFX_API_RETURN_ERROR_PARAMETER;
    *d->pOutRenderWidth = uint32_t(d->displayWidth / ratio(d->qualityMode));
    *d->pOutRenderHeight = uint32_t(d->displayHeight / ratio(d->qualityMode)); return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT: {
    auto *d = (ffxQueryDescUpscaleGetJitterPhaseCount *)header;
    if (!d->pOutPhaseCount || !d->renderWidth) return FFX_API_RETURN_ERROR_PARAMETER;
    double scale = double(d->displayWidth) / d->renderWidth;
    *d->pOutPhaseCount = std::max(1, int(8 * scale * scale)); return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET: {
    auto *d = (ffxQueryDescUpscaleGetJitterOffset *)header;
    if (!d->pOutX || !d->pOutY || d->phaseCount <= 0 || d->index < 0) return FFX_API_RETURN_ERROR_PARAMETER;
    int at = d->index % d->phaseCount + 1;
    *d->pOutX = halton(at, 2) - 0.5f; *d->pOutY = halton(at, 3) - 0.5f; return 0;
  }
  case FFX_API_QUERY_DESC_TYPE_UPSCALE_GET_RESOURCE_REQUIREMENTS: {
    auto *d = (ffxQueryDescUpscaleGetResourceRequirements *)header;
    d->required_resources = FFX_API_QUERY_RESOURCE_INPUT_COLOR | FFX_API_QUERY_RESOURCE_INPUT_DEPTH | FFX_API_QUERY_RESOURCE_INPUT_MV;
    d->optional_resources = FFX_API_QUERY_RESOURCE_INPUT_EXPOSURE; return 0;
  }
  default: event("unsupported query", header->type, FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE); return FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE;
  }
}
uint32_t configure(ffxContext *, const ffxConfigureDescHeader *header) {
  if (!header) return FFX_API_RETURN_ERROR_PARAMETER;
  if (header->type == FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG) return 0;
  event("unsupported configure", header->type, FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE);
  return FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE;
}
uint32_t dispatch(ffxContext *value, const ffxDispatchDescHeader *header) {
  if (!value || !header) return FFX_API_RETURN_ERROR_PARAMETER;
  std::lock_guard guard(lock); auto *c = static_cast<Context *>(*value);
  if (!contexts.contains(c)) return FFX_API_RETURN_ERROR_PARAMETER;
  if (header->type != FFX_API_DISPATCH_DESC_TYPE_UPSCALE) {
    event("unsupported dispatch", header->type, FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE); return FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE;
  }
  const auto *d = reinterpret_cast<const ffxDispatchDescUpscale *>(header);
  auto *list = native<ID3D12GraphicsCommandList>(d->commandList);
  if (!list) return FFX_API_RETURN_ERROR_PARAMETER;
  IMTLD3D12CommandListExt *ext = nullptr;
  if (FAILED(list->QueryInterface(IID_PPV_ARGS(&ext)))) return FFX_API_RETURN_NO_PROVIDER;
  MTL_TEMPORAL_UPSCALE_D3D12_DESC args{};
  args.InputContentWidth = d->renderSize.width; args.InputContentHeight = d->renderSize.height;
  args.AutoExposure = bool(c->flags & FFX_UPSCALE_ENABLE_AUTO_EXPOSURE);
  args.InReset = d->reset || c->dispatches == 0; args.DepthReversed = bool(c->flags & FFX_UPSCALE_ENABLE_DEPTH_INVERTED);
  args.MotionVectorInDisplayRes = bool(c->flags & FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS);
  args.MotionVectorJittered = bool(c->flags & FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION);
  args.Color = native<ID3D12Resource>(d->color.resource); args.Depth = native<ID3D12Resource>(d->depth.resource);
  args.MotionVector = native<ID3D12Resource>(d->motionVectors.resource); args.Output = native<ID3D12Resource>(d->output.resource);
  args.ExposureTexture = native<ID3D12Resource>(d->exposure.resource);
  args.ReactiveMask = native<ID3D12Resource>(d->reactive.resource);
  args.PreExposure = d->preExposure; args.MotionVectorScaleX = d->motionVectorScale.x; args.MotionVectorScaleY = d->motionVectorScale.y;
  args.JitterOffsetX = d->jitterOffset.x; args.JitterOffsetY = d->jitterOffset.y;
  HRESULT hr = ext->TemporalUpscale(&args, &c->upscaler); ext->Release();
  mast_temporal_dispatch(1, 1, SUCCEEDED(hr), d->renderSize.width, d->renderSize.height, d->upscaleSize.width, d->upscaleSize.height);
  if (SUCCEEDED(hr)) {
    MTL_FRAME_INTERPOLATE_D3D12_DESC frame{};
    frame.Depth = args.Depth; frame.MotionVector = args.MotionVector;
    frame.DepthReversed = args.DepthReversed;
    frame.InReset = d->reset || !c->dispatches;
    frame.MotionVectorScaleX = d->motionVectorScale.x; frame.MotionVectorScaleY = d->motionVectorScale.y;
    frame.JitterOffsetX = d->jitterOffset.x; frame.JitterOffsetY = d->jitterOffset.y;
    frame.DeltaTime = d->frameTimeDelta > 0 && d->frameTimeDelta < 1000 ? d->frameTimeDelta / 1000.f : 1.f / 30;
    frame.Near = std::isfinite(d->cameraNear) && d->cameraNear > 0 ? d->cameraNear : 0.1f;
    frame.Far = std::isfinite(d->cameraFar) && d->cameraFar > frame.Near ? d->cameraFar : 10000.f;
    frame.FieldOfView = std::isfinite(d->cameraFovAngleVertical) && d->cameraFovAngleVertical > 0 ? d->cameraFovAngleVertical * 180.f / 3.14159265359f : 60.f;
    frame.AspectRatio = float(d->upscaleSize.width) / std::max(d->upscaleSize.height, 1u);
    frame.ContentWidth = args.MotionVectorInDisplayRes ? d->upscaleSize.width : d->renderSize.width;
    frame.ContentHeight = args.MotionVectorInDisplayRes ? d->upscaleSize.height : d->renderSize.height;
    for (unsigned i = 0; i < 4; ++i) frame.WorldToView[i * 5] = frame.ViewToClip[i * 5] = 1;
    PublishFrameGenerationInputs(c, frame, d->output.description.width, d->output.description.height, 1);
  } else {
    ForgetFrameGenerationInputs(c);
  }

  if (c->dispatches++ < 3 || FAILED(hr)) fprintf(stderr, "Mast FidelityFX: upscale %ux%u -> %ux%u flags=0x%x hr=0x%x\n", d->renderSize.width,d->renderSize.height,d->upscaleSize.width,d->upscaleSize.height,c->flags,unsigned(hr));
  return SUCCEEDED(hr) ? FFX_API_RETURN_OK : FFX_API_RETURN_ERROR_RUNTIME_ERROR;
}
}
std::span<const mbi_export> FidelityFXExports() {
  static const mbi_export exports[] = {
    exported("ffxCreateContext", create), exported("ffxDestroyContext", destroy), exported("ffxQuery", query),
    exported("ffxConfigure", configure), exported("ffxDispatch", dispatch)
  };
  return exports;
}
}

extern "C" void mast_fidelityfx_end_session(void) {
  using namespace mullion::mast;
  std::lock_guard guard(lock);
  ClearFrameGenerationInputs();
  for (auto *context : contexts) delete context;
  contexts.clear();
}
