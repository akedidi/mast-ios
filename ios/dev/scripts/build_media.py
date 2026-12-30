#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build Mast's existing Media Foundation bridge with the Xcode iOS SDK."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

from project_paths import ROOT, MAST


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm", type=Path, required=True)
    parser.add_argument("--skip-ffmpeg", action="store_true")
    args = parser.parse_args()
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
    built = MAST / "build/ios/ffmpeg-built"
    env = dict(os.environ, LLVM=str(args.llvm.resolve()), IOS_SDK=sdk,
               DARWIN=str(MAST / "build/ios/darwin"), FFMPEG_BUILT=str(built), JOBS="8")
    env["PATH"] = str(ROOT / ".build-tools/bin") + os.pathsep + env["PATH"]
    if not args.skip_ffmpeg:
        subprocess.run(["bash", "third_party/fetch.sh", "dav1d", "ffmpeg"], cwd=MAST, env=env, check=True)
        subprocess.run(["bash", "ios/media/ffmpeg.sh", "src/dav1d", "src/ffmpeg", str(built)], cwd=MAST, env=env, check=True)
    subprocess.run([sys.executable, str(ROOT / "scripts/build_ios.py"), "--llvm", str(args.llvm),
                    "--skip-core", "--parts", "media", "app"], cwd=ROOT, env=env, check=True)


if __name__ == "__main__":
    main()
