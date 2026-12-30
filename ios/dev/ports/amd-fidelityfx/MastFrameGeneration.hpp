// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include "d3d12_interfaces.hpp"
#include <memory>
namespace mullion::mast {
void FrameGenerationQueueEvent(bool deferred);
// Native temporal inputs from a successful AMD or NGX D3D12 reconstruction.
// Depth and motion are retained until replacement/release; Color/Output are
// supplied from the final presentation, after the game's UI and tone mapping.
void PublishFrameGenerationInputs(const void *owner, const MTL_FRAME_INTERPOLATE_D3D12_DESC &inputs,
                                  uint32_t outputWidth, uint32_t outputHeight, int source);
void ForgetFrameGenerationInputs(const void *owner);
void ClearFrameGenerationInputs();
void ExternalFrameGeneration(const void *owner, bool active);
// Records MetalFX interpolation from the latest compatible temporal inputs.
// The color is the final backbuffer, after tone mapping and UI composition.
HRESULT RecordFrameGeneration(ID3D12GraphicsCommandList *list, ID3D12Resource *color,
                              ID3D12Resource *output, IMTLD3D12Upscaler **cache, bool reset, bool *historyReady);
class NativeFrameGeneration {
  struct State;
  std::unique_ptr<State> state;
public:
  NativeFrameGeneration();
  ~NativeFrameGeneration();
  ID3D12Resource *Generate(ID3D12CommandQueue *queue, ID3D12Resource *backbuffer);
  // Call after the real presentation, including its error path. Resource reuse is GPU-fence bounded.
  void Submitted(ID3D12CommandQueue *queue);
};
}
