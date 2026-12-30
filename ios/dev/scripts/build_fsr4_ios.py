#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build the separately licensed WinMac FSR4 adapter for native iOS arm64.

Ported from sahib453/WinMac, commit 1cff14ca14533bc285e911e0a8a3c1ee39a682ee,
tools/macos/fsr4/build.sh. The original and its licences live in ports/winmac.
No runtime or model is downloaded, and the original Mac installation is read-only.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

from project_paths import ROOT, MAST


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", type=Path, required=True, help="Prepared fsr4-native-macos crossover-v4.7 folder")
    parser.add_argument("--stage-resources", action="store_true", help="Copy local model resources and recompile graph shaders for iOS")
    args = parser.parse_args()
    runtime = args.runtime.resolve()
    out = MAST / "build/ios/fsr4"
    out.mkdir(parents=True, exist_ok=True)
    port = ROOT / "ports/winmac"
    stage = out / "builder"
    shutil.copytree(port / "tools", stage / "tools", dirs_exist_ok=True)
    script = stage / "tools/macos/fsr4/build.sh"
    text = script.read_text()
    original = '/usr/bin/clang++ -arch "$arch" -std=c++17 -fobjc-arc -mmacosx-version-min=26.0'
    replacement = 'xcrun --sdk iphoneos clang++ -target arm64-apple-ios26.0 -isysroot "$SDKROOT" -std=c++17 -fobjc-arc'
    if text.count(original) != 1:
        raise RuntimeError("WinMac compiler invocation changed")
    text = text.replace(original, replacement)
    text = text.replace('-fvisibility=hidden', '-fvisibility=default')
    text = text.replace('path.write_text(source)', 'source = source.replace("@available(macOS 26.0,*)", "@available(macOS 26.0, iOS 26.0,*)")\npath.write_text(source)')
    # Bundled resources cannot name the original Mac's absolute home directory.
    # Resolve a single explicit token against this runtime's root, then retain
    # the upstream initializer size/hash validation without modification.
    anchor = 'path.write_text(source)'
    relocation = '''session_path = out / "fsr412_session.inc"
session = session_path.read_text()
session = session.replace('NSString *initializer=manifest[@"initializer"];',
    'NSString *initializer=manifest[@"initializer"]; if ([initializer hasPrefix:@"@FSR4_ROOT@/"]) initializer=[ns(root_) stringByAppendingPathComponent:[initializer substringFromIndex:12]];')
session_path.write_text(session)
'''
    text = text.replace(anchor, anchor + '\n' + relocation)
    text = text.replace("\nSOURCE\n", '\nextern "C" void mast_fsr4_release_runtime(void) { std::lock_guard<std::mutex> lock(gate); active.reset(); gpuFailed.store(false); resetHistory.store(false); }\nSOURCE\n')
    script.write_text(text)
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    env = dict(os.environ, WINMAC_BRIDGE_ARCH="arm64", SDKROOT=sdk)
    subprocess.run(["sh", str(script), str(runtime), str(out / "adapter.o")], env=env, check=True)
    subprocess.run(["xcrun", "--sdk", "iphoneos", "clang++", "-target", "arm64-apple-ios26.0", "-isysroot", sdk,
                    "-std=c++17", "-fobjc-arc", "-O2", "-fvisibility=hidden", "-I" + str(out),
                    "-dynamiclib", str(ROOT / "ports/fsr4/MastFSR4.mm"), str(out / "adapter.o"),
                    "-framework", "Foundation", "-framework", "Metal", "-framework", "MetalFX",
                    "-install_name", "@rpath/libmast-fsr4.dylib", "-o", str(out / "libmast-fsr4.dylib")], env=env, check=True)
    if args.stage_resources:
        resources = out / "resources/MastFSR4"
        for name in ["src", "third_party"]:
            shutil.copytree(runtime / name, resources / name, dirs_exist_ok=True)
        for name in ("fsr412_native_1080", "fsr412_model"):
            shutil.copytree(runtime / "build" / name, resources / "build" / name, dirs_exist_ok=True)
        variants = []
        for depth in (0, 1):
            for ae in (0, 1):
                name = f"fsr412_1080_di{depth}_lm1_jm0_cs0_ae{ae}_o1_up0_pc1_v5"
                source = runtime / "build" / name
                if not (source / "bindings.json").is_file():
                    # Prepare missing public shader variants in this build tree;
                    # never write to the Mac's installed runtime or fetch weights.
                    generated = out / "generated-graphs"
                    source = generated / name
                    subprocess.run([sys.executable, str(runtime / "tools/fsr412/compile_fsr412.py"),
                                    "--root", str(runtime), "--builddir", str(generated), "--outdir", str(source),
                                    "--res", "1080", "--depth-inverted", str(depth), "--low-res-mv", "1",
                                    "--jittered-mv", "0", "--colorspace", "0", "--auto-exposure", str(ae),
                                    "--optimize", "1", "--external-post-cnb", "1"],
                                   env=dict(env, PYTHONDONTWRITEBYTECODE="1"), check=True)
                shutil.copytree(source, resources / "build" / name, dirs_exist_ok=True)
                variants.append(name)
        for manifest in resources.rglob("*.json"):
            source = manifest.read_text()
            if str(runtime) in source:
                manifest.write_text(source.replace(str(runtime), "@FSR4_ROOT@"))
        shaders = sorted((resources / "build").rglob("*.metal"))
        def compile_shader(source):
            air = source.with_suffix(".ios.air")
            subprocess.run(["xcrun", "--sdk", "iphoneos", "metal", "-target", "air64-apple-ios26.0", "-std=metal3.2",
                            "-O2", "-c", str(source), "-o", str(air)], check=True)
            subprocess.run(["xcrun", "--sdk", "iphoneos", "metallib", str(air), "-o", str(source.with_suffix(".metallib"))], check=True)
            air.unlink()
        with ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(compile_shader, shaders))
        (out / "resources.json").write_text(json.dumps({"shadersRecompiledForIOS": len(shaders), "root": str(resources), "model": "FSR 4.1.2 INT8 Lite", "tier": 1080, "variants": variants}, indent=2))
        print("Staged iOS resources; recompiled shaders:", len(shaders))
    print("Built iOS FSR4 adapter:", out / "adapter.o")


if __name__ == "__main__":
    main()
