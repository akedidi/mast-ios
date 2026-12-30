#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare every bridge and bundled dylib of the pinned macOS Mast with iOS.

Reads Mach-O load commands directly: arm64 alone does not mean iOS. This is a
packaging/coverage audit, not proof that every declared Windows API works.
"""
import argparse
import json
import plistlib
from pathlib import Path
import struct
import subprocess

from project_paths import ROOT, MAST
MAC = MAST / "build/mast.framework/Versions/A"
IOS = MAST / "build/ios/Payload/Mast.app"
PORTS = {
    "Mullion": ("mullion", "Direct3D 9–12 / DXGI ; D3D12 validé sur Duo"),
    "audio": ("audio", "Core Audio, microphone et synthèse General MIDI sur iOS"),
    "input": ("input", "GameController et commandes tactiles ; USB/HID générique incomplet"),
    "net": ("net", "Network/CFNetwork ; distinct de Schannel"),
    "media": ("media", "FFmpeg, VideoToolbox et export MP4 par AVFoundation"),
    "ddraw": ("ddraw", "DirectDraw 2D ; sans ancien Direct3D 3–7"),
    "drawing": ("drawing", "Direct2D / DirectWrite / WIC ; conversion couleur avancée exige iOS 18"),
    "gdiplus": ("gdiplus", "GDI+ via CoreGraphics/CoreText/ImageIO"),
    "services": ("services", "COM : WMI, BITS, Task Scheduler, voix ; couverture partielle"),
    "D3DMetal": (None, "Moteur Apple macOS absent ; Direct3D 11/12 couvert par Mullion, parité non établie"),
    "DXVK": (None, "DXVK/D7VK non embarqué ; D3D 3–8 reste non validé"),
    "MetalCL": (None, "OpenCL non embarqué ; compilateur iOS requis"),
    "MetalVulkan": (None, "Vulkan optionnel non embarqué"),
    "WineMetalGL": (None, "OpenGL / GLU absents"),
}
OPTIONAL_PORTS = {
    "WineMetalGL": ("WineMetalGL", "OpenGL, WGL et GLU avec rendu Metal"),
    "DXVK": ("DXVK", "DXVK/D7VK pour Direct3D 3 à 9, rendu sur appareil en attente"),
    "MetalVulkan": ("MetalVulkan", "MBI Vulkan iOS ; lecture de pixels native sur simulateur, Windows/appareil non validés"),
    "MetalCL": ("MetalCL", "MBI OpenCL iOS ; compilation et exécution de noyaux à valider"),
}


def config(path):
    fields = {}
    for raw in path.read_text().splitlines():
        line = raw.split("#", 1)[0].split()
        if len(line) > 1:
            fields.setdefault(line[0], []).extend(line[1:])
    return fields


def macho(path):
    with path.open("rb") as stream:
        magic = stream.read(4)
        offset = 0
        if magic in (b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf"):
            count = struct.unpack(">I", stream.read(4))[0]
            wide = magic[-1] == 0xbf
            for _ in range(count):
                entry = stream.read(32 if wide else 20)
                cpu = struct.unpack_from(">I", entry)[0]
                if cpu == 0x100000c:
                    offset = struct.unpack_from(">Q" if wide else ">I", entry, 8)[0]
            stream.seek(offset)
        else:
            stream.seek(0)
        header = stream.read(32)
        if len(header) != 32 or header[:4] != b"\xcf\xfa\xed\xfe":
            return dict(error="Not a 64-bit little-endian Mach-O")
        _, cpu, subtype, kind, count, size, _, _ = struct.unpack("<8I", header)
        commands = stream.read(size)
    info = dict(architecture="arm64" if cpu == 0x100000c else hex(cpu), subtype=subtype,
                kind=kind, platform=None, dependencies=[], rpaths=[])
    cursor = 0
    for _ in range(count):
        command, length = struct.unpack_from("<II", commands, cursor)
        data = commands[cursor:cursor + length]
        if command == 0x32:
            platform, minimum, sdk = struct.unpack_from("<III", data, 8)
            version = lambda v: f"{v >> 16}.{(v >> 8) & 255}.{v & 255}"
            info.update(platform=platform, minimum=version(minimum), sdk=version(sdk))
        if command == 0x25:
            info["platform"] = 2
        if command in (0xc, 0x80000018, 0x8000001f, 0x80000023, 0x8000001c):
            start = struct.unpack_from("<I", data, 8)[0]
            name = data[start:].split(b"\0", 1)[0].decode()
            info["rpaths" if command == 0x8000001c else "dependencies"].append(name)
        cursor += length
    return info


def dependency_role(path, schannel):
    name = path.name
    if name == "libmast.dylib":
        return "Cœur statique iOS + libmast-copy1…7 ; processus hôtes macOS remplacés par slots iOS"
    if name.startswith("libgst"):
        return "GStreamer absent ; lecture remplacée en partie par FFmpeg/dav1d ; aucune parité de plugins"
    if name.startswith(("libavcodec", "libavformat", "libavutil", "libswresample", "libswscale")):
        return "Recompilé pour iOS dans libffmpeg.dylib (version/build différents du Mac)"
    if name.startswith("libavfilter"):
        return "Absent ; non requis par les imports FFmpeg actuels du pont media iOS"
    if name.startswith(("libSDL", "libusb")):
        return "Remplacement partiel par GameController/UIKit ; périphériques USB/HID génériques non portés"
    if name.startswith(("libgnutls", "libnettle", "libhogweed", "libgmp", "libtasn1")):
        if schannel:
            return "Recompilé pour iOS et utilisé par le fournisseur Schannel"
        return "Absent : Schannel non porté ; HTTPS WinHTTP/WinINet utilise les API Apple du pont net"
    if name.startswith(("libglib", "libgobject", "libgmodule", "libintl", "libpcre2")):
        return "Non embarqué : dépendance de la pile macOS GStreamer/GLib non utilisée par la pile iOS actuelle"
    if name.startswith("libffi"):
        return "Non embarqué : appels MBI natifs du port actuel ; aucune parité générale libffi revendiquée"
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-complete", action="store_true", help="Also fail if macOS bridge parity is incomplete")
    parser.add_argument("--output", type=Path, default=ROOT / "reports/library-audit", help="Audit output folder")
    parser.add_argument("--mac-framework", type=Path, default=MAC, help="macOS framework Versions/A reference folder")
    a = parser.parse_args()
    folder = a.output.resolve()
    mac = a.mac_framework.resolve()
    folder.mkdir(parents=True, exist_ok=True)
    issues, bridges = [], []
    native = {p.parent.name: config(p) for p in (IOS / "MastResources/bridges").glob("*/bridge.conf")}
    for conf in sorted((mac / "Bridges").glob("*/bridge.conf")):
        name, source = conf.parent.name, config(conf)
        port, note = PORTS.get(name, (None, "Non classé"))
        if name in OPTIONAL_PORTS and OPTIONAL_PORTS[name][0] in native:
            port, note = OPTIONAL_PORTS[name]
        if name not in PORTS:
            issues.append(f"Unknown macOS bridge: {name}")
        target = native.get(port, {})
        library = target.get("library", [None])[0]
        embedded = bool(library and (IOS / "Frameworks" / library).is_file())
        if port and not embedded:
            issues.append(f"Missing iOS library: {name}")
        bridges.append(dict(macOS=name, iOS=port, embedded=embedded, note=note,
                            macOSDLLs=source.get("dll", []), iOSDLLs=target.get("dll", []),
                            library=library, missingDeclarations=sorted(set(source.get("dll", [])) - set(target.get("dll", [])))))
    if not bridges:
        issues.append("No macOS bridge reference found")
    binaries = []
    paths = [IOS / "Mast", *sorted((IOS / "Frameworks").glob("*.dylib"))]
    bundled = {p.name for p in paths}
    for path in paths:
        info = macho(path)
        info["path"] = str(path.relative_to(MAST))
        if info.get("architecture") != "arm64" or info.get("platform") != 2:
            issues.append(f"Not an iOS device arm64 binary: {path.name}")
        for dep in info.get("dependencies", []):
            if dep.startswith(("@rpath/", "@loader_path/", "@executable_path/")):
                if Path(dep).name not in bundled:
                    issues.append(f"Unresolved bundled dependency: {path.name} -> {dep}")
            elif not dep.startswith(("/System/Library/Frameworks/", "/usr/lib/")):
                issues.append(f"Unexpected dependency: {path.name} -> {dep}")
            if any(f"/{name}.framework/" in dep for name in ("AppKit", "Cocoa", "OpenGL", "IOKit", "Carbon")):
                issues.append(f"macOS framework: {path.name} -> {dep}")
        binaries.append(info)
    # A native Objective-C class is registered globally, irrespective of dlopen
    # flags. Duplicate implementations would silently share callbacks/state.
    symbols = subprocess.check_output(["xcrun", "nm", "-A", "-gU", *map(str, paths)], text=True)
    classes = {}
    for line in symbols.splitlines():
        symbol = line.split()[-1] if line.split() else ""
        if symbol.startswith("_OBJC_CLASS_$_"):
            classes.setdefault(symbol, []).append(line.split(":", 1)[0])
    for name, owners in classes.items():
        if len(set(owners)) > 1:
            issues.append(f"Duplicate Objective-C implementation: {name}")
    dependencies = []
    schannel = "libgnutls.30.dylib" in bundled
    for path in sorted((mac / "Libraries").rglob("*.dylib")):
        if path.is_symlink():
            continue
        role = dependency_role(path, schannel)
        if role is None:
            issues.append(f"Unclassified macOS dependency: {path.name}")
        dependencies.append(dict(path=str(path.relative_to(mac)), iOS=role))
    mac_dlls = {s.lower() for b in bridges for s in b["macOSDLLs"]}
    ios_dlls = {s.lower() for b in bridges if b["embedded"] for s in b["iOSDLLs"]}
    missing = sorted(mac_dlls - ios_dlls)
    complete = not issues and all(b["embedded"] and not b["missingDeclarations"] for b in bridges)
    mac_info = plistlib.loads((mac / "Resources/Info.plist").read_bytes())
    ios_info = plistlib.loads((IOS / "Info.plist").read_bytes())
    versions = dict(macOSFramework=mac_info.get("CFBundleShortVersionString"),
                    iOS=ios_info.get("CFBundleShortVersionString"), build=ios_info.get("CFBundleVersion"))
    report = dict(scope="Archived macOS framework vs packaged development iOS app; declarations are not functional parity",
                  versions=versions,
                  complete=complete, packagingPassed=not issues, issues=issues, bridges=bridges,
                  binaries=binaries, objectiveCClasses=classes, macOSLibraries=dependencies, missingDLLDeclarations=missing,
                  notCovered=["Windows 32-bit", "Direct3D 3–9 rendering on iPhone", "Schannel on iPhone" if schannel else "Schannel",
                              "Named persisted keys on iPhone", "Physical printing", "Extended .NET compatibility on iPhone", "Web views",
                              "Physical microphone, MIDI and VideoToolbox validation", "Generic USB/HID"],
                  lifecycle="DirectDraw returns clean copies since build 36, and GDI+ since build 39. Direct2D/DirectWrite/WIC and COM services still retire their copies after exit.")
    (folder / "audit.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    text = ["# Bibliothèques Mast macOS → iOS", "", "Audit reproductible : `python3 scripts/audit_libraries.py`.", "",
            f"Référence binaire macOS : {versions['macOSFramework']}. App iOS : {versions['iOS']} build {versions['build']}. "
            "Cet inventaire d’archive doit être complété par les manifestes des sources actuelles pour conclure sur leur couverture.", "",
            f"**Parité complète : {'oui' if complete else 'non'}.** {sum(b['embedded'] for b in bridges)}/{len(bridges)} ponts embarqués ; "
            f"{len(binaries)} binaires vérifiés pour appareil iOS arm64. Empaquétage : {'valide' if not issues else 'ÉCHEC'}.", "",
            "La déclaration d’une DLL ne prouve pas que toutes ses fonctions sont implémentées. Tests physiques dans les rapports Duo.", "",
            "| Pont macOS | iOS embarqué | Portée / limite |", "| --- | --- | --- |"]
    text += [f"| {b['macOS']} | {b['iOS'] if b['embedded'] else 'Absent'} | {b['note']} |" for b in bridges]
    text += ["", "DLL sans fournisseur iOS déclaré : " + ", ".join(f"`{d}`" for d in missing) + ".", "",
             "Le pont DirectDraw fournit la voie 2D. Le build peut aussi inclure le profil DXVK/D7VK pour Direct3D 3 à 9.", "",
             "## Dépendances macOS", "", "| Bibliothèque | Traitement iOS |", "| --- | --- |"]
    text += [f"| `{d['path']}` | {d['iOS']} |" for d in dependencies]
    text += ["", "## Limites", "", report["lifecycle"], "", ", ".join(report["notCovered"]) + ".", "",
             "Le JSON contient les plateformes, versions et dépendances de chaque binaire iOS.", ""]
    if issues:
        text += ["## Erreurs", "", *[f"- {issue}" for issue in issues], ""]
    (folder / "AUDIT.md").write_text("\n".join(text))
    print(json.dumps(dict(complete=complete, packagingPassed=not issues, bridgesEmbedded=sum(b["embedded"] for b in bridges),
                          bridgesTotal=len(bridges), binaries=len(binaries), missingDLLs=missing, issues=issues), indent=2))
    raise SystemExit(1 if issues else 2 if a.require_complete and not complete else 0)


if __name__ == "__main__":
    main()
