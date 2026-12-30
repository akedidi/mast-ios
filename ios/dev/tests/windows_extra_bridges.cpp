// SPDX-License-Identifier: AGPL-3.0-only
// Local interoperability checks using public COM APIs. No scheduled task or
// network transfer is created, and no user documents are opened.
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <ddraw.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <gdiplus.h>
#include <wbemidl.h>
#include <taskschd.h>
#include <cstdio>

template<class T> struct Own {
    T *p = nullptr;
    ~Own() { if (p) p->Release(); }
    T **out() { return &p; }
    T *operator->() const { return p; }
};
#define CHECK(test) do { if (!(test)) { std::printf("FAIL line %d: %s\n", __LINE__, #test); return false; } } while (0)
#define HR(call) do { HRESULT hr = (call); if (FAILED(hr)) { std::printf("FAIL line %d: %s = %08lx\n", __LINE__, #call, (unsigned long)hr); return false; } } while (0)

static bool directdraw() {
    Own<IDirectDraw7> draw;
    HR(DirectDrawCreateEx(nullptr, reinterpret_cast<void **>(draw.out()), IID_IDirectDraw7, nullptr));
    HR(draw->SetCooperativeLevel(nullptr, DDSCL_NORMAL));
    DDSURFACEDESC2 desc = {};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = desc.dwHeight = 16;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    desc.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
    desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
    desc.ddpfPixelFormat.dwRGBBitCount = 32;
    desc.ddpfPixelFormat.dwRBitMask = 0xff0000;
    desc.ddpfPixelFormat.dwGBitMask = 0xff00;
    desc.ddpfPixelFormat.dwBBitMask = 0xff;
    Own<IDirectDrawSurface7> surface;
    HR(draw->CreateSurface(&desc, surface.out(), nullptr));
    DDBLTFX fill = {};
    fill.dwSize = sizeof(fill);
    fill.dwFillColor = 0x123456;
    HR(surface->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fill));
    DDSURFACEDESC2 lock = {};
    lock.dwSize = sizeof(lock);
    HR(surface->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_READONLY, nullptr));
    DWORD first = *static_cast<DWORD *>(lock.lpSurface);
    DWORD last = *reinterpret_cast<DWORD *>(static_cast<BYTE *>(lock.lpSurface) + 15 * lock.lPitch + 15 * 4);
    HR(surface->Unlock(nullptr));
    CHECK((first & 0xffffff) == 0x123456 && (last & 0xffffff) == 0x123456);
    std::puts("MAST_IOS_EXTRA: DirectDraw surface fill and pixels=passed");
    return true;
}

static bool drawing() {
    Own<IDWriteFactory> fonts;
    HR(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(fonts.out())));
    Own<IDWriteFontCollection> collection;
    HR(fonts->GetSystemFontCollection(collection.out()));
    CHECK(collection->GetFontFamilyCount() > 0);
    Own<IDWriteFontFamily> family;
    HR(collection->GetFontFamily(0, family.out()));
    Own<IDWriteLocalizedStrings> names;
    HR(family->GetFamilyNames(names.out()));
    CHECK(names->GetCount() > 0);
    std::printf("MAST_IOS_EXTRA: DirectWrite font families=%u\n", collection->GetFontFamilyCount());

    Own<IWICImagingFactory> images;
    HR(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(images.out())));
    Own<IWICBitmap> bitmap;
    HR(images->CreateBitmap(16, 16, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.out()));
    Own<ID2D1Factory> factory;
    HR(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.out()));
    D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties();
    properties.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    Own<ID2D1RenderTarget> target;
    HR(factory->CreateWicBitmapRenderTarget(bitmap.p, properties, target.out()));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 1, 0, 1));
    HR(target->EndDraw());
    BYTE pixels[16 * 16 * 4] = {};
    HR(bitmap->CopyPixels(nullptr, 64, sizeof(pixels), pixels));
    CHECK(pixels[0] == 0 && pixels[1] == 255 && pixels[2] == 0 && pixels[3] == 255);
    CHECK(pixels[sizeof(pixels) - 3] == 255);
    std::puts("MAST_IOS_EXTRA: Direct2D/WIC render and pixels=passed");
    return true;
}

static bool gdiplus() {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    CHECK(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok);
    bool passed;
    {
        Gdiplus::Bitmap bitmap(16, 16, PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(&bitmap);
        passed = graphics.Clear(Gdiplus::Color(255, 18, 52, 86)) == Gdiplus::Ok;
        Gdiplus::Color pixel;
        passed = passed && bitmap.GetPixel(8, 8, &pixel) == Gdiplus::Ok && pixel.GetValue() == 0xff123456;
    }
    Gdiplus::GdiplusShutdown(token);
    CHECK(passed);
    std::puts("MAST_IOS_EXTRA: GDI+ bitmap and pixel=passed");
    return true;
}

static bool services() {
    Own<IWbemLocator> locator;
    HR(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(locator.out())));
    Own<IWbemServices> system;
    BSTR name = SysAllocString(L"ROOT\\CIMV2");
    HRESULT connection = locator->ConnectServer(name, nullptr, nullptr, nullptr, 0, nullptr, nullptr, system.out());
    SysFreeString(name);
    HR(connection);
    Own<IWbemClassObject> os;
    name = SysAllocString(L"Win32_OperatingSystem=@");
    HRESULT object = system->GetObject(name, 0, nullptr, os.out(), nullptr);
    SysFreeString(name);
    HR(object);
    VARIANT architecture;
    VariantInit(&architecture);
    HR(os->Get(L"OSArchitecture", 0, &architecture, nullptr, nullptr));
    bool valid = architecture.vt == VT_BSTR && architecture.bstrVal && architecture.bstrVal[0];
    VariantClear(&architecture);
    CHECK(valid);
    Own<ITaskService> scheduler;
    HR(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(scheduler.out())));
    std::puts("MAST_IOS_EXTRA: WMI system read and TaskService creation=passed; no task registered");
    return true;
}

int main() {
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init)) return 1;
    bool passed = directdraw() && drawing() && gdiplus() && services();
    CoUninitialize();
    std::puts(passed ? "MAST_IOS_EXTRA: all passed" : "MAST_IOS_EXTRA: failed");
    return passed ? 0 : 1;
}
