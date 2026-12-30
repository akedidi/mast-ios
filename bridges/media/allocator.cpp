// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// MFCreateVideoSampleAllocatorEx: a pool of samples for pictures, each with its buffers, which come back as the program lets go of
// them. From Microsoft's pages of IMFVideoSampleAllocatorEx, IMFVideoSampleAllocatorCallback and the attributes MF_SA_*. And evr.dll's
// MFCreateVideoSampleFromSurface, from its page, "Video Samples" and those of IMFTrackedSample and IMFDesiredSample, whose identifiers
// and order of methods are those of Microsoft.Windows.SDK.Win32Metadata.
#include "media.hpp"
#include <optional>

// The samples of one initialization. Those that are out keep it, also after the allocator has forgotten it.
struct Samples {
    using Buffers = std::vector<Ref<IMFMediaBuffer>>;
    std::mutex lock;
    std::vector<Buffers> free;
    size_t made = 0, most = 0;
    Ref<IMFVideoSampleAllocatorNotify> notify;
    std::function<HRESULT(Buffers &)> make;
    void back(Buffers b) {
        Ref<IMFVideoSampleAllocatorNotify> who;
        { std::lock_guard hold(lock); free.push_back(std::move(b)); who = notify; }
        if (who) who->NotifyRelease();
    }
};

// A sample of mfplat's that is more.
template <class... More> class MoreSample : public Attributed<IMFSample, More...> {
protected:
    Ref<IMFSample> is;
    void take(Ref<IMFSample> s) { is = std::move(s); this->store = query<IMFAttributes>(is); }
public:
    MoreSample() { take(new_sample()); }
    bool there() const { return static_cast<bool>(is); }
    HRESULT GetSampleFlags(Out<DWORD> f) override { return is->GetSampleFlags(f); }
    HRESULT SetSampleFlags(DWORD f) override { return is->SetSampleFlags(f); }
    HRESULT GetSampleTime(Out<int64_t> t) override { return is->GetSampleTime(t); }
    HRESULT SetSampleTime(int64_t t) override { return is->SetSampleTime(t); }
    HRESULT GetSampleDuration(Out<int64_t> t) override { return is->GetSampleDuration(t); }
    HRESULT SetSampleDuration(int64_t t) override { return is->SetSampleDuration(t); }
    HRESULT GetBufferCount(Out<DWORD> n) override { return is->GetBufferCount(n); }
    HRESULT GetBufferByIndex(DWORD i, IMFMediaBuffer **out) override { return is->GetBufferByIndex(i, out); }
    HRESULT ConvertToContiguousBuffer(IMFMediaBuffer **out) override { return is->ConvertToContiguousBuffer(out); }
    HRESULT AddBuffer(IMFMediaBuffer *b) override { return is->AddBuffer(b); }
    HRESULT RemoveBufferByIndex(DWORD i) override { return is->RemoveBufferByIndex(i); }
    HRESULT RemoveAllBuffers() override { return is->RemoveAllBuffers(); }
    HRESULT GetTotalLength(Out<DWORD> n) override { return is->GetTotalLength(n); }
    HRESULT CopyToBuffer(IMFMediaBuffer *to) override { return is->CopyToBuffer(to); }
};

// One that tells the pool as its last reference goes. Its buffers go back, whatever the program did with the list.
class PooledSample final : public MoreSample<> {
    std::shared_ptr<Samples> pool;
    Samples::Buffers own;
public:
    PooledSample(std::shared_ptr<Samples> p, Samples::Buffers b) : pool(std::move(p)), own(std::move(b)) { if (is) for (auto &x : own) is->AddBuffer(x.get()); }
    ~PooledSample() override { is = {}; store = {}; pool->back(std::move(own)); }
};

// The buffer around a surface of Direct3D's. It can't be locked, and its lengths, of which the pages say nothing, are 0.
class SurfaceOnly final : public Object<IMFMediaBuffer, IMFGetService> {
    Ref<IUnknown> surface;
public:
    SurfaceOnly(IUnknown *s) : surface(Ref<IUnknown>::share(s)) {}
    HRESULT Lock(Out<BYTE *>, Out<DWORD>, Out<DWORD>) override { return E_NOTIMPL; }
    HRESULT Unlock() override { return E_NOTIMPL; }
    HRESULT GetCurrentLength(Out<DWORD> n) override { if (!n) return E_POINTER; *n = 0; return S_OK; }
    HRESULT SetCurrentLength(DWORD n) override { return n ? E_INVALIDARG : S_OK; }
    HRESULT GetMaxLength(Out<DWORD> n) override { return GetCurrentLength(n); }
    HRESULT GetService(const GUID &service, const GUID &iid, mbi::any out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return service == MR_BUFFER_SERVICE ? surface->QueryInterface(iid, out) : MF_E_UNSUPPORTED_SERVICE;
    }
};

