#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Relink the already built native iOS graphics bridge, retaining its symbol map.

Run the generated Mullion Ninja build first after changing bridge sources.
This incremental step reuses the existing LLVM/libc++ archives and licences.
"""
from pathlib import Path
import subprocess

from project_paths import ROOT, MAST
OUT = MAST / "build/ios"


def main():
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    resource = subprocess.check_output(["xcrun", "clang", "-print-resource-dir"], text=True).strip()
    archives = [OUT / "mullion/libmullion.a", OUT / "cxx/lib/libc++.a", OUT / "cxx/lib/libc++abi.a"]
    llvm = sorted((OUT / "llvm/lib").glob("*.a"))
    for file in [OUT / "ends.o", OUT / "licences/mullion/metal-cpp.txt", *archives]:
        if not file.is_file():
            raise FileNotFoundError(file)
    if not llvm:
        raise RuntimeError("Build the native LLVM archives first")
    log = OUT / "bridge-mullion"
    log.mkdir(exist_ok=True)
    args = [str(OUT / "apple-tools/ld64.lld"), "-arch", "arm64", "-platform_version", "ios", "17.4", "26.0",
            "-dead_strip", "-no_fixup_chains", "-dylib", "-x", "-S", "-map", str(log / "link.map")]
    for symbol in ["mbi_bridge_entry", "mast_engine_begin", "mast_engine_leave", "mast_engine_end", "mast_engine_quiesce"]:
        args += ["-exported_symbol", "_" + symbol]
    args += ["-syslibroot", sdk, "-adhoc_codesign", "-install_name", "@rpath/libmullion.dylib", "-o", str(OUT / "Frameworks/libmullion.dylib"),
             str(OUT / "ends.o"), "-force_load", str(archives[0]), *map(str, archives[1:]), *map(str, llvm),
             "-lSystem", "-lc++", "-lobjc", "-lsqlite3", "-lz"]
    for name in ["Foundation", "CoreFoundation", "CoreGraphics", "CoreText", "ImageIO", "Security", "Network", "CFNetwork",
                 "AudioToolbox", "AVFAudio", "CoreMIDI", "UIKit", "GameController", "CoreHaptics", "Metal", "QuartzCore"]:
        args += ["-framework", name]
    args += ["-weak_framework", "MetalFX", resource + "/lib/darwin/libclang_rt.ios.a"]
    subprocess.run(args, check=True)
    print("Relinked native iOS graphics bridge; symbol map:", log / "link.map")


if __name__ == "__main__":
    main()
