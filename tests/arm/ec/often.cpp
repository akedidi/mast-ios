// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

// The calls of Direct3D 12 that a program makes all the time, from threads that others stop and look at meanwhile: what each gives, that
// a thread keeps its registers and how it rounds, and that its stack pointer is always in its stack.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <d3d12.h>
#include <float.h>
#include <stdio.h>

enum { THREADS = 6, ROUNDS = 200 };
static ID3D12Device *device;
static volatile LONG stop, ready, wrong;
static volatile LONG64 calls;
static UINT64 low[THREADS], high[THREADS];
#define CHECK(ok, what) do { if (!(ok) && InterlockedIncrement(&wrong) < 8) { printf("wrong: %s, thread %d\n", what, id); fflush(stdout); } } while (0)

static DWORD WINAPI work(void *which) {
    int id = (int)(INT_PTR)which;
    ID3D12CommandAllocator *memory;
    ID3D12GraphicsCommandList *list;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *buffer;
    GetCurrentThreadStackLimits((ULONG_PTR *)&low[id], (ULONG_PTR *)&high[id]);
    device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&memory));
    device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, memory, nullptr, IID_PPV_ARGS(&list));
    D3D12_DESCRIPTOR_HEAP_DESC places = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
    device->CreateDescriptorHeap(&places, IID_PPV_ARGS(&heap));
    D3D12_HEAP_PROPERTIES upload = { D3D12_HEAP_TYPE_UPLOAD };
    D3D12_RESOURCE_DESC size = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 65536, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &size, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buffer));
    UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE first = heap->GetCPUDescriptorHandleForHeapStart(), second = { first.ptr + step };
    D3D12_SHADER_RESOURCE_VIEW_DESC nothing = { DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {} };
    device->CreateShaderResourceView(nullptr, &nothing, first);
    UINT64 address = buffer->GetGPUVirtualAddress();
    D3D12_VERTEX_BUFFER_VIEW view = { address, 64, 16 };
    const float colour[4] = { 0, 0, 1, 1 };
    ULONG count = buffer->AddRef(), before = count;
    if (id == 4) _controlfp(_RC_DOWN, _MCW_RC);
    if (id == 5) _controlfp(_DN_FLUSH, _MCW_DN);
    // These stay in registers that a function keeps.
    double a = id, b = id + 1, c = id + 2, d = id + 3;
    UINT64 p = id, q = id + 1, r = id + 2, s = id + 3;
    INT64 n = 0;
    InterlockedIncrement(&ready);
    while (!stop) {
        for (int i = 0; i < ROUNDS; i++) {
            CHECK(buffer->GetGPUVirtualAddress() == address, "an address");
            CHECK(buffer->AddRef() == ++count, "how often an object is held");
            device->CopyDescriptorsSimple(1, second, first, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->IASetVertexBuffers(0, 1, &view);
            list->OMSetBlendFactor(colour);
            list->OMSetStencilRef(i);
            a++, b++, c++, d++, p++, q++, r++, s++, n++;
        }
        CHECK(a == id + n && b == id + 1 + n && c == id + 2 + n && d == id + 3 + n, "registers with fractions");
        CHECK(p == (UINT64)(id + n) && q == (UINT64)(id + 1 + n) && r == (UINT64)(id + 2 + n) && s == (UINT64)(id + 3 + n), "registers");
        CHECK(id != 4 || (_controlfp(0, 0) & _MCW_RC) == _RC_DOWN, "how it rounds");
        CHECK(id != 5 || (_controlfp(0, 0) & _MCW_DN) == _DN_FLUSH, "what it does with the smallest numbers");
        while (count > before) CHECK(buffer->Release() == --count, "how often an object is held after Release");
        list->Close(), memory->Reset(), list->Reset(memory, nullptr);
        InterlockedAdd64(&calls, ROUNDS * 7);
    }
    return 0;
}

int main() {
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) { puts("skipped: no device of Direct3D 12"); return 0; }
    HANDLE threads[THREADS];
    long stops = 0;
    for (INT_PTR i = 0; i < THREADS; i++) threads[i] = CreateThread(nullptr, 0, work, (void *)i, 0, nullptr);
    while (ready < THREADS) Sleep(1);
    for (ULONGLONG until = GetTickCount64() + 5000; GetTickCount64() < until;)
        for (int id = 0; id < THREADS; id++, stops++) {
            CONTEXT at = {};
            at.ContextFlags = CONTEXT_FULL;
            SuspendThread(threads[id]);
            CHECK(GetThreadContext(threads[id], &at), "a stopped thread's registers");
            CHECK(at.Rip && at.Rsp >= low[id] && at.Rsp <= high[id], "a stopped thread's stack pointer");
            ResumeThread(threads[id]);
        }
    stop = 1;
    if (WaitForMultipleObjects(THREADS, threads, TRUE, 10000) == WAIT_TIMEOUT) { puts("wrong: a thread doesn't end"); wrong++; }
    printf("%lld million calls, stopped %ld times, %ld wrong\n", (long long)calls / 1000000, stops, wrong);
    return wrong != 0;
}