// MFCreateVideoSampleFromSurface's sample. The result that its owner will get holds it, once or, as the state too, twice. When no
// other reference is left, the owner gets the result. How many the result has is above the count, so that both change as one.
class VideoSample final : public MoreSample<IMFDesiredSample, IMFTrackedSample> {
    static constexpr ULONG HELD = 1u << 24, COUNT = HELD - 1;
    std::mutex lock;
    Ref<IMFAsyncResult> owner;
    std::optional<std::pair<int64_t, int64_t>> desired;
public:
    static constexpr GUID MINE = mbi::guid_of("9C1E5B0A-6D3F-4E0C-9B4F-3A5D1C6E7F20");
    void *other(const GUID &iid) override { return iid == MINE ? this : nullptr; }
    ULONG AddRef() override { return (references.fetch_add(1) + 1) & COUNT; }
    ULONG Release() override {
        ULONG left = references.fetch_sub(1) - 1, count = left & COUNT;
        if (!left) delete this;
        else if (count == left / HELD) {
            references.fetch_sub(count * HELD);
            auto result = std::move(owner);
            complete(result.get(), S_OK);
        }
        return count;
    }
    HRESULT SetAllocator(IMFAsyncCallback *callback, IUnknown *state) override {
        if (!callback) return E_POINTER;
        std::lock_guard hold(lock);
        if (owner) return MF_E_NOTACCEPTING;
        owner = new_result(static_cast<IMFSample *>(this), callback, state);
        references.fetch_add(mine<VideoSample>(state).get() == this ? 2 * HELD : HELD);
        return S_OK;
    }
    HRESULT GetDesiredSampleTimeAndDuration(Out<int64_t> time, Out<int64_t> duration) override {
        if (!time || !duration) return E_POINTER;
        std::lock_guard hold(lock);
        if (!desired) return MF_E_NOT_AVAILABLE;
        *time = desired->first;
        *duration = desired->second;
        return S_OK;
    }
    void SetDesiredSampleTimeAndDuration(int64_t time, int64_t duration) override { std::lock_guard hold(lock); desired = { time, duration }; }
    // The sample's own time and attributes go too, so it has a new one of mfplat's with the same buffers and flags.
    void Clear() override {
        std::lock_guard hold(lock);
        desired.reset();
        auto fresh = new_sample();
        if (!fresh) return;
        DWORD n = 0, flags = 0;
        if (!failed(is->GetSampleFlags({ &flags }))) fresh->SetSampleFlags(flags);
        is->GetBufferCount({ &n });
        for (DWORD i = 0; i < n; i++) { IMFMediaBuffer *b = nullptr; if (!failed(is->GetBufferByIndex(i, &b))) fresh->AddBuffer(Ref<IMFMediaBuffer>(b).get()); }
        take(std::move(fresh));
    }
};

