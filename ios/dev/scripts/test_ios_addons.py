#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate the iOS redistributable API with disposable Windows fixtures."""
import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import time

from project_paths import ROOT, MAST

SIMULATOR_TARGET = "arm64-apple-ios17.4-simulator"


def run(*args, env=None, timeout=120):
    return subprocess.check_output(list(map(str, args)), cwd=MAST, text=True, env=env, timeout=timeout).strip()


def native_runner(source, output, build):
    frameworks = ("Foundation", "CoreFoundation", "CoreGraphics", "CoreText", "ImageIO", "Security")
    libraries = [build / name for name in ("libmast.a", "runtime.a", "libreaders.a")]
    links = [part for name in frameworks for part in ("-framework", name)]
    run("xcrun", "--sdk", "iphonesimulator", "clang", "-target", SIMULATOR_TARGET, "-O1", "-Wall", "-Werror",
        "-I", MAST, ROOT / "tests" / source, *libraries, *links, "-lcompression", "-lresolv",
        "-Wl,-rpath,@executable_path/Frameworks", "-o", output)


def fixtures(args, stage):
    home = stage / "Home"
    redist = home / "Game/_Redist/OpenAL"
    for directory in (redist, home / "Other", home / "Containers", home / "BusyC"):
        directory.mkdir(parents=True, exist_ok=True)
    clang = args.llvm / "x86_64-w64-mingw32-clang"
    source = MAST / "tests/launching/addon.c"
    run(clang, "-O1", "-shared", source, "-o", redist / "payload.bin")
    definition = stage / "openal.def"
    definition.write_text("LIBRARY OpenAL32.dll\nEXPORTS\nalGetError\n")
    run(args.llvm / "x86_64-w64-mingw32-dlltool", "-d", definition, "-l", stage / "openal.a")
    run(clang, "-O1", "-mwindows", "-DGAME", source, stage / "openal.a", "-o", home / "Game/Game.exe")
    shutil.copy2(home / "Game/Game.exe", home / "Other/Game.exe")
    resource = stage / "installer.rc"
    resource.write_text('1 VERSIONINFO\nBEGIN\nBLOCK "StringFileInfo"\nBEGIN\nBLOCK "040904b0"\nBEGIN\n'
                        'VALUE "CompanyName", "Creative Labs Inc."\nVALUE "ProductName", "OpenAL Installer"\nEND\nEND\nEND\n')
    run(args.llvm / "x86_64-w64-mingw32-windres", resource, stage / "installer.o")
    run(clang, "-O1", "-mwindows", "-DINSTALLER", source, stage / "installer.o", "-o", redist / "oalinst.exe")
    (redist / "fail").touch()
    run(clang, "-O1", ROOT / "tests/windows_exit_status.c", "-o", home / "exit.exe")
    return home


def downloads(args, stage, environment):
    native_runner("ios_addon_fetch.c", stage / "fetch-runner", args.build_dir)
    unsigned = stage / "Home/Game/Game.exe"
    results = []
    for mode in ["invalid", "cancel"] + (["valid"] if args.signed_installer else []):
        payload = args.signed_installer if mode == "valid" else unsigned

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                data = payload.read_bytes()
                self.send_response(200)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                chunk = 4096 if mode == "cancel" else 65536
                try:
                    for offset in range(0, len(data), chunk):
                        self.wfile.write(data[offset:offset + chunk])
                        self.wfile.flush()
                        if mode == "cancel":
                            time.sleep(0.05)
                except (BrokenPipeError, ConnectionResetError):
                    pass

            def log_message(self, *args):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        env = dict(environment, SIMCTL_CHILD_MAST_DOWNLOADS=f"http://127.0.0.1:{server.server_port}")
        try:
            result = run("xcrun", "simctl", "spawn", args.simulator, stage / "fetch-runner", mode, env=env)
            results.append(result)
        finally:
            server.shutdown()
            server.server_close()
            thread.join()
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--simulator", required=True, help="UUID of an already booted iOS simulator")
    parser.add_argument("--llvm", required=True, type=Path, help="LLVM-MinGW bin directory")
    parser.add_argument("--build-dir", required=True, type=Path, help="arm64 simulator core archives and Frameworks")
    parser.add_argument("--resources", required=True, type=Path, help="Assembled MastResources directory")
    parser.add_argument("--signed-installer", type=Path, help="Official Microsoft VC14 x64 redistributable for the signed-download test")
    args = parser.parse_args()
    for name in ("llvm", "build_dir", "resources", "signed_installer"):
        value = getattr(args, name)
        if value is not None:
            setattr(args, name, value.resolve())
    devices = json.loads(run("xcrun", "simctl", "list", "devices", "booted", "--json"))["devices"]
    if not any(device["udid"] == args.simulator for runtime, group in devices.items() if ".iOS-" in runtime for device in group):
        parser.error("--simulator must identify a booted iOS simulator")
    for file in (args.build_dir / "libmast.a", args.build_dir / "runtime.a", args.build_dir / "libreaders.a",
                 args.resources / "system.hive", args.resources / "signatures.db"):
        if not file.is_file():
            parser.error(f"missing simulator input: {file}")
    out = ROOT / "artifacts/addons-parity"
    out.mkdir(parents=True, exist_ok=True)
    (out / "result.json").unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="run-", dir=out) as temporary:
        stage = Path(temporary)
        (stage / "Frameworks").symlink_to(args.build_dir / "Frameworks", target_is_directory=True)
        home = fixtures(args, stage)
        environment = dict(os.environ, SIMCTL_CHILD_HOME=str(home), SIMCTL_CHILD_MAST_CONTAINERS=str(home / "Containers"),
                           SIMCTL_CHILD_MAST_RESOURCES=str(args.resources))
        native_runner("ios_addon_install.c", stage / "install-runner", args.build_dir)
        checks = [run("xcrun", "simctl", "spawn", args.simulator, stage / "install-runner", home / "Game/Game.exe",
                      args.resources, home / "Game/_Redist/OpenAL/fail", home / "Other/Game.exe", env=environment)]
        native_runner("ios_host_api_busy.c", stage / "busy-runner", args.build_dir)
        checks.append(run("xcrun", "simctl", "spawn", args.simulator, stage / "busy-runner", home / "exit.exe",
                          args.resources, home / "BusyC", env=environment))
        checks.extend(downloads(args, stage, environment))
    sources = [MAST / name for name in ("host/addons.m", "ios/addons.c", "ios/addons-api.m", "ios/entry.c",
                                       "ios/host-api.c", "ios/held.c", "runtime/src/check.rt")]
    result = dict(passed=True, scope="Windows x64 fixtures and the public framework API on iOS Simulator",
                  signedDownloadTested=args.signed_installer is not None, checks=checks,
                  sources={str(file.relative_to(MAST)): hashlib.sha256(file.read_bytes()).hexdigest() for file in sources})
    (out / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
