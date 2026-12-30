#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise the actual iOS Keychain in an isolated simulator app, twice."""
import fcntl
import hashlib
import json
from pathlib import Path
import plistlib
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
BUNDLE = "fr.aniskedidi.mast.component-tests"

def run(*args):
    return subprocess.check_output(list(map(str, args)), cwd=ROOT, text=True).strip()

def main():
    lock = (ROOT / "artifacts/.mast-ui-test.lock").open("a")
    fcntl.flock(lock, fcntl.LOCK_EX)
    simulator = (ROOT / "reports/mast-ui-simulator.txt").read_text().strip()
    sdk = run("xcrun", "--sdk", "iphonesimulator", "--show-sdk-path")
    app = ROOT / "artifacts/ios-completion/CacheKeyTests.app"
    app.mkdir(parents=True, exist_ok=True)
    entitlements = app.parent / "test.entitlements.plist"
    identifier = "MASTTESTS." + BUNDLE
    entitlements.write_bytes(plistlib.dumps({"application-identifier": identifier,
        "keychain-access-groups": [identifier]}))
    run("xcrun", "clang", "-target", "arm64-apple-ios17.4-simulator", "-isysroot", sdk,
        "-fobjc-arc", "-fblocks", "-Wall", "-Werror", "-Wno-deprecated-declarations",
        '-DMAST_IOS_CACHE_KEY_SERVICE="fr.aniskedidi.mast.component-tests.translation-cache"',
        "-DMAST_IOS", "-I", "upstream/mast",
        "upstream/mast/ios/cache-key.c", "upstream/mast/host/translations.c",
        "upstream/mast/ios/test/translation-cache.c", "upstream/mast/ios/test/cache-key.m", "-lcompression", "-framework", "UIKit",
        "-framework", "Foundation", "-framework", "Security",
        "-Xlinker", "-sectcreate", "-Xlinker", "__TEXT", "-Xlinker", "__entitlements", "-Xlinker", entitlements,
        "-o", app / "CacheKeyTests")
    (app / "Info.plist").write_bytes(plistlib.dumps(dict(CFBundleIdentifier=BUNDLE,
        CFBundleExecutable="CacheKeyTests", CFBundleName="Mast Component Tests",
        CFBundlePackageType="APPL", MinimumOSVersion="17.4", UIDeviceFamily=[1, 2], UILaunchScreen={},
        UIApplicationSceneManifest=dict(UIApplicationSupportsMultipleScenes=False, UISceneConfigurations={
            "UIWindowSceneSessionRoleApplication": [dict(UISceneConfigurationName="Default", UISceneDelegateClassName="CacheKeyTests")]}))))
    run("codesign", "--force", "--sign", "-", app)
    run("xcrun", "simctl", "install", simulator, app)
    container = Path(run("xcrun", "simctl", "get_app_container", simulator, BUNDLE, "data"))
    result_file = container / "Documents/result.json"
    results = []
    for iteration in range(2):
        subprocess.run(["xcrun", "simctl", "terminate", simulator, BUNDLE], capture_output=True)
        result_file.unlink(missing_ok=True)
        run("xcrun", "simctl", "launch", simulator, BUNDLE)
        deadline = time.monotonic() + 30
        while not result_file.exists():
            if time.monotonic() > deadline:
                raise TimeoutError("iOS Keychain test did not write its result")
            time.sleep(.2)
        result = json.loads(result_file.read_text())
        results.append(result)
        if not result["passed"]:
            raise RuntimeError(result)
    assert results[1]["verifiedLaunches"] == results[0]["verifiedLaunches"] + 1
    out = ROOT / "reports/ios-completion/cache-key-simulator.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(dict(passed=True, runs=results, sourceSHA256=hashlib.sha256((ROOT / "upstream/mast/ios/cache-key.c").read_bytes()).hexdigest(), translationSourceSHA256=hashlib.sha256((ROOT / "upstream/mast/host/translations.c").read_bytes()).hexdigest(), translationTestSHA256=hashlib.sha256((ROOT / "upstream/mast/ios/test/translation-cache.c").read_bytes()).hexdigest(), testSHA256=hashlib.sha256((ROOT / "upstream/mast/ios/test/cache-key.m").read_bytes()).hexdigest()), indent=2) + "\n")
    subprocess.run(["xcrun", "simctl", "terminate", simulator, BUNDLE], capture_output=True)
    print("PASS: real iOS Keychain, persistence across relaunch, 16 concurrent creators, malformed-key rejection, quiet state, LZFSE round-trip and quota isolation")

if __name__ == "__main__":
    main()
