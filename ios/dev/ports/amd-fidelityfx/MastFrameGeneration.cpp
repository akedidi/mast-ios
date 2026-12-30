// SPDX-License-Identifier: LGPL-2.1-or-later
// MetalFX interpolation using public AMD/NGX depth/motion metadata; no game binary changes.
#include "MastFrameGeneration.hpp"
#include "com/com_pointer.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <limits>
#include <string_view>
#include <mutex>
#include <unordered_set>

namespace mullion::mast {
static void note(int kind) {
  using Epoch = uint64_t (*)();
  using Event = void (*)(int, uint64_t, double);
  static auto epoch = reinterpret_cast<Epoch>(dlsym(RTLD_DEFAULT, "mast_graphics_session_id"));
  static auto event = reinterpret_cast<Event>(dlsym(RTLD_DEFAULT, "mast_graphics_frame_event"));
  if (epoch && event) event(kind, epoch(), 0);
}
void FrameGenerationQueueEvent(bool deferred) {
  note(deferred ? 11 : 10);
  if (!deferred) note(5);
}
namespace {
std::mutex input_lock;
struct TemporalInputs {
  const void *owner = nullptr;
  MTL_FRAME_INTERPOLATE_D3D12_DESC description{};
  Com<ID3D12Resource> depth, motion;
  uint32_t width = 0, height = 0;
  uint64_t serial = 0, consumed = 0;
  int source = 0;
} latest_inputs;
std::unordered_set<const void *> external_generators;
uint64_t input_serial;
void input_source(int source) {
  using Epoch = uint64_t (*)();
  using Source = void (*)(uint64_t, int);
  static auto epoch = reinterpret_cast<Epoch>(dlsym(RTLD_DEFAULT, "mast_graphics_session_id"));
  static auto report = reinterpret_cast<Source>(dlsym(RTLD_DEFAULT, "mast_graphics_frame_input_source"));
  if (epoch && report) report(epoch(), source);
}
void external_source(bool active) {
  using Epoch = uint64_t (*)();
  using External = void (*)(uint64_t, int);
  static auto epoch = reinterpret_cast<Epoch>(dlsym(RTLD_DEFAULT, "mast_graphics_session_id"));
  static auto report = reinterpret_cast<External>(dlsym(RTLD_DEFAULT, "mast_graphics_external_frame_generation"));
  if (epoch && report) report(epoch(), active);
}
}
void PublishFrameGenerationInputs(const void *owner, const MTL_FRAME_INTERPOLATE_D3D12_DESC &inputs,
                                  uint32_t width, uint32_t height, int source) {
  if (!owner || !inputs.Depth || !inputs.MotionVector || !width || !height) {
    ForgetFrameGenerationInputs(owner); return;
  }
  std::lock_guard guard(input_lock);
  bool changed = latest_inputs.owner != owner || latest_inputs.width != width || latest_inputs.height != height;
  latest_inputs.description = inputs;
  latest_inputs.description.InReset |= changed;
  latest_inputs.depth = inputs.Depth; latest_inputs.motion = inputs.MotionVector;
  latest_inputs.owner = owner; latest_inputs.width = width; latest_inputs.height = height;
  latest_inputs.source = source; latest_inputs.serial = ++input_serial;
}
void ForgetFrameGenerationInputs(const void *owner) {
  std::lock_guard guard(input_lock);
  if (latest_inputs.owner == owner) latest_inputs = {};
  if (external_generators.erase(owner)) external_source(!external_generators.empty());
}
void ClearFrameGenerationInputs() {
  std::lock_guard guard(input_lock); latest_inputs = {}; external_generators.clear(); external_source(false);
}
void ExternalFrameGeneration(const void *owner, bool active) {
  if (!owner) return;
  std::lock_guard guard(input_lock);
  bool was_active = !external_generators.empty();
  if (active) external_generators.insert(owner); else external_generators.erase(owner);
  bool is_active = !external_generators.empty();
  if (was_active != is_active) {
    latest_inputs.consumed = 0;
    external_source(is_active);
  }
}
HRESULT RecordFrameGeneration(ID3D12GraphicsCommandList *list, ID3D12Resource *color,
                              ID3D12Resource *output, IMTLD3D12Upscaler **cache, bool reset, bool *historyReady) {
  *historyReady = false;
  std::lock_guard guard(input_lock);
  auto &s = latest_inputs;
  // A game's own NGX generation keeps ownership: do not interpolate it twice.
  if (!external_generators.empty() || !s.owner || !s.serial || s.consumed == s.serial) return S_FALSE;
  auto size = color->GetDesc();
  if (size.Width != s.width || size.Height != s.height) return S_FALSE;
  IMTLD3D12CommandListExt *ext = nullptr;
  if (FAILED(list->QueryInterface(IID_PPV_ARGS(&ext)))) return E_NOINTERFACE;
  auto d = s.description;
  d.Depth = s.depth.ptr(); d.MotionVector = s.motion.ptr();
  d.Color = color; d.Output = output;
  d.InReset |= reset || !s.consumed || s.serial != s.consumed + 1;
  HRESULT hr = ext->FrameInterpolate(&d, cache); ext->Release();
  if (SUCCEEDED(hr)) { s.consumed = s.serial; *historyReady = !d.InReset; input_source(s.source); }
  return hr;
}
struct NativeFrameGeneration::State {
  struct Slot {
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12Resource> output;
    uint64_t completion = 0;
  };
  Com<ID3D12Device> device;
  Com<ID3D12Fence> fence;
  // Presentation can retain three real/generated pairs. Keep a distinct output
  // for each in-flight interpolation; never reuse an output before its fence.
  std::array<Slot, 6> slots;
  unsigned slot_count = slots.size();
  IMTLD3D12Upscaler *interpolator = nullptr;
  uint64_t serial = 0;
  int pending = -1;
  unsigned next = 0;
  bool reset = true, primed = false;
  State() {
    const char *requested = std::getenv("MAST_IOS_TEST_FRAMEGEN_SLOTS");
    if (std::getenv("MAST_IOS_TEST_TOKEN") && requested && std::string_view(requested) == "3") slot_count = 3;
  }
  ~State() { if (interpolator) interpolator->Destroy(); }
};
NativeFrameGeneration::NativeFrameGeneration() : state(std::make_unique<State>()) {}
NativeFrameGeneration::~NativeFrameGeneration() = default;
ID3D12Resource *NativeFrameGeneration::Generate(ID3D12CommandQueue *queue, ID3D12Resource *backbuffer) {
  auto &s = *state;
  s.pending = -1;
  auto fail = [&](const char *what, HRESULT hr) -> ID3D12Resource * {
    fprintf(stderr, "Mast framegen: %s hr=0x%x; real frame retained\n", what, unsigned(hr));
    s.reset = true; note(6); return nullptr;
  };
  HRESULT hr;
  if (!s.device) {
    if (FAILED(hr = queue->GetDevice(IID_PPV_ARGS(&s.device)))) return fail("device", hr);
  }
  if (!s.fence && FAILED(hr = s.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&s.fence)))) return fail("fence", hr);
  unsigned index = s.next++ % s.slot_count;
  auto &slot = s.slots[index];
  if (slot.completion && s.fence->GetCompletedValue() < slot.completion) {
    s.reset = true; note(5); note(7); return nullptr;
  }
  if (!slot.list) {
    slot.allocator = nullptr;
    if (FAILED(hr = s.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator)))) return fail("allocator", hr);
    if (FAILED(hr = s.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.ptr(), nullptr, IID_PPV_ARGS(&slot.list)))) return fail("list", hr);
  } else {
    if (FAILED(hr = slot.allocator->Reset()) || FAILED(hr = slot.list->Reset(slot.allocator.ptr(), nullptr))) return fail("reset", hr);
  }
  auto desc = backbuffer->GetDesc();
  bool resized = false;
  if (slot.output) {
    auto old = slot.output->GetDesc();
    resized = old.Width != desc.Width || old.Height != desc.Height || old.Format != desc.Format;
  }
  if (!slot.output || resized) {
    slot.output = nullptr;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (FAILED(hr = s.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                     nullptr, IID_PPV_ARGS(&slot.output)))) {
      slot.list->Close(); return fail("output", hr);
    }
    s.reset = true; s.primed = false;
  }
  bool historyReady = false;
  hr = RecordFrameGeneration(slot.list.ptr(), backbuffer, slot.output.ptr(), &s.interpolator, s.reset, &historyReady);
  HRESULT close = slot.list->Close();
  if (hr == S_FALSE) { s.reset = true; note(5); note(8); return nullptr; }
  if (FAILED(hr) || FAILED(close)) return fail("interpolation", FAILED(hr) ? hr : close);
  ID3D12CommandList *lists[] = {slot.list.ptr()};
  queue->ExecuteCommandLists(1, lists);
  s.pending = index;
  s.reset = false;
  // Seed MetalFX history on the first frame or after resize; present the real image alone then.
  if (!s.primed || !historyReady) { s.primed = true; note(5); note(9); return nullptr; }
  return slot.output.ptr();
}
void NativeFrameGeneration::Submitted(ID3D12CommandQueue *queue) {
  auto &s = *state;
  if (s.pending < 0) return;
  auto &slot = s.slots[s.pending];
  uint64_t value = ++s.serial;
  if (FAILED(queue->Signal(s.fence.ptr(), value))) {
    slot.completion = std::numeric_limits<uint64_t>::max(); s.reset = true; note(6);
  } else slot.completion = value;
  s.pending = -1;
}
}
