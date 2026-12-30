#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Run Windows service probes inside an already built iOS Simulator runtime."""
import argparse
import fcntl
import hashlib
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import tempfile
import time

from project_paths import ROOT, MAST

BUNDLE = "fr.aniskedidi.mast.windows-services-tests"
NETWORK_LINES = (
    "listens 1, connected 1 and 1, in order 1",
    "wrong kind 0, plain 1, with module 1",
    "udp 1, six 1, sizes ",
    "bad family 87, bad class 87",
)
FOLDER_LINES = ("FOLDER shared parent and child", "FOLDER isolated")


def run(*args):
    return subprocess.check_output(list(map(str, args)), cwd=MAST, text=True).strip()


def build_app(args, app):
    app.mkdir()
    windows = args.llvm.resolve() / "x86_64-w64-mingw32-clang"
    tests = ROOT / "tests"
    run(windows, "-O1", tests / "windows_ios_services.c", "-lgdi32", "-lcomdlg32", "-luser32", "-o", app / "probe.exe")
    run(windows, "-O1", "tests/webview/control.c", "-lole32", "-loleaut32", "-luuid", "-luser32", "-o", app / "webview.exe")
    if args.with_network:
        run(windows, "-O1", "-nostartfiles", "-Wl,-e,start", "tests/narrow/tables.c", "-liphlpapi",
            "-lws2_32", "-luser32", "-o", app / "socket-tables.exe")
    if args.with_folders:
        run(windows, "-O1", tests / "windows_shared_folder.c", "-o", app / "folder-probe.exe")
        shutil.copytree(args.build_dir / "Frameworks", app / "Frameworks")
    shutil.copytree(args.resources, app / "MastResources")
    archives = [args.build_dir / name for name in ("libmast.a", "runtime.a", "libreaders.a")]
    frameworks = ("UIKit", "Foundation", "CoreFoundation", "CoreGraphics", "CoreText",
                  "ImageIO", "Security", "WebKit", "UniformTypeIdentifiers")
    link_frameworks = [part for name in frameworks for part in ("-framework", name)]
    run("xcrun", "--sdk", "iphonesimulator", "clang", "-target", "arm64-apple-ios17.4-simulator",
        "-isysroot", run("xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"),
        "-O1", "-fobjc-arc", "-fblocks", "-Wall", "-Werror", "-Wno-deprecated-declarations", "-I", MAST,
        tests / "ios_windows_services.m", *archives, "-Wl,-export_dynamic", "-Wl,-no_fixup_chains",
        *link_frameworks, "-lcompression", "-lresolv", "-o", app / "WindowsServices")
    info = {
        "CFBundleIdentifier": BUNDLE,
        "CFBundleExecutable": "WindowsServices",
        "CFBundleName": "Mast Windows Services Tests",
        "CFBundlePackageType": "APPL",
        "MinimumOSVersion": "17.4",
        "UIDeviceFamily": [1, 2],
        "UILaunchScreen": {},
        "UIApplicationSceneManifest": {
            "UIApplicationSupportsMultipleScenes": False,
            "UISceneConfigurations": {
                "UIWindowSceneSessionRoleApplication": [{
                    "UISceneConfigurationName": "Default",
                    "UISceneDelegateClassName": "WindowsServicesTests",
                }]
            },
        },
    }
    (app / "Info.plist").write_bytes(plistlib.dumps(info))
    run("codesign", "--force", "--sign", "-", app)


def exercise(args, app, out):
    phases = 4 + args.with_network + 2 * args.with_folders
    simulator = args.simulator
    run("xcrun", "simctl", "install", simulator, app)
    data = Path(run("xcrun", "simctl", "get_app_container", simulator, BUNDLE, "data")) / "Documents"
    terminate = ["xcrun", "simctl", "terminate", simulator, BUNDLE]
    subprocess.run(terminate, capture_output=True)
    result = data / "results.json"
    result.unlink(missing_ok=True)
    options = [flag for enabled, flag in ((args.with_network, "--with-network"), (args.with_folders, "--with-folders")) if enabled]
    rows = []
    try:
        run("xcrun", "simctl", "launch", simulator, BUNDLE, *options)
        deadline = time.monotonic() + 180
        while time.monotonic() < deadline:
            if result.is_file():
                rows = json.loads(result.read_text())
                if len(rows) == phases:
                    break
            time.sleep(0.25)
    finally:
        subprocess.run(terminate, capture_output=True)
    log = data / "windows.log"
    lines = log.read_text(errors="replace").splitlines() if log.is_file() else []
    network = all(any(line.startswith(marker) for line in lines) for marker in NETWORK_LINES) if args.with_network else None
    folders = all(marker in lines for marker in FOLDER_LINES) if args.with_folders else None
    exits = len(rows) == phases and all(not r["runtimeError"] and not r["exitStatus"] for r in rows)
    passed = (exits and rows[0]["pdfPages"] == 1 and rows[1]["accessibilityActivated"]
              and rows[2]["pickerCancelled"] and network is not False and folders is not False)
    sources = [ROOT / "tests" / name for name in ("windows_ios_services.c", "ios_windows_services.m")]
    sources += [MAST / "ios" / name for name in ("entry.c", "desktop.c", "app/NativeServices.m")]
    summary = {
        "passed": passed,
        "completed": len(rows) == phases,
        "windowsExitCodesPassed": exits,
        "windowsSocketTablesPassed": network,
        "sharedFolderPassed": folders,
        "lowercaseFixtureImports": False,
        "scope": "Real x64 Windows fixture running interpreted in the iOS simulator.",
        "phases": rows,
        "sources": {str(file.relative_to(MAST)): hashlib.sha256(file.read_bytes()).hexdigest() for file in sources},
    }
    (out / "result.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary))
    if not passed:
        raise SystemExit(f"Windows service probe incomplete or failed. See {out / 'result.json'}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--simulator", required=True, help="UUID of an already booted iOS simulator")
    parser.add_argument("--llvm", type=Path, required=True, help="LLVM-MinGW bin directory")
    parser.add_argument("--build-dir", type=Path, required=True, help="Simulator core archives and Frameworks")
    parser.add_argument("--resources", type=Path, required=True, help="Assembled MastResources for the simulator build")
    parser.add_argument("--with-network", action="store_true", help="Run the Windows TCP/UDP fixture")
    parser.add_argument("--with-folders", action="store_true", help="Run the Windows parent and child shared-folder fixture")
    args = parser.parse_args()
    devices = json.loads(run("xcrun", "simctl", "list", "devices", "booted", "--json"))["devices"]
    booted_ios = {device["udid"] for runtime, group in devices.items() if ".iOS-" in runtime
                  for device in group if device["state"] == "Booted"}
    if args.simulator not in booted_ios:
        parser.error("--simulator must identify a booted iOS simulator")
    for item in (args.build_dir / "libmast.a", args.build_dir / "runtime.a",
                 args.build_dir / "libreaders.a", args.resources / "system.hive"):
        if not item.is_file():
            parser.error(f"missing simulator input: {item}")
    out = ROOT / "artifacts" / "services-validation"
    out.mkdir(parents=True, exist_ok=True)
    with (out / ".lock").open("a") as lock, tempfile.TemporaryDirectory(prefix="services-", dir=out) as stage:
        fcntl.flock(lock, fcntl.LOCK_EX)
        app = Path(stage) / "WindowsServices.app"
        build_app(args, app)
        exercise(args, app, out)


if __name__ == "__main__":
    main()
