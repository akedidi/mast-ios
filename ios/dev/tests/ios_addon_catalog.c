// SPDX-License-Identifier: AGPL-3.0-only
#include "ios/ios.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    assert(!strcmp(mast_addon_name("MSVCP140.dll", 0x14c), "Microsoft Visual C++ 2015-2022 (x86)"));
    assert(!strcmp(mast_addon_name("mfc90deu.dll", 0x8664), "Microsoft Visual C++ 2008 (x64)"));
    assert(!strcmp(mast_addon_name("vcruntime140_1.dll", 0xaa64), "Microsoft Visual C++ 2015-2022 (arm64)"));
    assert(!strcmp(mast_addon_name("d3dx9_43.dll", 0x8664), "Microsoft DirectX End-User Runtime"));
    assert(!strcmp(mast_addon_name("OpenAL32.dll", 0x8664), "OpenAL"));
    assert(!strcmp(mast_addon_name("PhysXLoader64.dll", 0x8664), "NVIDIA PhysX System Software"));
    assert(!mast_addon_name("msvcp140d.dll", 0x8664));
    assert(!mast_addon_name("vcruntime140_1d.dll", 0x8664));
    assert(!mast_addon_name("user32.dll", 0x8664));
    assert(!mast_addon_name(NULL, 0x8664));
    puts("PASS: architecture-specific redistributables, DirectX, OpenAL, PhysX and unsupported DLLs");
}
