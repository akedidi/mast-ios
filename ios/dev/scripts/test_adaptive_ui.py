#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Render the real SwiftUI views at phone/Duo sizes with a UI-only test backend."""
import argparse
import json
import fcntl
import os
from pathlib import Path
import plistlib
import shutil
import struct
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
BUNDLE = "fr.aniskedidi.mast.layout"


def run(*args, **options):
    return subprocess.run(list(map(str, args)), check=True, cwd=ROOT, **options)


def main():
    # Both suites use the same isolated simulator and app container.
    lock_path = ROOT / "artifacts/.mast-ui-test.lock"
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    simulator_lock = lock_path.open("a")
    fcntl.flock(simulator_lock, fcntl.LOCK_EX)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--launchers-only", action="store_true", help="Render only the launcher/library scenarios")
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--build-only", action="store_true")
    args = parser.parse_args()
    app = ROOT / "artifacts/MastUILayout.app"
    app.mkdir(parents=True, exist_ok=True)
    if not args.skip_build:
        sdk = subprocess.check_output(["xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"], text=True).strip()
        run("xcrun", "--sdk", "iphonesimulator", "clang", "-target", "arm64-apple-ios17.4-simulator", "-isysroot", sdk,
            "-fobjc-arc", "-c", "tests/ui_mock.m", "-o", app / "mock.o")
        source = ROOT / "upstream/mast/ios/app"
        for file, name in [(source / "GraphicsPolicy.m", "graphics"), (ROOT / "tests/ios_graphics.m", "graphics-tests"), (source / "MiniPlayer.m", "mini-player")]:
            run("xcrun", "--sdk", "iphonesimulator", "clang", "-target", "arm64-apple-ios17.4-simulator", "-isysroot", sdk,
                "-fobjc-arc", "-fblocks", "-c", file, "-o", app / (name + ".o"))
        run("xcrun", "--sdk", "iphonesimulator", "swiftc", "-sdk", sdk, "-target", "arm64-apple-ios17.4-simulator",
            "-swift-version", "5", "-O", "-import-objc-header", "tests/ui_mock.h",
            *[source / p for p in ["Library.swift", "LibrarySupport.swift", "MastStoreCore.swift", "StoreIntegration.swift", "ProgramImportView.swift", "LauncherViews.swift", "DesktopControls.swift", "TouchController.swift", "ChromeControls.swift", "Localization.swift", "ArtworkSupport.swift", "Artwork.swift", "MiniPlayer.swift"]],
            "tests/ios_ui_layout.swift", "tests/ios_artwork.swift", "tests/ios_touch_controls.swift", "tests/ios_mini_player.swift", app / "mock.o", app / "graphics.o", app / "graphics-tests.o", app / "mini-player.o", "-framework", "Metal", "-framework", "QuartzCore", "-framework", "SwiftUI", "-framework", "UIKit", "-framework", "GameController",
            "-o", app / "MastUILayout", env=dict(os.environ, SDKROOT=sdk))
        info = dict(CFBundleIdentifier=BUNDLE, CFBundleExecutable="MastUILayout", CFBundleName="Mast Layout", CFBundlePackageType="APPL",
                    MinimumOSVersion="17.4", UIDeviceFamily=[1, 2], UILaunchScreen={}, UISupportedInterfaceOrientations=["UIInterfaceOrientationPortrait", "UIInterfaceOrientationLandscapeLeft", "UIInterfaceOrientationLandscapeRight"],
                    UIApplicationSceneManifest=dict(UIApplicationSupportsMultipleScenes=False, UISceneConfigurations={"UIWindowSceneSessionRoleApplication": [dict(UISceneConfigurationName="Default", UISceneDelegateClassName="MastUIScene")]}))
        (app / "Info.plist").write_bytes(plistlib.dumps(info))
        for code in ("fr", "es", "en"):
            shutil.copytree(source / "Localizations" / (code + ".lproj"), app / (code + ".lproj"), dirs_exist_ok=True)
        shutil.copytree(source / "LauncherIcons", app / "LauncherIcons", dirs_exist_ok=True)
        run("codesign", "--force", "--sign", "-", app)
    if args.build_only:
        return
    simulator_file = ROOT / "reports/mast-ui-simulator.txt"
    if not simulator_file.exists():
        simulator_file.write_text(subprocess.check_output(["xcrun", "simctl", "create", "Mast — UI adaptative", "com.apple.CoreSimulator.SimDeviceType.iPhone-17e", "com.apple.CoreSimulator.SimRuntime.iOS-27-3"], text=True))
    simulator = simulator_file.read_text().strip()
    devices = json.loads(subprocess.check_output(["xcrun", "simctl", "list", "devices", "-j"], text=True))["devices"]
    own = next(d for group in devices.values() for d in group if d["udid"] == simulator)
    if own["state"] != "Booted":
        run("xcrun", "simctl", "boot", simulator)
    run("xcrun", "simctl", "bootstatus", simulator, "-b")
    subprocess.run(["xcrun", "simctl", "terminate", simulator, BUNDLE], capture_output=True)
    run("xcrun", "simctl", "install", simulator, app)
    data = Path(subprocess.check_output(["xcrun", "simctl", "get_app_container", simulator, BUNDLE, "data"], text=True).strip()) / "Documents"
    (data / "layout-results.json").unlink(missing_ok=True)
    (data / "artwork-results.json").unlink(missing_ok=True)
    (data / "touch-controls-results.json").unlink(missing_ok=True)
    (data / "graphics-results.json").unlink(missing_ok=True)
    (data / "mini-player-results.json").unlink(missing_ok=True)
    launch_env = dict(os.environ)
    if args.launchers_only: launch_env["SIMCTL_CHILD_MAST_UI_LAUNCHERS_ONLY"] = "1"
    run("xcrun", "simctl", "launch", simulator, BUNDLE, env=launch_env)
    deadline = time.monotonic() + 180
    while not (data / "layout-results.json").exists():
        for name in ("artwork-results.json", "touch-controls-results.json", "graphics-results.json"):
            checks = data / name
            if checks.exists() and not json.loads(checks.read_text()).get("passed"):
                raise RuntimeError(checks.read_text())
        if time.monotonic() > deadline:
            raise TimeoutError("UI rendering did not finish on the dedicated Mast simulator")
        time.sleep(0.25)
    results = json.loads((data / "layout-results.json").read_text())
    assert len(results) == (72 if args.launchers_only else 147) and {r["language"] for r in results} == {"fr", "es", "en"}
    out = ROOT / "reports/adaptive-ui"
    out.mkdir(parents=True, exist_ok=True)
    for result in results:
        image = data / (result["name"] + ".png")
        dimensions = struct.unpack(">II", image.read_bytes()[16:24])
        assert dimensions[0] / result["width"] == dimensions[1] / result["height"]
        shutil.copy2(image, out / image.name)
        run("sips", "-Z", "1000", out / image.name, "--out", out / (result["name"] + "-preview.png"), stdout=subprocess.DEVNULL)
    shutil.copy2(data / "layout-results.json", out / "layout-results.json")
    artwork = json.loads((data / "artwork-results.json").read_text())
    assert artwork["passed"], artwork
    checks = ROOT / "reports/artwork"
    checks.mkdir(parents=True, exist_ok=True)
    shutil.copy2(data / "artwork-results.json", checks / "offline-checks.json")
    touch = json.loads((data / "touch-controls-results.json").read_text())
    assert touch["passed"], touch
    controls = ROOT / "reports/touch-controls"
    controls.mkdir(parents=True, exist_ok=True)
    shutil.copy2(data / "touch-controls-results.json", controls / "checks.json")
    print("PASS:", touch["scope"])
    graphics = json.loads((data / "graphics-results.json").read_text())
    assert graphics["passed"], graphics
    shutil.copy2(data / "graphics-results.json", ROOT / "reports/graphics/policy-tests.json")
    mini = json.loads((data / "mini-player-results.json").read_text())
    assert mini["passed"], mini
    (ROOT / "reports/pip").mkdir(exist_ok=True)
    shutil.copy2(data / "mini-player-results.json", ROOT / "reports/pip/layout-and-host-checks.json")
    print("PASS:", graphics["scope"])
    print("PASS:", artwork["scope"])
    print(f"PASS: {len(results)} real SwiftUI layouts rendered; mock Windows backend, no device/performance claim")


if __name__ == "__main__":
    main()
