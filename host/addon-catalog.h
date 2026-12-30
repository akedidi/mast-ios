// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The packages.
enum { NOTHING, VC2005, VC2008, VC2010, VC2012, VC2013, VC14, DIRECTX, OPENAL, PHYSX };
static const char *const addon_names[] = {NULL, "Microsoft Visual C++ 2005", "Microsoft Visual C++ 2008", "Microsoft Visual C++ 2010", "Microsoft Visual C++ 2012",
    "Microsoft Visual C++ 2013", "Microsoft Visual C++ 2015-2022", "Microsoft DirectX End-User Runtime", "OpenAL", "NVIDIA PhysX System Software"};
static inline const char *machine_name(uint32_t machine) { return machine == 0x14C ? "x86" : machine == 0xAA64 ? "arm64" : "x64"; }

// The package that has a DLL, whose name is in small letters. Those of Visual C++ by "Determining which DLLs to redistribute" and
// "Visual C++ compiler and runtime versions" on learn.microsoft.com; those that end in `d` are for developers, and no package has them.
static inline int package_of(const char *dll) {
    static const char *const visual[] = {"msvcp", "msvcr", "vcruntime", "concrt", "vccorlib", "vcomp", "vcamp", "mfcm", "mfc", "atl"};
    for (size_t i = 0; i < sizeof visual / sizeof *visual; i++) {
        size_t n = strlen(visual[i]);
        if (strncmp(dll, visual[i], n) || dll[n] < '0' || dll[n] > '9') continue;
        char *rest;
        long version = strtol(dll + n, &rest, 10);
        size_t left = strcspn(rest, ".");
        if (left && rest[left - 1] == 'd' && (left == 1 || rest[left - 2] == 'u' || (rest[left - 2] >= '0' && rest[left - 2] <= '9'))) return NOTHING;
        return version == 80 ? VC2005 : version == 90 ? VC2008 : version == 100 ? VC2010 : version == 110 ? VC2012 : version == 120 ? VC2013 : version == 140 ? VC14 : NOTHING;
    }
    static const char *const direct[] = {"d3dx9_", "d3dx10", "d3dx11_", "d3dcompiler_3", "d3dcompiler_40", "d3dcompiler_41", "d3dcompiler_42", "d3dcompiler_43", "d3dcsx_", "xinput1_1.", "xinput1_2.", "xinput1_3.", "xaudio2_", "x3daudio1_", "xactengine", "xapofx1_"};
    for (size_t i = 0; i < sizeof direct / sizeof *direct; i++) if (!strncmp(dll, direct[i], strlen(direct[i]))) return DIRECTX;
    if (!strcmp(dll, "openal32.dll")) return OPENAL;
    if (!strncmp(dll, "physxloader", 11)) return PHYSX;
    return NOTHING;
}
static inline bool has_kinds(int package) { return package >= VC2005 && package <= VC14; }

static inline const char *addon_label(int package, uint32_t machine, char *name, size_t space) {
    if (!package) return NULL;
    if (!has_kinds(package)) return addon_names[package];
    snprintf(name, space, "%s (%s)", addon_names[package], machine_name(machine));
    return name;
}

static inline const char *addon_name(const char *dll, uint32_t machine) {
    static _Thread_local char name[128];
    if (!dll) return NULL;
    char low[128];
    snprintf(low, sizeof low, "%s", dll);
    for (char *p = low; *p; p++) *p = (char)tolower((unsigned char)*p);
    return addon_label(package_of(low), machine, name, sizeof name);
}
