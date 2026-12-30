// SPDX-License-Identifier: AGPL-3.0-only
// Native MBI/COM probe with a synthetic display, not Windows execution.
#include <mbi.h>
#include <d3d8.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>

int main(int argc, char **argv) {
    assert(argc == 4);
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    auto entry = (mbi_bridge_entry_function)dlsym(library, "mbi_bridge_entry"); assert(entry);
    auto bridge = entry(); assert(bridge && bridge->abi_version == MBI_ABI_VERSION);
    mbi_host h{}; h.size = sizeof h; h.abi_version = MBI_ABI_VERSION;
    h.log = [](mbi_log_level, const char *s) { fprintf(stderr, "%s\n", s); };
    h.log_wanted = [](mbi_log_level) -> int { return 1; };
    h.setting = [](const char *, char *to, size_t room) -> size_t { if (room) *to = 0; return 0; };
    h.cache_folder = [](char *to, size_t room) -> size_t { if (room) *to = 0; return 0; };
    h.program_name = h.cache_folder;
    h.program_path = h.cache_folder;
    h.program_export = [](const char *, const char *) -> mbi_addr { return 0; };
    h.describe_program_function = [](mbi_addr, const char *, const void *const *) -> mbi_status { return MBI_OK; };
    h.function_for_program = [](void *f, const char *, const void *const *) -> mbi_addr { return (mbi_addr)f; };
    h.display_info = [](uint32_t n, mbi_display *d) -> mbi_status {
        if (n) return MBI_FAILED;
        *d = {}; d->size = sizeof *d; d->id = 1; d->monitor = 1;
        d->width = 640; d->height = 480; d->headroom = 1;
        d->mode = {640,480,60,1}; d->mode_count = 1;
        return MBI_OK;
    };
    h.display_mode = [](uint32_t n, uint32_t index, mbi_display_mode *mode) -> mbi_status {
        if (n || index) return MBI_FAILED;
        *mode = {640,480,60,1}; return MBI_OK;
    };
    static const char *vulkanPath = argv[2], *drawPath = argv[3];
    static const mbi_host *host = &h;
    h.bridge_dependency = [](const char *name) -> void * {
        const char *path = !strcmp(name, "MetalVulkan") ? vulkanPath : !strcmp(name, "ddraw") ? drawPath : nullptr;
        if (!path) return nullptr;
        void *image = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        auto entry = image ? (mbi_bridge_entry_function)dlsym(image, "mbi_bridge_entry") : nullptr;
        const mbi_bridge *dependency = entry ? entry() : nullptr;
        return dependency && dependency->process_attach(host) == MBI_OK ? image : nullptr;
    };
    assert(bridge->process_attach(&h) == MBI_OK);
    bool old = false, seven = false, eight = false;
    for (size_t i = 0; i < bridge->interface_count; i++) {
        old |= !strcmp(bridge->interfaces[i].name, "IDirect3D3");
        seven |= !strcmp(bridge->interfaces[i].name, "IDirect3D7");
        eight |= !strcmp(bridge->interfaces[i].name, "IDirect3D8");
    }
    assert(old && seven && eight);
    IDirect3D8 *object = nullptr;
    for (size_t m = 0; m < bridge->module_count; m++) {
        auto &module = bridge->modules[m];
        if (strcmp(module.name, "d3d8.dll")) continue;
        for (size_t i = 0; i < module.export_count; i++) {
            auto &e = module.exports[i];
            if (e.name && !strcmp(e.name, "Direct3DCreate8"))
                object = ((IDirect3D8 *(*)(UINT))e.function)(D3D_SDK_VERSION);
        }
    }
    if (!object) {
        puts("{\"nativeMBIOnly\":true,\"syntheticDisplay\":true,\"legacyInterfaces\":true,\"d3d8Object\":false,\"renderingVerified\":false}");
        fputs("Direct3DCreate8 returned null on this GPU\n", stderr);
        return 2;
    }
    UINT adapters = object->GetAdapterCount();
    assert(adapters > 0);
    object->Release();
    printf("{\"nativeMBIOnly\":true,\"syntheticDisplay\":true,\"legacyInterfaces\":true,\"d3d8Object\":true,\"adapters\":%u,\"renderingVerified\":false}\n", adapters);
    if (bridge->process_detach) bridge->process_detach();
}