class SampleAllocator final : public Object<IMFVideoSampleAllocatorEx, IMFVideoSampleAllocatorCallback> {
    std::mutex lock;
    Ref<IUnknown> manager;
    Ref<IMFVideoSampleAllocatorNotify> notify;
    std::shared_ptr<Samples> samples;
    std::shared_ptr<Samples> now() { std::lock_guard hold(lock); return samples; }
public:
    // Partial: only the manager of Direct3D 11's devices, which is what this allocator is for.
    HRESULT SetDirectXManager(IUnknown *m) override {
        if (m && !query<IMFDXGIDeviceManager>(m)) return E_NOINTERFACE;
        std::lock_guard hold(lock);
        manager = Ref<IUnknown>::share(m);
        return S_OK;
    }
    HRESULT UninitializeSampleAllocator() override {
        std::shared_ptr<Samples> old;
        { std::lock_guard hold(lock); old = std::exchange(samples, nullptr); }
        if (!old) return S_OK;
        std::vector<Samples::Buffers> gone;
        Ref<IMFVideoSampleAllocatorNotify> who;
        std::lock_guard hold(old->lock);
        std::swap(gone, old->free);
        std::swap(who, old->notify);
        return S_OK;
    }
    HRESULT InitializeSampleAllocator(DWORD frames, IMFMediaType *type) override { return InitializeSampleAllocatorEx(frames, frames, nullptr, type); }
    HRESULT InitializeSampleAllocatorEx(DWORD first, DWORD most, IMFAttributes *a, IMFMediaType *type) override {
        if (!type) return E_POINTER;
        const PixelKind *kind = nullptr;
        int w = 0, h = 0, stride = 0;
        if (!(get_guid(type, MF_MT_MAJOR_TYPE) == MFMediaType_Video) || !read_picture(type, kind, w, h, stride) || w <= 0 || h <= 0 || w > 16384 || h > 16384) return MF_E_INVALIDMEDIATYPE;
        Ref<IUnknown> m;
        { std::lock_guard hold(lock); m = manager; }
        std::shared_ptr<Gpu> gpu;
        if (m && !(gpu = gpu_of(m.get()))) return MF_E_NOT_INITIALIZED;         // the manager has no device yet
        Surface s;
        UINT each = 1;
        if (a) {
            s.bind = get_u32(a, MF_SA_D3D11_BINDFLAGS, s.bind);
            s.usage = get_u32(a, MF_SA_D3D11_USAGE, s.usage);
            s.mutex = get_u32(a, MF_SA_D3D11_SHARED) != 0;
            s.shared = get_u32(a, MF_SA_D3D11_SHARED_WITHOUT_MUTEX) != 0;
            each = std::max(get_u32(a, MF_SA_BUFFERS_PER_SAMPLE, 1), 1u);
        }
        if (each > 16) return E_INVALIDARG;
        media::Picture p = { kind->format, kind->swapped, w, h, least_stride(*kind, w) };
        auto made = std::make_shared<Samples>();
        made->most = std::max(first, most);
        made->make = [=](Samples::Buffers &b) -> HRESULT {
            for (UINT i = 0; i < each; i++) {
                Ref<IMFMediaBuffer> one;
                uint8_t *data;
                if (HRESULT r = gpu ? surface_buffer(gpu, p, s, one) : (one = picture_buffer(p, data)) ? S_OK : E_OUTOFMEMORY; failed(r)) return r;
                b.push_back(std::move(one));
            }
            return S_OK;
        };
        for (DWORD i = 0; i < first; i++) {
            Samples::Buffers b;
            if (HRESULT r = made->make(b); failed(r)) return r;
            made->free.push_back(std::move(b));
        }
        made->made = first;
        UninitializeSampleAllocator();
        std::lock_guard hold(lock);
        made->notify = notify;
        samples = made;
        return S_OK;
    }
    HRESULT AllocateSample(IMFSample **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        auto s = now();
        if (!s) return MF_E_NOT_INITIALIZED;
        Samples::Buffers b;
        {
            std::lock_guard hold(s->lock);
            if (!s->free.empty()) { b = std::move(s->free.back()); s->free.pop_back(); }
            else if (s->made >= s->most) return MF_E_SAMPLEALLOCATOR_EMPTY;
            else if (HRESULT r = s->make(b); failed(r)) return r;
            else s->made++;
        }
        auto *sample = new PooledSample(s, std::move(b));
        if (!sample->there()) { sample->Release(); return E_OUTOFMEMORY; }
        *out = sample;
        return S_OK;
    }
    HRESULT SetCallback(IMFVideoSampleAllocatorNotify *n) override {
        // The one before goes after the locks: its last Release is the program's code.
        auto who = Ref<IMFVideoSampleAllocatorNotify>::share(n), other = who;
        std::lock_guard hold(lock);
        std::swap(notify, who);
        if (samples) { std::lock_guard inside(samples->lock); std::swap(samples->notify, other); }
        return S_OK;
    }
    HRESULT GetFreeSampleCount(Out<LONG> n) override {
        if (!n) return E_POINTER;
        auto s = now();
        *n = 0;
        if (s) { std::lock_guard hold(s->lock); *n = static_cast<LONG>(s->free.size() + s->most - s->made); }
        return S_OK;
    }
};

static HRESULT MFCreateVideoSampleAllocatorEx(const GUID &iid, mbi::any out) { return out ? answer(new SampleAllocator, iid, out) : E_POINTER; }

extern const std::vector<mbi_export> allocator_exports = { MBI_EXPORT(MFCreateVideoSampleAllocatorEx, MFCreateVideoSampleAllocatorEx) };

static HRESULT MFCreateVideoSampleFromSurface(IUnknown *surface, IMFSample **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    Ref<VideoSample> sample(new VideoSample);
    if (!sample->there()) return E_OUTOFMEMORY;
    if (surface) if (HRESULT r = sample->AddBuffer(Ref<IMFMediaBuffer>(shown(static_cast<IMFMediaBuffer *>(new SurfaceOnly(surface)))).get()); failed(r)) return r;
    *out = sample.give();
    return S_OK;
}
extern const std::vector<mbi_export> evr_exports = { MBI_EXPORT(MFCreateVideoSampleFromSurface, MFCreateVideoSampleFromSurface) };
