// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// tests/graphics/pairs.cpp: pairs MODE LOAD SECONDS [INTERVAL]. A Direct3D 12 program that shows its frames with the display while the GPU is busy.
// MODE pairs: as with frame generation, one piece of work and two frames after it; single: work and a frame, in turns; early: pairs that wait for the GPU first. LOAD is the
// work's part of the time that its frames are shown for. It says how many frames a second it presented and how long Present took.
//
//     x86_64-w64-mingw32-g++ -O2 -static tests/graphics/pairs.cpp -o build/pairs.exe -ld3d12 -ldxgi -ldxguid -lgdi32 -luser32
//     MAST_FRAMES=2 MAST_BRIDGES=Mullion build/mast.framework/Helpers/mast run build/pairs.exe pairs 0.9 5
//
// It fills the main display, and the Mac must not be locked. All modes should come close to the display's rate with a LOAD up to 0.9.

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define OK(x) do { HRESULT hr = (x); if (FAILED(hr)) { printf("line %d: %08lx\n", __LINE__, (unsigned long)hr); return 1; } } while (0)
static const UINT BUFFERS = 4, SLOTS = 8;
static double now() { static LARGE_INTEGER f; LARGE_INTEGER t; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return double(t.QuadPart) / f.QuadPart; }

int main(int c, char **v) {
    if (c < 4) return 2;
    // early: pairs, whose work begins only once the GPU is done with the last, as games with little latency do it.
    const bool early = !strcmp(v[1], "early"), pairs = early || !strcmp(v[1], "pairs");
    const double load = atof(v[2]), seconds = atof(v[3]);
    const UINT interval = c > 4 ? atoi(v[4]) : 1;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW, wc.hInstance = GetModuleHandleW(nullptr), wc.lpszClassName = L"MastPairs";
    RegisterClassW(&wc);
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    DEVMODEW mode = {};
    mode.dmSize = sizeof mode;
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode);
    const double refresh = 1.0 / mode.dmDisplayFrequency;
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Frame pairs", WS_POPUP | WS_VISIBLE, 0, 0, w, h, nullptr, nullptr, wc.hInstance, nullptr);

    IDXGIFactory4 *factory; ID3D12Device *device; ID3D12CommandQueue *queue; IDXGISwapChain1 *chain; IDXGISwapChain3 *swap;
    OK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    OK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC qd = {};
    OK(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));
    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Width = w, sd.Height = h, sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM, sd.SampleDesc.Count = 1, sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, sd.BufferCount = BUFFERS, sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    OK(factory->CreateSwapChainForHwnd(queue, window, &sd, nullptr, nullptr, &chain));
    OK(chain->QueryInterface(IID_PPV_ARGS(&swap)));
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, BUFFERS, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    ID3D12DescriptorHeap *heap;
    OK(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    ID3D12Resource *back[BUFFERS], *from, *to;
    auto rtv = [&](UINT i) { auto at = heap->GetCPUDescriptorHandleForHeapStart(); at.ptr += i * step; return at; };
    for (UINT i = 0; i < BUFFERS; i++) { OK(swap->GetBuffer(i, IID_PPV_ARGS(&back[i]))); device->CreateRenderTargetView(back[i], nullptr, rtv(i)); }

    // The work: copies of 64 MB, as many as take the time.
    const UINT64 PIECE = 64 << 20;
    D3D12_HEAP_PROPERTIES local = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC bd = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, PIECE, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    OK(device->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&from)));
    OK(device->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&to)));
    ID3D12CommandAllocator *room[SLOTS]; ID3D12GraphicsCommandList *list; ID3D12Fence *fence;
    for (auto &r : room) OK(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&r)));
    OK(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, room[0], nullptr, IID_PPV_ARGS(&list)));
    OK(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 value = 0, held[SLOTS] = {};
    UINT slot = 0;
    auto wait = [&](UINT64 until) { if (fence->GetCompletedValue() < until) { fence->SetEventOnCompletion(until, done); WaitForSingleObject(done, 5000); } };
    auto submit = [&]() { list->Close(); ID3D12CommandList *l = list; queue->ExecuteCommandLists(1, &l); queue->Signal(fence, ++value); held[slot] = value; };
    auto open = [&]() { slot = (slot + 1) % SLOTS; wait(held[slot]); room[slot]->Reset(); list->Reset(room[slot], nullptr); };
    auto copies = [&](int n) { for (int i = 0; i < n; i++) i & 1 ? list->CopyBufferRegion(from, 0, to, 0, PIECE) : list->CopyBufferRegion(to, 0, from, 0, PIECE); };
    // How long one copy takes, on a GPU that is warm.
    copies(40), submit(), wait(value), open();
    double t0 = now();
    copies(80), submit(), wait(value);
    const double one = (now() - t0) / 80;
    const int work = std::max(0, int(load * refresh * interval * (pairs ? 2 : 1) / one + 0.5));

    std::vector<double> presents;
    auto show = [&](bool red) {
        UINT i = swap->GetCurrentBackBufferIndex();
        D3D12_RESOURCE_BARRIER b = {};
        b.Transition = {back[i], 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        list->ResourceBarrier(1, &b);
        const float color[4] = {red ? 0.5f : 0.1f, 0.2f, 0.35f, 1};
        list->ClearRenderTargetView(rtv(i), color, 0, nullptr);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
        submit();
        double at = now();
        swap->Present(interval, 0);
        presents.push_back((now() - at) * 1000);
    };
    int shown = 0;
    const double begin = now();
    double from_then = begin;
    while (now() < begin + seconds) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        if (early) wait(value);
        open(), copies(work), show(false), shown++;
        if (pairs) open(), show(true), shown++;
        // The first second is the window's coming.
        if (from_then == begin && now() > begin + 1) from_then = now(), shown = 0, presents.clear();
    }
    const double took = now() - from_then;
    wait(value);
    std::sort(presents.begin(), presents.end());
    printf("%s, work for %.2f of the time (%d copies of %.2f ms) at %lu Hz: %.1f frames a second, Present %.2f ms in the middle, %.2f at most in 95%%\n", v[1], load, work, one * 1000, (unsigned long)mode.dmDisplayFrequency,
           shown / took, presents[presents.size() / 2], presents[presents.size() * 95 / 100]);
    return 0;
}
