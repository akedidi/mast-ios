#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise the notification host with disposable folders, no guest/app install.

Native tests use ASan/UBSan. --simulator additionally spawns only these own test
executables on an already booted simulator; it does not launch or alter an app.
"""
import argparse
import json
from pathlib import Path
import subprocess

from project_paths import ROOT, MAST


def run(command, log, timeout=90):
    with log.open("w") as stream:
        result = subprocess.run(list(map(str, command)), cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"Command failed ({result.returncode}); see {log}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--simulator", help="UUID of an already booted simulator")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/notifications")
    parser.add_argument("--reports", type=Path, default=ROOT / "reports/component-parity/notifications")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    args.reports.mkdir(parents=True, exist_ok=True)
    (args.reports / "result.json").unlink(missing_ok=True)
    reports = []
    base = ["xcrun", "clang", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-O1", "-g", "-I", MAST]
    for name, small, production, threads in [("host", False, False, False), ("host-small", True, False, False),
                                               ("host-production-interval", False, True, False), ("real-threads", False, False, True)]:
        executable = args.output / name
        sources = [MAST / "ios/changes.c"]
        sources += [MAST / "ios/threads.c"] if threads else []
        sources += [ROOT / "tests" / ("ios_file_changes_threads.c" if threads else "ios_file_changes.c")]
        options = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        options += ["-DMAST_TEST_PAUSE_NS=250000000"] if production else ["-DMAST_IOS_CHANGE_POLL_NS=10000000"]
        if small:
            options += ["-DMAST_IOS_CHANGE_LIMIT=32"]
        run([*base, *options, *sources, "-o", executable], args.reports / (name + "-build.log"))
        run([executable], args.reports / (name + ".log"))
        reports.append(dict(name=name, passed=True, sanitizers=["address", "undefined"], nativeExecution="macOS"))
    if args.simulator:
        sdk = subprocess.check_output(["xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"], text=True).strip()
        for threads in (False, True):
            name = "simulator-real-threads" if threads else "simulator-small"
            executable = args.output / name
            sources = [MAST / "ios/changes.c"]
            if threads:
                sources += [MAST / "ios/threads.c"]
            sources += [ROOT / "tests" / ("ios_file_changes_threads.c" if threads else "ios_file_changes.c")]
            options = ["-target", "arm64-apple-ios17.4-simulator", "-isysroot", sdk, "-DMAST_IOS_CHANGE_POLL_NS=10000000"]
            if not threads:
                options += ["-DMAST_IOS_CHANGE_LIMIT=32"]
            run([*base, *options, *sources, "-o", executable], args.reports / (name + "-build.log"))
            run(["xcrun", "simctl", "spawn", args.simulator, executable.resolve()], args.reports / (name + ".log"))
            reports.append(dict(name=name, passed=True, simulator=args.simulator, scope="Standalone backend process; no app sandbox or Windows-guest conformance claim"))
    (args.reports / "result.json").write_text(json.dumps(dict(passed=True, suites=reports,
        deviceExecution=False, windowsGuestExecution=False, note="Physical-device and Windows API end-to-end validation remain outstanding."), indent=2) + "\n")
    print(f"Passed {len(reports)} notification suites; reports: {args.reports}")


if __name__ == "__main__":
    main()
