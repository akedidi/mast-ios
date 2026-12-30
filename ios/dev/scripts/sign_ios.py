#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Obtain an Xcode development profile and sign the local Mast test app."""
import argparse
from pathlib import Path
import plistlib
import shutil
import subprocess

from project_paths import ROOT, MAST
BUNDLE = "org.example.mastios"


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bundle", default="org.example.mastios", help="Your own unique application bundle identifier")
    p.add_argument("--device", required=True)
    p.add_argument("--team", required=True)
    p.add_argument("--identity", default="Apple Development")
    p.add_argument("--reuse-profile", action="store_true")
    p.add_argument("--extended-addressing", action="store_true", help="Request Apple's extended virtual addressing capability")
    p.add_argument("--increased-memory-limit", action="store_true", help="Request Apple's increased memory limit capability")
    a = p.parse_args()
    work = ROOT / "artifacts/signing"
    project = work / "MastSigning.xcodeproj"
    project.mkdir(parents=True, exist_ok=True)
    (work / "main.c").write_text("int main(void) { return 0; }\n")
    def ident(n):
        return f"{n:024X}"
    settings = dict(PRODUCT_NAME="MastSigning", PRODUCT_BUNDLE_IDENTIFIER=a.bundle,
                    DEVELOPMENT_TEAM=a.team, CODE_SIGN_STYLE="Automatic", GENERATE_INFOPLIST_FILE="YES",
                    IPHONEOS_DEPLOYMENT_TARGET="17.4", SDKROOT="iphoneos", TARGETED_DEVICE_FAMILY="1,2")
    requested_permissions = {}
    if a.extended_addressing:
        requested_permissions["com.apple.developer.kernel.extended-virtual-addressing"] = True
    if a.increased_memory_limit:
        requested_permissions["com.apple.developer.kernel.increased-memory-limit"] = True
    if requested_permissions:
        requested = work / "MastSigning.entitlements"
        requested.write_bytes(plistlib.dumps(requested_permissions))
        settings["CODE_SIGN_ENTITLEMENTS"] = requested.name
    objects = {
        ident(1): dict(isa="PBXProject", attributes={"LastUpgradeCheck": "2730"}, buildConfigurationList=ident(8), compatibilityVersion="Xcode 14.0", mainGroup=ident(2), productRefGroup=ident(3), projectDirPath="", projectRoot="", targets=[ident(4)]),
        ident(2): dict(isa="PBXGroup", children=[ident(3), ident(5)], sourceTree="<group>"),
        ident(3): dict(isa="PBXGroup", name="Products", children=[ident(6)], sourceTree="<group>"),
        ident(4): dict(isa="PBXNativeTarget", name="MastSigning", buildConfigurationList=ident(9), buildPhases=[ident(7)], buildRules=[], dependencies=[], productName="MastSigning", productReference=ident(6), productType="com.apple.product-type.application"),
        ident(5): dict(isa="PBXFileReference", lastKnownFileType="sourcecode.c.c", path="main.c", sourceTree="<group>"),
        ident(6): dict(isa="PBXFileReference", explicitFileType="wrapper.application", path="MastSigning.app", sourceTree="BUILT_PRODUCTS_DIR"),
        ident(7): dict(isa="PBXSourcesBuildPhase", buildActionMask=2147483647, files=[ident(12)], runOnlyForDeploymentPostprocessing=0),
        ident(8): dict(isa="XCConfigurationList", buildConfigurations=[ident(10)], defaultConfigurationIsVisible=0, defaultConfigurationName="Debug"),
        ident(9): dict(isa="XCConfigurationList", buildConfigurations=[ident(11)], defaultConfigurationIsVisible=0, defaultConfigurationName="Debug"),
        ident(10): dict(isa="XCBuildConfiguration", name="Debug", buildSettings={}),
        ident(11): dict(isa="XCBuildConfiguration", name="Debug", buildSettings=settings),
        ident(12): dict(isa="PBXBuildFile", fileRef=ident(5)),
    }
    (project / "project.pbxproj").write_bytes(plistlib.dumps(dict(archiveVersion="1", classes={}, objectVersion="56", objects=objects, rootObject=ident(1))))
    if not a.reuse_profile:
        subprocess.run(["xcodebuild", "-project", str(project), "-scheme", "MastSigning", "-configuration", "Debug", "-destination", f"id={a.device}", "-derivedDataPath", str(work / "DerivedData"), "-allowProvisioningUpdates", "-allowProvisioningDeviceRegistration", "build"], check=True)
    provisioned = work / "DerivedData/Build/Products/Debug-iphoneos/MastSigning.app"
    signed_permissions = plistlib.loads(subprocess.check_output(["codesign", "-d", "--entitlements", ":-", str(provisioned)], stderr=subprocess.DEVNULL))
    for permission in requested_permissions:
        if not signed_permissions.get(permission):
            raise SystemExit(f"The selected development profile does not grant {permission}; request a new profile without --reuse-profile")
    app = MAST / "build/ios/Payload/Mast.app"
    if not (app / "Mast").exists():
        raise SystemExit("Build Mast before signing it")
    info = plistlib.loads((app / "Info.plist").read_bytes())
    info.update(CFBundleIdentifier=a.bundle, CFBundleDisplayName="Mast iOS", CFBundleName="Mast iOS")
    (app / "Info.plist").write_bytes(plistlib.dumps(info))
    shutil.copy2(provisioned / "embedded.mobileprovision", app / "embedded.mobileprovision")
    entitlements = work / "entitlements.plist"
    # A profile's wildcard permissions are not the app's concrete entitlements.
    entitlements.write_bytes(subprocess.check_output(["codesign", "-d", "--entitlements", ":-", str(provisioned)], stderr=subprocess.DEVNULL))
    for library in sorted((app / "Frameworks").glob("*.dylib")):
        subprocess.run(["codesign", "--force", "--sign", a.identity, str(library)], check=True)
    subprocess.run(["codesign", "--force", "--sign", a.identity, "--timestamp=none", "--generate-entitlement-der", "--entitlements", str(entitlements), str(app)], check=True)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", str(app)], check=True)
    ipa = ROOT / "artifacts/Mast-iOS-development.ipa"
    ipa.unlink(missing_ok=True)
    subprocess.run(["zip", "-qry", str(ipa), "Payload"], cwd=app.parents[1], check=True)
    print("Signed development IPA:", ipa)


if __name__ == "__main__":
    main()
