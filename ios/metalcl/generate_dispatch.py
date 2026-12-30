#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Capture the upstream generator's output without shell redirection in CMake."""
from pathlib import Path
import subprocess
import sys

root, output, *sources = sys.argv[1:]
root = Path(root)
with Path(output).open("w") as target:
    subprocess.run([sys.executable, str(root / "tools/gen/gen_dispatch.py"),
                    str(root / "vendor/opencl-headers/CL/cl_icd.h"), *sources],
                   stdout=target, check=True)
