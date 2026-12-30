#!/usr/bin/env python3
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
"""Build iOS Vulkan, OpenGL, OpenCL and legacy Direct3D bridges."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

MAST = Path(__file__).resolve().parents[2]


def run(*args, **kwargs):
    print("+", *map(str, args), flush=True)
    return subprocess.run(list(map(str, args)), cwd=MAST, check=True, **kwargs)


def capture(*args):
    return subprocess.check_output(list(map(str, args)), cwd=MAST, text=True)


def check_platform(binary, simulator=False):
    wanted = "IOSSIMULATOR" if simulator else "IOS"
    data = capture("xcrun", "vtool", "-show-build", binary)
    platforms = re.findall(r"^\s*platform (\S+)", data, re.M)
    if platforms != [wanted] or capture("lipo", "-archs", binary).strip() != "arm64":
        raise ValueError(f"{binary} must target arm64 {wanted}, found {platforms}")
    return data


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("engine", choices=["vulkan", "opengl", "opencl", "legacy"])
    p.add_argument("--simulator", action="store_true")
    p.add_argument("--runtime-only", action="store_true", help="OpenCL diagnostic build without the compiler; cannot be staged")
    p.add_argument("--compiler-framework", type=Path)
    p.add_argument("--stage", type=Path, help="Explicit Mast iOS build output receiving the bridge/resources; no app installation")
    p.add_argument("--build-dir", type=Path, help="Reuse a bridge build directory for this SDK")
    p.add_argument("--cmake", default=shutil.which("cmake"))
    p.add_argument("--ninja", default=shutil.which("ninja"))
    p.add_argument("--meson", default=shutil.which("meson"))
    p.add_argument("--glslang", default=shutil.which("glslang") or shutil.which("glslangValidator"))
    p.add_argument("--jobs", type=int, default=2)
    a = p.parse_args()
    if not a.cmake or not a.ninja:
        p.error("Supply --cmake and --ninja, or put them in PATH")
    if a.jobs < 1:
        p.error("--jobs must be positive")
    if a.compiler_framework and a.engine != "opencl":
        p.error("--compiler-framework is specific to OpenCL")
    if a.runtime_only and a.engine != "opencl":
        p.error("--runtime-only is specific to OpenCL")
    if a.stage and (a.simulator or a.runtime_only):
        p.error("Only complete device builds may be staged into Mast")
    if a.engine == "legacy" and (not a.meson or not a.glslang):
        p.error("Legacy D3D requires --meson and --glslang, or both in PATH")
    if a.compiler_framework:
        a.compiler_framework = a.compiler_framework.resolve()
        compiler = a.compiler_framework / "MetalCLCompiler"
        check_platform(compiler, a.simulator)
        if not re.search(r"\b_mcl_compiler_create$", capture("xcrun", "nm", "-gU", compiler), re.M):
            p.error(f"{compiler} does not export mcl_compiler_create")
    if a.engine == "opencl" and not a.runtime_only and not a.compiler_framework:
        p.error("OpenCL requires a matching iOS MetalCLCompiler.framework; use --runtime-only for diagnostics")

    sdk = "iphonesimulator" if a.simulator else "iphoneos"
    out = MAST / "build/ios-graphics-bridges/integrated" / f"{a.engine}-{'simulator' if a.simulator else 'device'}"
    if a.build_dir:
        out = a.build_dir.resolve()
    options = ["-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={Path(a.ninja).resolve()}",
               "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_SYSTEM_NAME=iOS", f"-DCMAKE_OSX_SYSROOT={sdk}",
               "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=17.4"]
    if a.engine == "legacy":
        if a.stage:
            for library, function in (("libmetalvulkan.dylib", "metalvulkan_get_instance_proc_addr"),
                                      ("libmast-ddraw.dylib", "mast_DirectDrawCreateEx")):
                dependency = a.stage / "Frameworks" / library
                check_platform(dependency)
                if not re.search(rf"\b_{function}$", capture("xcrun", "nm", "-gU", dependency), re.M):
                    p.error(f"{dependency} does not export {function}")
        source = MAST / "src/metalvulkan"
        prepared = source / "build/mast-sources-ios"
        run("bash", source / "mast/prepare-dxvk.sh", prepared)
        out.mkdir(parents=True, exist_ok=True)
        cross = out / "ios.ini"
        target = "arm64-apple-ios17.4" + ("-simulator" if a.simulator else "")
        sdk_path = capture("xcrun", "--sdk", sdk, "--show-sdk-path").strip()
        text = "[binaries]\n"
        for language, compiler in [("c", "clang"), ("cpp", "clang++"), ("objcpp", "clang++")]:
            text += f"{language} = " + repr(["xcrun", "--sdk", sdk, compiler]) + "\n"
        text += "ar = 'ar'\nstrip = 'strip'\n[host_machine]\nsystem = 'darwin'\ncpu_family = 'aarch64'\ncpu = 'arm64'\nendian = 'little'\n[built-in options]\n"
        for language in ["c", "cpp", "objcpp"]:
            for kind in ["args", "link_args"]:
                text += f"{language}_{kind} = " + repr(["-target", target, "-isysroot", sdk_path]) + "\n"
        cross.write_text(text)
        env = dict(os.environ, PATH=str(Path(a.glslang).resolve().parent) + os.pathsep
                   + str(Path(a.ninja).resolve().parent) + os.pathsep + os.environ["PATH"])
        setup = [a.meson, "setup", out / "build", prepared / "dxvk", "--cross-file", cross,
                 "--wrap-mode=nodownload", "--buildtype=release", f"-Dmast_include={MAST / 'include'}",
                 "-Dmast_legacy=true", "-Denable_dxgi=false", "-Denable_d3d10=false", "-Denable_d3d11=false",
                 f"-Dmast_ios_lifecycle={MAST / 'ios/ends.c'}"]
        for backend in ["glfw", "sdl2", "sdl3", "xcb", "wayland"]:
            setup += [f"-Dnative_{backend}=disabled"]
        if (out / "build/meson-private/coredata.dat").exists():
            setup += ["--reconfigure"]
        run(*setup, env=env)
        run(a.ninja, "-C", out / "build", "-j", a.jobs, "src/mast/libdxvk.dylib", env=env)
        binary = out / "build/src/mast/libdxvk.dylib"
        descriptor = MAST / "ios/legacy.conf"
        folder = "DXVK"
        dxvk = prepared / "dxvk"
        licenses = [dxvk / "LICENSE", dxvk / "include/native/directx/COPYING.MinGW-w64.txt",
                    dxvk / "include/spirv/LICENSE", dxvk / "include/vulkan/LICENSE.md",
                    *sorted((dxvk / "include/vulkan/LICENSES").glob("*.txt")),
                    dxvk / "subprojects/libdisplay-info/LICENSE", dxvk / "subprojects/dxbc-spirv/LICENSE"]
    elif a.engine == "vulkan":
        source = MAST / "src/metalvulkan"
        prepared = source / "build/mast-sources-ios"
        run("bash", source / "mast/prepare-sources.sh", prepared)
        cmake_source = source / "mast"
        options += [f"-DMBI_FOLDER={MAST / 'include'}", f"-DMOLTENVK_FOLDER={prepared / 'MoltenVK'}",
                    f"-DMAST_IOS_LIFECYCLE_SOURCE={MAST / 'ios/ends.c'}", "-DMAST_BRIDGE_VERSION=1.4.3-ios"]
        revision = re.search(r"^MOLTENVK_REV=(\S+)", (source / "scripts/fetch-sources.sh").read_text(), re.M).group(1)
        options += [f"-DMOLTENVK_REVISION={revision}"]
        binary = out / "libmetalvulkan.dylib"
        descriptor = source / "mast/bridge.conf"
        folder = "MetalVulkan"
        mvk = prepared / "MoltenVK"
        licenses = [source / "LICENSE", mvk / "LICENSE", mvk / "External/SPIRV-Cross/LICENSE",
                    mvk / "External/Vulkan-Headers/LICENSE.md", mvk / "External/Vulkan-Headers/LICENSES/MIT.txt",
                    mvk / "External/cereal/LICENSE"]
    elif a.engine == "opengl":
        source = MAST / "src/winemetalgl"
        cmake_source = source / "mast"
        options += [f"-DMBI_FOLDER={MAST / 'include'}", f"-DMAST_IOS_LIFECYCLE_SOURCE={MAST / 'ios/ends.c'}"]
        binary = out / "libwinemetalgl.dylib"
        descriptor = source / "mast/bridge.conf"
        folder = "WineMetalGL"
        licenses = [source / "LICENSE", *sorted((source / "LICENSES").glob("*.txt"))]
    else:
        source = MAST / "src/metalcl"
        cmake_source = MAST / "ios/metalcl"
        options += [f"-DMAST_OPENCL_RUNTIME_ONLY={'ON' if a.runtime_only else 'OFF'}",
                    f"-DMETALCL_COMPILER_FRAMEWORK={a.compiler_framework or ''}"]
        binary = out / "libmetalcl.dylib"
        descriptor = source / "src/mast/bridge.conf"
        folder = "MetalCL"
        licenses = [source / "LICENSE", *sorted((source / "LICENSES").glob("*")), source / "vendor/opencl-headers/LICENSE",
                    source / "vendor/spirv-headers/LICENSE", source / "vendor/libclc/LICENSE.TXT",
                    source / "vendor/libclc/CREDITS.TXT", source / "vendor/llvm-downgrade/LICENSE.TXT"]
    if a.engine != "legacy":
        run(a.cmake, "-S", cmake_source, "-B", out, *options)
        target_args = ["--target", "mastbridge"] if a.engine == "opengl" else []
        run(a.cmake, "--build", out, "-j", a.jobs, *target_args)
    check_platform(binary, a.simulator)
    symbols = capture("xcrun", "nm", "-gU", binary)
    for name in ["mbi_bridge_entry", "mast_engine_begin", "mast_engine_leave", "mast_engine_end"]:
        if not re.search(rf"\b_{name}$", symbols, re.M):
            raise ValueError(f"{binary} lacks {name}")

    if a.stage:
        stage = a.stage.resolve()
        frameworks = stage / "Frameworks"
        resources = stage / "resources/bridges" / folder
        notices = stage / "licences" / folder
        # One copy: libraries contain process-global state and Vulkan has
        # Objective-C classes. Never clone binaries and claim isolated copies.
        for path in [frameworks, resources, notices]:
            path.mkdir(parents=True, exist_ok=True)
        target = frameworks / binary.name
        shutil.copy2(binary, target)
        run("install_name_tool", "-id", f"@rpath/{target.name}", target)
        if a.compiler_framework:
            shutil.copytree(a.compiler_framework, frameworks / a.compiler_framework.name, dirs_exist_ok=True)
        shutil.copy2(descriptor, resources / "bridge.conf")
        for i, license in enumerate(licenses):
            if license.is_file():
                shutil.copy2(license, notices / f"{i}-{license.name}")
        (notices / "ios-status.json").write_text(json.dumps({
            "engine": a.engine, "copies": 1, "reusable": False,
            "windowsExecutionValidated": False, "deviceExecutionValidated": False,
            "compilerIncluded": bool(a.compiler_framework),
        }, indent=2) + "\n")
        run("codesign", "--force", "--sign", "-", target)
    print(f"Built {binary}. Windows execution and device validation remain separate checks.")


if __name__ == "__main__":
    main()
