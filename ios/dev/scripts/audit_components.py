#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Audit current Mast sources, iOS app/support artifacts and known port gaps.

This inventories implementation and packaging evidence, not Windows API or
graphics conformance. It never changes the app, its sources or device data.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import plistlib
import re
import struct
import subprocess
import zipfile

from audit_libraries import ROOT, MAST, MAC, IOS, config


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tree(root):
    return {str(p.relative_to(root)): p for p in root.rglob("*") if p.is_file()}


def compare(expected, actual):
    return dict(expected=len(expected), actual=len(actual), missing=sorted(expected.keys() - actual.keys()),
                extra=sorted(actual.keys() - expected.keys()),
                changed=sorted(k for k in expected.keys() & actual.keys() if sha(expected[k]) != sha(actual[k])))


def text_hash(path):
    """Compare native executable sections independently of code signatures."""
    data = path.read_bytes()
    if data[:4] != b"\xcf\xfa\xed\xfe":
        raise ValueError(f"Expected thin arm64 Mach-O: {path}")
    count = struct.unpack_from("<I", data, 16)[0]
    cursor, sections = 32, []
    for _ in range(count):
        command, size = struct.unpack_from("<II", data, cursor)
        if command == 0x19:
            number = struct.unpack_from("<I", data, cursor + 64)[0]
            for n in range(number):
                section = cursor + 72 + n * 80
                name = data[section:section + 16].split(b"\0", 1)[0]
                segment = data[section + 16:section + 32].split(b"\0", 1)[0]
                if segment == b"__TEXT":
                    length = struct.unpack_from("<Q", data, section + 40)[0]
                    offset = struct.unpack_from("<I", data, section + 48)[0]
                    sections.append(name + b"\0" + data[offset:offset + length])
        cursor += size
    if not sections:
        raise ValueError(f"No __TEXT sections: {path}")
    return hashlib.sha256(b"".join(sections)).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nm", type=Path, required=True, help="LLVM 23+ llvm-nm, compatible with the Rust bitcode in the static archive")
    parser.add_argument("--output", type=Path, default=ROOT / "reports/component-audit")
    parser.add_argument("--require-complete", action="store_true")
    parser.add_argument("--mac-framework", type=Path, default=MAC, help="macOS framework Versions/A reference folder")
    parser.add_argument("--artifact-root", type=Path, default=ROOT / "artifacts", help="IPA/framework/support output folder to audit")
    args = parser.parse_args()
    out = args.output.resolve()
    mac = args.mac_framework.resolve()
    artifacts = args.artifact_root.resolve()
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run(["python3", str(ROOT / "scripts/audit_libraries.py"), "--output", str(out / "libraries"), "--mac-framework", str(mac)], check=True,
                   stdout=subprocess.DEVNULL)
    libraries = json.loads((out / "libraries/audit.json").read_text())
    issues = list(libraries["issues"])
    info = plistlib.loads((IOS / "Info.plist").read_bytes())
    sources = json.loads((ROOT / "sources.json").read_text())
    bridges = []
    native = {p.parent.name: config(p) for p in (IOS / "MastResources/bridges").glob("*/bridge.conf")}
    for path in sorted((MAST / "bridges").glob("*/bridge.conf")):
        name = path.parent.name
        source, packaged = config(path), native.get(name, {})
        library = packaged.get("library", [""])[0]
        missing = sorted(set(x.lower() for x in source.get("dll", [])) - set(x.lower() for x in packaged.get("dll", [])))
        embedded = bool(library and (IOS / "Frameworks" / library).is_file())
        if missing or not embedded:
            issues.append(f"Current own bridge incomplete: {name}: {missing}")
        selected = {}
        for p in (MAST / "bridges/common").glob("*.cpp"):
            selected[p.name] = p
        for base in (MAST / "bridges" / name, MAST / "ios" / name):
            for p in base.iterdir() if base.is_dir() else ():
                if p.suffix in (".cpp", ".mm", ".c", ".m"):
                    selected[p.name] = p
        objects = MAST / "build/ios" / ("native-" + name)
        object_missing = [str(p.relative_to(MAST)) for p in selected.values() if not (objects / (p.name + ".o")).is_file()]
        bridges.append(dict(name=name, embedded=embedded, library=library, missingDeclarations=missing,
                            selectedSources=[str(p.relative_to(MAST)) for p in selected.values()],
                            missingIntermediateObjects=object_missing))

    engine_text = (MAST / "tools/engines.sh").read_text()
    engine_line = re.search(r'^engines="([^"]+)"', engine_text, flags=re.M).group(1)
    external = []
    for item in engine_line.split():
        repository, branch, names = item.split(":", 2)
        for name in names.split(","):
            target = {"Mullion": "mullion", "MetalVulkan": "MetalVulkan", "MetalCL": "MetalCL",
                      "DXVK": "DXVK", "WineMetalGL": "WineMetalGL"}.get(name)
            installed = native.get(target, {}).get("library", [])
            row = dict(name=name, repository=repository, branch=branch, iOS=target,
                       embedded=bool(installed and (IOS / "Frameworks" / installed[0]).is_file()))
            if name == "Mullion":
                source = config(MAST / "src/mullion/src/mast/bridge.conf")
                row["missingCurrentDLLDeclarations"] = sorted(set(map(str.lower, source.get("dll", []))) - set(map(str.lower, native.get(target, {}).get("dll", []))))
                if row["missingCurrentDLLDeclarations"]:
                    issues.append("Current Mullion DLL declarations missing")
            if name == "MetalCL" and row["embedded"]:
                compiler_path = Path("Frameworks/MetalCLCompiler.framework")
                compiler = IOS / compiler_path / "MetalCLCompiler"
                row["compilerEmbedded"] = compiler.is_file()
                if not compiler.is_file():
                    issues.append("MetalCL is staged without its compiler")
                else:
                    bundled = artifacts / "MastRuntimeSupport" / compiler_path
                    difference = compare(tree(compiler.parent), tree(bundled))
                    if any(difference[key] for key in ("missing", "extra", "changed")):
                        issues.append("MetalCL compiler framework differs from framework support")
            external.append(row)
    expected_bridges = {b["name"] for b in bridges + external}
    archived_bridges = {b["macOS"] for b in libraries["bridges"]}
    if expected_bridges != archived_bridges:
        issues.append("Current source bridge inventory differs from archived framework; update comparison baseline")

    resources = IOS / "MastResources"
    expected = tree(MAST / "build/resources/system")
    expected.update(tree(MAST / "resources/files"))
    expected.update(tree(MAST / "build/ios/system-extras/system"))
    system = compare(expected, tree(resources / "system"))
    if system["missing"] or system["changed"]:
        issues.append("Windows system resources missing or changed")
    mac_system = compare(tree(mac / "Resources/system"), tree(resources / "system"))
    mac_system["missingGroups"] = dict(Counter("/".join(name.split("/")[:2]) for name in mac_system["missing"]))
    (out / "mac-system-comparison.json").write_text(json.dumps(mac_system, indent=2) + "\n")
    resource_rows = []
    for name in ("system.hive", "zones.hive", "signatures.db"):
        source, packaged = MAST / "build/resources" / name, resources / name
        same = packaged.is_file() and sha(source) == sha(packaged)
        resource_rows.append(dict(name=name, present=packaged.is_file(), matchesGenerated=same))
        if not same:
            issues.append(f"Generated resource mismatch: {name}")
    omitted = [name for name in ("features", "games.conf") if (MAST / "resources" / name).is_file() and not (resources / name).is_file()]
    core = []
    for name in ("cpu", "runtime"):
        source = list((MAST / name / "src").glob("*.rt"))
        generated = MAST / "build/ios/quick" / (name + "-rs")
        missing = [p.name for p in source if not (generated / (p.stem + ".rs")).is_file()]
        core.append(dict(name=name, sourceFiles=len(source), missingGeneratedCopies=missing,
                         build="quick Rust staticlib, development only; not the Rattle release core"))
        if missing:
            issues.append(f"Missing generated {name} units: {missing}")
    stub_text = (MAST / "ios/stubs.c").read_text()
    stubs = [s for s in re.findall(r"\b(?:NO|FAILS)\((\w+)\)", stub_text) if s != "name"]
    framework_archive = artifacts / "MastRuntime.framework/MastRuntime"
    members = set(subprocess.check_output(["xcrun", "ar", "-t", str(framework_archive)], text=True).splitlines())
    if "locale.o" in members:
        stubs = [name for name in stubs if name != "mast_locale"]
    if "cache-key.o" in members:
        stubs = [name for name in stubs if name not in ("mast_own_key", "mast_keychain_quiet")]
    if "ios-changes.o" in members:
        stubs = [name for name in stubs if name != "mast_changes"]
    if "signer.o" in members:
        stubs = [name for name in stubs if name != "mast_signer"]
    if "tls.o" in members:
        stubs = [name for name in stubs if name != "mast_tls"]
        if not (IOS / "Frameworks/libgnutls.30.dylib").is_file():
            issues.append("The Schannel host is linked but its GnuTLS library is missing")
    replacements = {
        "web.m": "NativeServices.m : WebKit et événements DOM, validation partielle",
        "print.m": "NativeServices.m : sortie PDF et UI d’impression iOS, couverture partielle",
        "voice.m": "NativeServices.m : éléments Windows et actions exposés à UIKit, arbre partiel",
        "changes.c": "ios/changes.c : notifications par échantillonnage, limites de charge et nettoyage par slot ; événements brefs entre deux relevés non garantis",
        "bridge-ui.m": "ios/layers.c et ios/desktop.c : surfaces et objets natifs adaptés",
        "entry.s": "ios/entry.c : exécution sur threads et remise à zéro, pas un processus macOS",
        "guest-space.s": "ios/memory.c : réservation de mémoire adaptée à iOS",
        "home.c": "ios/stubs.c : mast_host_home renvoie la racine fournie, gestion simplifiée",
        "input.m": "ios/desktop.c et ios/app : clavier/souris/tactile adaptés",
        "panel.m": "import SwiftUI de l’hôte ; UI_PANEL n’est pas traité dans le bureau Windows iOS",
        "quit.m": "ios/entry.c et Frontend.inc : arrêt du programme et retour à la bibliothèque",
        "remote.m": "ios/shared.h et ios/layers.c : écran partagé par slots dans le même processus ; pas la voie IOSurface inter-processus macOS",
        "sockets.c": "tables TCP/UDP des invités et DNS via le résolveur iOS ; routes et DHCP incomplets",
        "ui.m": "ios/desktop.c et ios/app : bureau et interface UIKit/SwiftUI distincts",
        "launchers.m": "lecteurs de boutiques Mast partagés via MastStoreCore.swift, routage StoreIntegration.swift ; clients Windows officiels non validés",
        "confine.c": "sandbox de l’app iOS ; mast_confine/mast_offline ne fournissent pas la même isolation par programme",
        "frame.m": "outils iOS de capture distincts ; commande frames/scripts macOS non portée",
        "leftovers.c": "libération iOS via held/entry/broker ; nettoyeur périodique des sessions macOS non repris",
    }
    absent = {
        "addons.m": "gestion et installation automatiques des composants additionnels absentes de l’API iOS",
        "changes.c": "mast_changes reste vide dans le build sans SDK Apple",
        "app.m": "intégration Finder et app-stub macOS non applicable à iOS",
        "bundles.m": "création d’apps macOS pour les programmes non transposée ; bibliothèque iOS distincte",
        "calls.c": "optimisations des appels Direct3D 11 désactivées par MAST_IOS dans host/calls.h",
        "dock.m": "intégration Dock macOS absente",
        "folders.c": "groupes iOS à l'import avec lecteurs C: et D: communs ; pas de gestion du catalogue macOS folders.conf",
        "events.c": "mast_events_start échoue ; API publique d’événements macOS non équivalente aux diagnostics locaux iOS",
        "locale.m": "mast_locale vide : pas de parité des services hôtes NLS macOS",
        "mast.s": "exécutable CLI macOS absent ; scripts et API iOS distincts",
        "signer.c": "mast_signer vide : vérification de signataire non portée",
        "tls.c": "mast_tls vide : Schannel/GnuTLS absent, distinct de WinHTTP/WinINet sur les API Apple",
        "tray.m": "zone de notification Windows vers la barre de menus macOS non portée",
    }
    host_units = []
    for path in sorted((MAST / "host").iterdir()):
        if path.suffix not in (".c", ".m", ".s"):
            continue
        if path.name == "changes.c" and "ios-changes.o" in members:
            status, note = "adapted-partial", replacements[path.name]
        elif path.name == "folders.c" and "folders.o" in members:
            status, note = "adapted-partial", "Catalogue folders.conf et options de lancement dans le framework ; gestion du catalogue dans l’app iOS ouverte"
        elif path.name == "addons.m" and "addons.o" in members:
            status, note = "adapted-partial", "Détection, sélection, téléchargement vérifié et installation via l’API partagée ; dialogues de la bibliothèque et vrais installateurs Windows à valider"
        elif path.name == "locale.m" and "locale.o" in members:
            status, note = "adapted-partial", "Foundation : région, langues et faits NLS ; dispositions Carbon non portées, repli clavier existant"
        elif path.stem + ".o" in members:
            status, note = "shared", "Unité commune compilée dans libmast.a avec adaptations iOS ; présence ne signifie pas parité fonctionnelle"
        elif path.name in replacements and path.name != "changes.c":
            status, note = "adapted-partial", replacements[path.name]
        elif path.name in absent:
            status, note = "not-ported-or-mac-specific", absent[path.name]
        elif path.stem in ("arm", "ec", "ec-crt", "ec-heap", "ec-quick", "ec-reads"):
            status, note = "not-ported", "Windows ARM64/ARM64EC : voies natives non compilées et fonctions iOS vides"
        else:
            status, note = "unclassified", "Vérification manuelle nécessaire"
            issues.append(f"Unclassified macOS host compilation unit: {path.name}")
        host_units.append(dict(source=str(path.relative_to(MAST)), status=status, note=note))
    public_headers = "\n".join((MAST / "include" / name).read_text() for name in ("mast.h", "mast-addons.h"))
    header = re.sub(r"/\*.*?\*/|//[^\n]*", "", public_headers, flags=re.S)
    api = sorted(set(re.findall(r"\b(mast_[a-z_]+)\s*\(", header)))
    nm = subprocess.run([str(args.nm), "--defined-only", "--extern-only", "--just-symbol-name",
                         str(artifacts / "MastRuntime.framework/MastRuntime")], text=True, capture_output=True)
    (out / "nm.log").write_text(nm.stderr)
    nm.check_returncode()
    symbols = set(nm.stdout.splitlines())
    public_api = dict(macOSHeaderFunctions=api, absentFromIOSStaticArchive=[s for s in api if "_" + s not in symbols],
                      explicitStubs=[s for s in api if s in stubs],
                      note="Symbol presence does not establish compatible signatures or supported behavior. Use the iOS headers/API.")
    mac_nm = subprocess.run([str(args.nm), "--defined-only", "--extern-only", "--just-symbol-name", str(mac / "Libraries/libmast.dylib")],
                            capture_output=True, text=True, check=True)
    public_api["absentFromMacOSLibrary"] = [s for s in api if "_" + s not in set(mac_nm.stdout.splitlines())]
    public_api["headerMatchesOfficialMacOS"] = sha(MAST / "include/mast.h") == sha(mac / "Headers/mast.h")
    (out / "public-api.json").write_text(json.dumps(public_api, indent=2) + "\n")

    support = artifacts / "MastRuntimeSupport"
    packaged_support = compare(tree(resources), tree(support / "MastResources"))
    if packaged_support["missing"] or packaged_support["changed"]:
        issues.append("Framework support resources differ from app")
    dylibs = []
    for path in sorted((IOS / "Frameworks").glob("*.dylib")):
        other = support / "Frameworks" / path.name
        same = other.is_file() and text_hash(path) == text_hash(other)
        dylibs.append(dict(name=path.name, sameNativeText=same))
        if not same:
            issues.append(f"Framework support native code mismatch: {path.name}")
    extra_support = sorted({p.name for p in (support / "Frameworks").glob("*.dylib")} - {p["name"] for p in dylibs})
    if extra_support:
        issues.append(f"Unexpected framework support libraries: {extra_support}")
    fsr = compare(tree(IOS / "MastFSR4"), tree(support / "MastFSR4"))
    if fsr["missing"] or fsr["changed"]:
        issues.append("FSR4 support resources differ from app")
    ipa_issues = []
    with zipfile.ZipFile(artifacts / "Mast-iOS-development.ipa") as package:
        app_files = tree(IOS)
        expected_names = {"Payload/Mast.app/" + name for name in app_files}
        extra_ipa = sorted({p.filename for p in package.infolist() if not p.is_dir()} - expected_names)
        ipa_issues.extend(extra_ipa)
        for name, path in app_files.items():
            entry = "Payload/Mast.app/" + name
            try:
                if hashlib.sha256(package.read(entry)).hexdigest() != sha(path):
                    ipa_issues.append(name)
            except KeyError:
                ipa_issues.append(name)
    if ipa_issues:
        issues.append("IPA does not match signed app")
    mac_library_inventory = []
    for path in sorted(mac.rglob("*.dylib")):
        if not path.is_file() or path.is_symlink():
            continue
        relative = path.relative_to(mac)
        category = relative.parts[1] if relative.parts[0] == "Bridges" else "Libraries"
        mac_library_inventory.append(dict(path=str(relative), component=category))
    gaps = []
    if not libraries["complete"]:
        missing_bridges = [entry["macOS"] for entry in libraries["bridges"] if not entry["embedded"]]
        gaps.append("Ponts du paquet macOS absents : " + ", ".join(missing_bridges))
    if stubs:
        gaps.append(f"{len(stubs)} définitions NO/FAILS actives dans ios/stubs.c, dont ARM/ARM64EC et fonctions d’intégration macOS")
    if public_api["absentFromIOSStaticArchive"]:
        gaps.append(f"{len(public_api['absentFromIOSStaticArchive'])} fonctions de l’API publique macOS absentes de l’archive iOS, et des symboles présents mais vides")
    if omitted:
        gaps.append("Ressources macOS non embarquées : " + ", ".join(omitted) + " ; le profil Control local ne remplace pas le catalogue général")
    if mac_system["missing"]:
        gaps.append(f"{len(mac_system['missing'])} fichiers système du paquet macOS absents : {mac_system['missingGroups']}")
    gaps += ["Optimisations d’appels Direct3D 11 absentes ; cache persistant iOS expérimental et désactivé par défaut",
             "Webviews, accessibilité du contenu Windows et sélecteurs natifs de fichiers Windows non transposés intégralement"]
    gaps += ["Windows x86 32 bits, ARM64 et ARM64EC non pris en charge par le lanceur iOS",
             "Notifications de fichiers iOS par échantillonnage : changements brefs non garantis, limites de charge, validation complète dans un programme Windows sur appareil non établie",
             "Compatibilité étendue Mono et SDL Windows à valider sur iPhone ; dispositions clavier Carbon non portées",
             "Microphone porté avec accès par programme et validation physique en attente",
             "VideoToolbox et export MP4 raccordés. La validation vidéo sur iPhone reste ouverte.",
             "MIDI à valider sur iPhone ; USB/HID générique incomplet",
             "GStreamer/plugins et gestion macOS des composants additionnels remplacés partiellement ou absents",
             "Isolation, sous-processus, UI, notifications d’hôte et durée de vie des ponts adaptés à iOS, sans parité générale établie"]
    full_port = not issues and not gaps
    report = dict(version=info["CFBundleShortVersionString"], build=info["CFBundleVersion"],
                  sourceBase=sources["mast"], sourceHead=subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=MAST, text=True).strip(),
                  archivedMacOSVersion=libraries["versions"]["macOSFramework"],
                  macOSReferencePath=str(mac.relative_to(ROOT)) if mac.is_relative_to(ROOT) else str(mac),
                  scope="Current source declarations/build inputs plus actual app, IPA and support resources. No full Windows API conformance claim.",
                  packagingPassed=not issues, fullPort=full_port, functionalParityEstablished=False,
                  issues=issues, currentOwnBridges=bridges, currentExternalEngines=external,
                  sourceBridgeInventoryMatchesArchive=expected_bridges == archived_bridges, archivedMacLibraries=mac_library_inventory,
                  extraIOSProviders=sorted(set(native) - {p["name"] for p in bridges} - {"mullion"}),
                  core=core, hostCompilationUnits=host_units, explicitMacroStubDefinitions=stubs, publicAPI=public_api,
                  windowsSystem=system, macOSWindowsSystem=mac_system, generatedResources=resource_rows, omittedMacResources=omitted,
                  frameworkSupport=dict(resources=packaged_support, nativeLibraries=dylibs, fsr4=fsr), ipaMismatches=ipa_issues,
                  knownPortGaps=gaps)
    (out / "components.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    unit_lines = ["# Unités hôtes macOS → iOS", "", f"{len(host_units)} unités des sources actuelles. "
                  "Le classement décrit leur compilation ou remplacement ; il ne certifie pas toutes leurs fonctions.", "",
                  "| Source macOS | Classement | Traitement iOS |", "| --- | --- | --- |"]
    unit_lines += [f"| `{row['source']}` | {row['status']} | {row['note']} |" for row in host_units]
    (out / "HOST-UNITS.md").write_text("\n".join(unit_lines) + "\n")
    print(json.dumps(dict(fullPort=full_port, packagingPassed=not issues, ownBridges=len(bridges),
                          macOSVersion=libraries["versions"]["macOSFramework"], hostCompilationUnits=len(host_units),
                          archivedBridgesEmbedded=sum(b["embedded"] for b in libraries["bridges"]), archivedBridges=len(libraries["bridges"]),
                          macroStubDefinitions=len(stubs), missingPublicAPIs=len(public_api["absentFromIOSStaticArchive"]),
                          missingMacSystemFiles=len(mac_system["missing"]), missingMacSystemGroups=mac_system["missingGroups"],
                          omittedMacResources=omitted, issues=issues), indent=2, ensure_ascii=False))
    raise SystemExit(1 if issues else 2 if args.require_complete and not full_port else 0)


if __name__ == "__main__":
    main()
