#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build the Windows x86-64 validation programs used on the physical Duo."""
import argparse
from pathlib import Path
import subprocess

from project_paths import ROOT, MAST


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--llvm", type=Path, required=True)
    a = p.parse_args()
    out = ROOT / "artifacts/Programs/Mast-validation"
    out.mkdir(parents=True, exist_ok=True)
    compiler = a.llvm / "x86_64-w64-mingw32-clang"
    subprocess.run([str(compiler) + "++", "-std=c++20", "-O1", "-Wall", "-static", "-s",
                    str(ROOT / "tests/windows_upscale_quality.cpp"), "-o", str(out / "upscale-quality.exe")], check=True)
    for source, name, libraries in (("windows_smoke", "smoke", []), ("windows_window", "window", ["-lgdi32", "-luser32"]),
                                    ("windows_bridges", "bridges", ["-lwinmm", "-lxinput", "-lwinhttp"]), ("windows_resources", "resources", []),
                                    ("windows_memory", "memory", [])):
        subprocess.run([str(compiler), "-O1", "-Wall", str(ROOT / "tests" / (source + ".c")), *libraries, "-o", str(out / (name + ".exe"))], check=True)
    subprocess.run([str(compiler), "-O1", "-Wall", str(ROOT / "tests/windows_desktop.c"), "-luser32", "-lgdi32", "-o", str(out / "desktop.exe")], check=True)
    subprocess.run([str(compiler) + "++", "-std=c++20", "-O2", "-Wall", "-Wno-missing-field-initializers", "-static", "-s",
                    str(MAST / "src/mullion/mast-tests/d3d12.cpp"), "-ld3d12", "-ldxgi", "-o", str(out / "d3d12.exe")], check=True)
    subprocess.run([str(compiler) + "++", "-std=c++20", "-O1", "-Wall", "-static", "-s",
                    str(ROOT / "tests/windows_extra_bridges.cpp"), "-lddraw", "-ld2d1", "-ldwrite", "-lwindowscodecs", "-lgdiplus",
                    "-lole32", "-loleaut32", "-luuid", "-ldxguid", "-lwbemuuid", "-o", str(out / "extra-bridges.exe")], check=True)
    # These open-source NGX clients exercise the existing Mullion -> MetalFX bridge.
    # They do not run NVIDIA's proprietary model or establish game compatibility.
    for name in ("dlss11", "dlss12", "dlss12-lifecycle"):
        source = "dlss12" if name == "dlss12-lifecycle" else name
        subprocess.run([str(compiler) + "++", "-std=c++20", "-O2", "-Wall", "-Wno-unused-function",
                        "-DWIDL_EXPLICIT_AGGREGATE_RETURNS", "-static", "-s",
                        *(["-DMAST_NGX_LIFECYCLE=1"] if name == "dlss12-lifecycle" else []),
                        str(MAST / "src/mullion/mast-tests" / (source + ".cpp")),
                        "-o", str(out / (name + ".exe"))], check=True)
    print(out)


if __name__ == "__main__":
    main()
