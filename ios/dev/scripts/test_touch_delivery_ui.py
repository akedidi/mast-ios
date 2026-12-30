#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Use XCTest gestures on the dedicated simulator; verify actual UIKit events."""
import json
import argparse
import fcntl
from pathlib import Path
import shutil
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    return subprocess.run(list(map(str, args)), cwd=ROOT, check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--settings-only", action="store_true", help="Exercise settings tabs, graphics choices, persistence and the in-game Display shortcut")
    parser.add_argument("--program-controls-only", action="store_true", help="Exercise the Windows program toolbar and shortcut delivery")
    parser.add_argument("--pip-only", action="store_true", help="Exercise the movable mini player and restore the existing session")
    parser.add_argument("--launchers-only", action="store_true", help="Exercise launcher search, filtering, installer state, resizing and game import")
    parser.add_argument("--launchers-quick", action="store_true", help="Check adaptive store navigation and search keyboard without the full organization path")
    parser.add_argument("--simulator", help="Optional dedicated simulator UUID")
    args = parser.parse_args()
    if sum([args.settings_only, args.program_controls_only, args.pip_only, args.launchers_only]) > 1:
        parser.error("Choose one focused suite")
    # Both suites use the same isolated simulator and app container.
    lock_path = ROOT / "artifacts/.mast-ui-test.lock"
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    simulator_lock = lock_path.open("a")
    fcntl.flock(simulator_lock, fcntl.LOCK_EX)
    (ROOT / "reports/graphics-port/touch-delivery-result.json").unlink(missing_ok=True)
    simulator = args.simulator or (ROOT / "reports/mast-ui-simulator.txt").read_text().strip()
    project = ROOT / "artifacts/gesture-tests/MastGestureTests.xcodeproj"
    project.mkdir(parents=True, exist_ok=True)
    source = ROOT / "tests/TouchDeliveryUITests.swift"
    (project / "project.pbxproj").write_text('''// !$*UTF8*$!
{ archiveVersion = 1; classes = {}; objectVersion = 56;
objects = {
A00000000000000000000001 = {isa = PBXProject; buildConfigurationList = A00000000000000000000002; compatibilityVersion = "Xcode 14.0"; developmentRegion = en; knownRegions = (en, Base); mainGroup = A00000000000000000000003; productRefGroup = A00000000000000000000004; projectDirPath = ""; projectRoot = ""; targets = (A00000000000000000000005); };
A00000000000000000000002 = {isa = XCConfigurationList; buildConfigurations = (A00000000000000000000010); defaultConfigurationIsVisible = 0; defaultConfigurationName = Debug; };
A00000000000000000000003 = {isa = PBXGroup; children = (A00000000000000000000006, A00000000000000000000004); sourceTree = "<group>"; };
A00000000000000000000004 = {isa = PBXGroup; children = (A00000000000000000000007); name = Products; sourceTree = "<group>"; };
A00000000000000000000005 = {isa = PBXNativeTarget; buildConfigurationList = A00000000000000000000008; buildPhases = (A00000000000000000000009, A0000000000000000000000A); buildRules = (); dependencies = (); name = MastGestureTests; productName = MastGestureTests; productReference = A00000000000000000000007; productType = "com.apple.product-type.bundle.ui-testing"; };
A00000000000000000000006 = {isa = PBXFileReference; lastKnownFileType = sourcecode.swift; path = "SOURCE_PATH"; sourceTree = "<absolute>"; };
A00000000000000000000007 = {isa = PBXFileReference; explicitFileType = wrapper.cfbundle; path = MastGestureTests.xctest; sourceTree = BUILT_PRODUCTS_DIR; };
A00000000000000000000008 = {isa = XCConfigurationList; buildConfigurations = (A00000000000000000000011); defaultConfigurationIsVisible = 0; defaultConfigurationName = Debug; };
A00000000000000000000009 = {isa = PBXSourcesBuildPhase; buildActionMask = 2147483647; files = (A0000000000000000000000B); runOnlyForDeploymentPostprocessing = 0; };
A0000000000000000000000A = {isa = PBXFrameworksBuildPhase; buildActionMask = 2147483647; files = (); runOnlyForDeploymentPostprocessing = 0; };
A0000000000000000000000B = {isa = PBXBuildFile; fileRef = A00000000000000000000006; };
A00000000000000000000010 = {isa = XCBuildConfiguration; buildSettings = {SDKROOT = iphonesimulator; IPHONEOS_DEPLOYMENT_TARGET = 17.4; SWIFT_VERSION = 5.0; }; name = Debug; };
A00000000000000000000011 = {isa = XCBuildConfiguration; buildSettings = {CODE_SIGNING_ALLOWED = NO; GENERATE_INFOPLIST_FILE = YES; PRODUCT_BUNDLE_IDENTIFIER = "fr.aniskedidi.mast.gesturetests"; PRODUCT_NAME = "$(TARGET_NAME)"; SWIFT_VERSION = 5.0; TARGETED_DEVICE_FAMILY = "1,2"; SUPPORTED_PLATFORMS = iphonesimulator; }; name = Debug; };
}; rootObject = A00000000000000000000001; }
'''.replace("SOURCE_PATH", str(source)))
    schemes = project / "xcshareddata/xcschemes"
    schemes.mkdir(parents=True, exist_ok=True)
    reference = '<BuildableReference BuildableIdentifier="primary" BlueprintIdentifier="A00000000000000000000005" BuildableName="MastGestureTests.xctest" BlueprintName="MastGestureTests" ReferencedContainer="container:MastGestureTests.xcodeproj"/>'
    (schemes / "MastGestureTests.xcscheme").write_text('<?xml version="1.0" encoding="UTF-8"?><Scheme LastUpgradeVersion="2700" version="1.3"><BuildAction parallelizeBuildables="YES" buildImplicitDependencies="YES"><BuildActionEntries><BuildActionEntry buildForTesting="YES" buildForRunning="NO" buildForProfiling="NO" buildForArchiving="NO" buildForAnalyzing="YES">' + reference + '</BuildActionEntry></BuildActionEntries></BuildAction><TestAction buildConfiguration="Debug" shouldUseLaunchSchemeArgs="YES"><Testables><TestableReference skipped="NO">' + reference + '</TestableReference></Testables></TestAction></Scheme>')
    run("xcrun", "simctl", "install", simulator, ROOT / "artifacts/MastUILayout.app")
    container = Path(subprocess.check_output(["xcrun", "simctl", "get_app_container", simulator, "fr.aniskedidi.mast.layout", "data"], text=True).strip())
    events = container / "Documents/touch-delivery.jsonl"
    events.unlink(missing_ok=True)
    selection = []
    if args.program_controls_only:
        results = ROOT / "reports/program-controls" / ("navigation-" + str(time.time_ns()) + ".xcresult")
        results.parent.mkdir(parents=True, exist_ok=True)
        selection = ["-only-testing:MastGestureTests/TouchDeliveryUITests/testProgramToolbar", "-resultBundlePath", results]
    if args.settings_only:
        results = ROOT / "reports/settings-ui" / ("navigation-" + str(time.time_ns()) + ".xcresult")
        results.parent.mkdir(parents=True, exist_ok=True)
        selection = ["-only-testing:MastGestureTests/TouchDeliveryUITests/testDisplaySettingsNavigation", "-only-testing:MastGestureTests/TouchDeliveryUITests/testApplicationDisplaySettings", "-resultBundlePath", results]
    if args.pip_only:
        results = ROOT / "reports/pip" / ("navigation-" + str(time.time_ns()) + ".xcresult")
        results.parent.mkdir(parents=True, exist_ok=True)
        selection = ["-only-testing:MastGestureTests/TouchDeliveryUITests/testMiniPlayerNavigation", "-resultBundlePath", results]
    if args.launchers_only:
        results = ROOT / "reports/launchers" / ("navigation-" + str(time.time_ns()) + ".xcresult")
        results.parent.mkdir(parents=True, exist_ok=True)
        test_name = "testLauncherAdaptiveLibrary" if args.launchers_quick else "testLauncherNavigation"
        selection = ["-only-testing:MastGestureTests/TouchDeliveryUITests/" + test_name, "-resultBundlePath", results]
    run("xcodebuild", "-project", project, "-scheme", "MastGestureTests", "-destination", "id=" + simulator,
        "-derivedDataPath", project.parent / "DerivedData", "-parallel-testing-enabled", "NO", *selection, "test")
    if args.program_controls_only:
        keys = [json.loads(line) for line in events.read_text().splitlines()]
        assert keys == [{"usage": 41, "modifiers": 0}, {"usage": 4, "modifiers": 2}], keys
        print("PASS: Esc and Ctrl+A reached the mock backend; toolbar, shortcut hierarchy and pointer mode checked")
        return
    if args.launchers_only:
        result = dict(passed=True, resultBundle=str(results), scope="Real XCTest taps: store-library tabs/sidebar, Steam installer/client distinction, game search, rotation with store preservation, local game reassignment to GOG and persistence after relaunch, secondary Epic setup with MSI preflight, game import. Simulated Windows backend; no actual Windows launcher, manifest discovery or physical Duo validation.")
        result["simulator"] = simulator
        if args.launchers_quick:
            result["scope"] = "XCTest: real store-tab gestures, game grid accessibility, search and empty state, keyboard dismissal on store selection, compact/expanded rotation with store preservation, secondary Epic MSI setup and game import. Mock Windows runtime; no native launcher execution."
        suffix = "-quick" if args.launchers_quick else ""
        (ROOT / "reports/launchers" / ("navigation-" + simulator + suffix + ".json")).write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result))
        return
    if args.pip_only:
        result = dict(passed=True, resultBundle=str(results), scope="Real XCTest taps: enter mini player from menu, browse library, hide touch controls, drag, resize, rotate and restore twice. Simulated Windows backend; no system PiP or game performance claim.")
        (ROOT / "reports/pip/navigation-result.json").write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result))
        return
    if args.settings_only:
        result = dict(passed=True, resultBundle=str(results), scope="XCTest taps the real library Display shortcut, switches settings tabs, selects an upscaler, toggles frame generation, verifies saved values after reopening, and opens Display from the in-game menu. Isolated simulator with mock Windows backend.")
        (ROOT / "reports/settings-ui/navigation-result.json").write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result))
        return
    rows = [json.loads(line) for line in events.read_text().splitlines()]
    for axis in range(4):
        values = [r["value"] for r in rows if r.get("axis") == axis]
        assert any(abs(v) > 0.3 for v in values), (axis, "No actual stick movement reached the host")
        assert values[-1] == 0, (axis, "Stick did not return to neutral")
    assert any(r.get("mask") == 4096 and r["down"] for r in rows), "Actual button touch was not delivered"
    assert [r for r in rows if r.get("mask") == 4096][-1]["down"] is False
    out = ROOT / "reports/graphics-port"
    shutil.copy2(events, out / "touch-delivery.jsonl")
    result = dict(passed=True, events=len(rows), axes=[0, 1, 2, 3], scope="XCTest synthesizes real screen gestures into the full SwiftUI/native overlay on a simulator; both sticks, button press/release and hide/show. Mock Windows backend, no physical controller.")
    (out / "touch-delivery-result.json").write_text(json.dumps(result, indent=2))
    print(json.dumps(result))


if __name__ == "__main__":
    main()
