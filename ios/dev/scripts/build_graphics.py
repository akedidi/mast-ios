#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build Mast's Mullion graphics bridge for iOS with the local Xcode SDK."""
import argparse
import os
from pathlib import Path
import subprocess

from project_paths import ROOT, MAST


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--llvm", type=Path, required=True)
    p.add_argument("--metal-cpp", type=Path, required=True)
    p.add_argument("--cmake-bin", type=Path, required=True)
    p.add_argument("--skip-llvm", action="store_true")
    p.add_argument("--link-only", action="store_true")
    a = p.parse_args()
    source = ROOT / "dependencies/llvm-project-23.1.6.src"
    built = MAST / "build/ios/llvm"
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    env = dict(os.environ, PATH=str(a.cmake_bin) + os.pathsep + os.environ["PATH"], IOS_SDK=sdk,
               LLVM_SOURCE=str(source), LLVM_BUILT=str(built), LIBCXX=str(source), METAL_CPP=str(a.metal_cpp.resolve()),
               LIBCXX_BUILT=str(MAST / "build/ios/cxx"),
               LLVM=str((MAST / "build/ios/apple-tools").resolve()), DARWIN=str((MAST / "build/ios/darwin").resolve()),
               SQLITE=str(Path(sdk) / "usr/include"), JOBS="3", ENGINES="1")
    if a.link_only:
        env["MAST_IOS_GRAPHICS_LINK_ONLY"] = "1"
    if not a.skip_llvm and not a.link_only:
        subprocess.run(["bash", "ios/mullion/llvm.sh", str(source), str(built)], cwd=MAST, env=env, check=True)
    if not a.link_only:
        cxx = MAST / "build/ios/cxx"
        clang = subprocess.check_output(["xcrun", "-f", "clang"], text=True).strip()
        subprocess.run(["cmake", "-G", "Ninja", "-S", str(source / "runtimes"), "-B", str(cxx), "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_SYSTEM_NAME=iOS",
                        "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_SYSROOT=" + sdk, "-DCMAKE_OSX_DEPLOYMENT_TARGET=17.4", "-DCMAKE_C_COMPILER=" + clang,
                        "-DCMAKE_CXX_COMPILER=" + clang + "++", "-DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY", "-DLLVM_ENABLE_RUNTIMES=libcxx;libcxxabi",
                        "-DLIBCXX_ENABLE_SHARED=OFF", "-DLIBCXX_ENABLE_STATIC=ON", "-DLIBCXXABI_ENABLE_SHARED=OFF", "-DLIBCXXABI_ENABLE_STATIC=ON",
                        "-DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON", "-DLIBCXX_INCLUDE_TESTS=OFF", "-DLIBCXXABI_INCLUDE_TESTS=OFF", "-DLIBCXX_INCLUDE_BENCHMARKS=OFF",
                        "-DLIBCXX_ENABLE_VENDOR_AVAILABILITY_ANNOTATIONS=OFF", "-DLIBCXXABI_USE_LLVM_UNWINDER=OFF"], env=env, check=True)
        # Older CMake can append an inherited C++17 flag after libc++'s explicit
        # C++26 flag. Remove that conflicting flag only from those build rules.
        ninja = cxx / "build.ninja"
        lines = ninja.read_text().splitlines(keepends=True)
        ninja.write_text("".join(line.replace(" -std=gnu++17", "") if "-std=c++26" in line else line for line in lines))
        subprocess.run(["ninja", "-C", str(cxx), "-j", "4", "cxx", "cxxabi"], env=env, check=True)
    subprocess.run(["bash", "ios/build.sh", "mullion"], cwd=MAST, env=env, check=True)


if __name__ == "__main__":
    main()
