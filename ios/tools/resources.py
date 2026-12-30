#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Prepare iOS resources without importing any macOS native executable.

Import the Windows Mono/SDL image and its notices from the pinned official
framework, then assemble it with generated iOS resources. Neither operation
touches an installed app or a program's container.
"""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import plistlib
import shutil
import subprocess
import tempfile
import urllib.request

MAST = Path(__file__).resolve().parents[2]
MANIFEST = MAST / "ios/resources/system-extras.json"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def relative(name):
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts or not path.parts:
        raise ValueError(f"Unsafe resource path: {name}")
    return path


def verify(root, manifest):
    for name, expected in manifest["files"].items():
        path = root / relative(name)
        if not path.resolve().is_relative_to(root.resolve()) or not path.is_file() or digest(path) != expected:
            raise ValueError(f"Missing or different pinned resource: {name}")


def import_framework(framework, destination, manifest):
    source = framework / "Resources"
    verify(source, manifest)
    destination.parent.mkdir(parents=True, exist_ok=True)
    # Validate everything before replacing the previously prepared image.
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix="extras-") as temporary:
        staged = Path(temporary) / "image"
        for name in manifest["files"]:
            target = staged / relative(name)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source / name, target)
        verify(staged, manifest)
        if destination.exists():
            shutil.rmtree(destination)
        staged.rename(destination)


def download_image(out, manifest):
    """Use the official read-only image as a binary dependency, never install it."""
    source = manifest["source"]
    archive = out.parent / "downloads" / source["url"].rsplit("/", 1)[-1]
    archive.parent.mkdir(parents=True, exist_ok=True)
    if not archive.is_file() or digest(archive) != source["archiveSHA256"]:
        temporary = archive.with_suffix(".download")
        try:
            request = urllib.request.Request(source["url"], headers={"User-Agent": "Mast-iOS-resource-builder"})
            with urllib.request.urlopen(request, timeout=120) as response, temporary.open("wb") as target:
                shutil.copyfileobj(response, target)
            if digest(temporary) != source["archiveSHA256"]:
                raise ValueError("Official dependency archive checksum mismatch")
            temporary.replace(archive)
        finally:
            temporary.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="mast-windows-resources-") as temporary:
        mount = Path(temporary) / "mount"
        result = plistlib.loads(subprocess.check_output([
            "hdiutil", "attach", "-readonly", "-nobrowse", "-noautoopen", "-plist",
            "-mountpoint", str(mount), str(archive)]))
        mounted = [e for e in result.get("system-entities", []) if e.get("mount-point")
                   and Path(e["mount-point"]).resolve() == mount.resolve()]
        # hdiutil canonicalizes /var to /private/var. Use the returned device to
        # detach, including on import errors, before cleaning the mount folder.
        device = mounted[0].get("dev-entry") if mounted else None
        try:
            if not device:
                raise ValueError("Official dependency image did not mount")
            frameworks = list(mount.glob("*.app/Contents/Frameworks/mast.framework/Versions/A"))
            if len(frameworks) != 1:
                raise ValueError("Official image has an unexpected framework layout")
            import_framework(frameworks[0], out / "system-extras", manifest)
        finally:
            if device:
                subprocess.run(["hdiutil", "detach", device], check=True)


def ios_rules(text, available):
    """Keep complete upstream sections only when their prerequisites exist.

    In particular, never strip an offline requirement or substitute Mullion for
    an explicitly requested engine. Preserve the complete upstream catalogue
    separately so omitted prerequisites remain reviewable.
    """
    sections, current = [], None
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].strip()
        if line.startswith("game "):
            current = [line[5:], []]
            sections.append(current)
        elif current is not None:
            current[1].append(raw)
    result = ["games 1", "# Generated from the upstream catalogue for available iOS services.", ""]
    included, excluded = [], []
    for name, lines in sections:
        reasons = []
        for raw in lines:
            parts = raw.split("#", 1)[0].split(None, 1)
            if len(parts) != 2:
                continue
            key, value = parts
            if key == "bridges":
                missing = sorted(set(value.replace(",", " ").split()) - available)
                if missing:
                    reasons.append("missing engines: " + ", ".join(missing))
            if key == "offline" and value != "no":
                reasons.append("per-program network isolation is unavailable")
            if key == "program32":
                reasons.append("32-bit executable selector")
        if reasons:
            excluded.append(dict(game=name, reasons=sorted(set(reasons))))
        else:
            result += ["game " + name, *lines, ""]
            included.append(name)
    return "\n".join(result) + "\n", dict(included=included, excluded=excluded,
                                           note="Rule availability is not game compatibility or validation.")


def assemble(out, manifest):
    resources = out / "resources"
    extras = out / "system-extras"
    if not resources.is_dir():
        raise ValueError("Build the base iOS resources first")
    if not extras.is_dir():
        raise ValueError("Prepare the pinned Windows extras first with --import-framework")
    verify(extras, manifest)
    shutil.copytree(extras / "system", resources / "system", dirs_exist_ok=True)
    shutil.copytree(extras / "Licenses", out / "licences/windows-runtime", dirs_exist_ok=True)
    original = resources / "upstream-reference"
    original.mkdir(exist_ok=True)
    for name in ("games.conf", "features"):
        shutil.copy2(MAST / "resources" / name, original / name)
    # This file describes only facilities available here. It does not advertise
    # macOS' addon manager, sandbox, launchers or complete engine chooser.
    (resources / "features").write_text("games 1\nrules 1\n", encoding="utf-8")
    available = {"Mullion"} if (out / "Frameworks/libmullion.dylib").is_file() else set()
    rules, report = ios_rules((MAST / "resources/games.conf").read_text(), available)
    (resources / "games.conf").write_text(rules, encoding="utf-8")
    report["availableEngines"] = sorted(available)
    report["windowsExtras"] = sum(name.startswith("system/") for name in manifest["files"])
    report["source"] = manifest["source"]
    (resources / "ios-components.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--import-framework", type=Path, help="Official framework Versions/A directory")
    source.add_argument("--download", action="store_true", help="Download and mount the pinned official image read-only on macOS")
    parser.add_argument("--assemble", action="store_true")
    parser.add_argument("--out", type=Path, default=MAST / "build/ios")
    args = parser.parse_args()
    manifest = json.loads(MANIFEST.read_text())
    if args.import_framework:
        import_framework(args.import_framework.resolve(), args.out / "system-extras", manifest)
        print("Prepared pinned Windows extras and license notices")
    if args.download:
        download_image(args.out, manifest)
        print("Prepared Windows extras from the verified official image")
    if args.assemble:
        report = assemble(args.out, manifest)
        print(f"Windows extras: {report['windowsExtras']}; rules: {len(report['included'])} available, {len(report['excluded'])} deferred")
    if not args.import_framework and not args.download and not args.assemble:
        parser.error("Choose --download, --import-framework or --assemble")


if __name__ == "__main__":
    main()
