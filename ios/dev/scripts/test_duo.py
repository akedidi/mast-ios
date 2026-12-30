#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Run a Windows validation program on the Duo, optionally with Mast's JIT."""
import argparse
import json
import os
import re
from pathlib import Path
import subprocess
import time
import uuid

from project_paths import ROOT, MAST
DEVICE = os.environ.get("MAST_IOS_DEVICE", "")
BUNDLE = os.environ.get("MAST_IOS_BUNDLE", "org.example.mastios")


def device(*args, **kwargs):
    if not DEVICE:
        raise SystemExit("Set MAST_IOS_DEVICE to the explicit identifier of your test iPhone first.")
    return subprocess.run(["xcrun", "devicectl", "device", *args[:2], "--device", DEVICE, *args[2:]], check=True, **kwargs)


def wait_for_log(path, text, process, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        output = path.read_text(errors="replace")
        if text in output:
            return
        if process.poll() is not None or "error:" in output or "exited with status" in output:
            raise RuntimeError(output[-4000:])
        time.sleep(0.5)
    raise TimeoutError(f"Waiting for {text}; see {path}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("program", choices=["smoke", "window", "desktop", "bridges", "extra-bridges", "d3d12", "dlss11", "dlss12", "dlss12-lifecycle", "upscale-quality", "resources", "memory", "control"])
    p.add_argument("--upscale-quality", choices=["game", "performance", "balanced", "quality"], help="Explicit test-only quality override")
    p.add_argument("--jit", action="store_true")
    p.add_argument("--jit-init", choices=["auto", "bulk", "pages"], default="auto", help="Debugger initialization: tagged native pages automatically, legacy bulk fallback")
    p.add_argument("--jit-wait-seconds", type=int, help="Explicit test-only wait before a missing-JIT launch returns to the library (0..30)")
    p.add_argument("--screenshot", action="store_true")
    p.add_argument("--metal-validation", action="store_true", help="Enable Apple's Metal API diagnostics")
    p.add_argument("--graphics-log", action="store_true", help="Log the graphics bridge's effective configuration and scaler creation")
    p.add_argument("--fsr4-probe", action="store_true", help="Run the explicit iOS FSR4 GPU diagnostic from graphics-probe")
    p.add_argument("--fsr4", action="store_true", help="Explicit native AMD API / FSR4 integration test")
    p.add_argument("--framegen", action="store_true", help="Explicit native MetalFX interpolation test")
    p.add_argument("--framegen-slots", type=int, choices=[3, 6], help="Explicit A/B test of interpolation output retention")
    p.add_argument("--framegen-held-queue", choices=["allow", "skip"], help="Explicit A/B test of deferred interpolation")
    p.add_argument("--dump-frames", help="Bounded GPU readback diagnostic, first:count (up to 16 rendered/generated pairs)")
    p.add_argument("--nvext", action="store_true", help="Request Mullion's implemented native NGX/NVAPI extension")
    p.add_argument("--graphics-log-level", choices=["error", "warn", "info", "debug"], default="info")
    p.add_argument("--heap-probe", action="store_true", help="Probe native Metal heap storage and sparse page combinations")
    p.add_argument("--guest-gb", type=int, choices=[2, 4, 8, 16, 32], help="Cap the guest virtual reservation for allocation diagnostics")
    p.add_argument("--trace", help="Mast API trace filter, for example VirtualAlloc*,NtAllocateVirtualMemory*")
    p.add_argument("--watch-fault", action="store_true", help="Keep LLDB attached until it captures a native fault")
    p.add_argument("--library", action="store_true", help="Show the SwiftUI library before launching through its test input channel")
    p.add_argument("--report-name", help="Save this run in a named reports/duo subfolder")
    p.add_argument("--repeat", type=int, choices=[1, 2, 3], default=1)
    p.add_argument("--hd", action="store_true")
    p.add_argument("--observe", type=int, choices=[0, 30, 60, 120, 180], default=0, help="Observe startup instead of requiring the program to exit")
    a = p.parse_args()
    if a.dump_frames and (not re.fullmatch(r"[0-9]+:[0-9]+", a.dump_frames) or not 1 <= int(a.dump_frames.split(":")[1]) <= 16):
        p.error("--dump-frames requires first:count, with count from 1 to 16")
    if a.watch_fault and not a.jit:
        p.error("--watch-fault requires --jit")
    if a.jit_wait_seconds is not None and not 0 <= a.jit_wait_seconds <= 30:
        p.error("--jit-wait-seconds must be from 0 to 30")
    if a.program == "control" and not a.observe:
        p.error("Control is an interactive game; use --observe to capture its startup")
    if a.report_name and (Path(a.report_name).name != a.report_name or a.report_name in (".", "..")):
        p.error("--report-name must be one folder name")
    folder = ROOT / "reports/duo" / (a.report_name or (a.program + ("-jit" if a.jit else "-interpreted")))
    folder.mkdir(parents=True, exist_ok=True)
    result_file = folder / "result.json"
    result_file.unlink(missing_ok=True)
    token = str(uuid.uuid4())
    launch = folder / "launch.json"
    program = "CONTROLResonant/CONTROLResonant.exe" if a.program == "control" else f"Mast-validation/{a.program}.exe"
    options = {"MAST_IOS_TEST_PROGRAM": program, "MAST_IOS_TEST_MODE": "jit" if a.jit else "interpreted", "MAST_IOS_TEST_TOKEN": token,
               "MAST_IOS_TEST_REPEATS": str(a.repeat), "MAST_IOS_TEST_RESOLUTION": "720p" if a.hd else "540p"}
    if a.metal_validation:
        options["MTL_DEBUG_LAYER"] = "1"
    if a.jit_wait_seconds is not None:
        options["MAST_IOS_TEST_JIT_WAIT_SECONDS"] = str(a.jit_wait_seconds)
    if a.graphics_log:
        options["MULLION_LOG_LEVEL"] = a.graphics_log_level
    if a.fsr4_probe:
        options["MAST_IOS_FSR4_PROBE"] = "1"
    if a.fsr4: options["MAST_IOS_TEST_FSR4"] = "1"
    if a.upscale_quality: options["MAST_IOS_TEST_UPSCALE_QUALITY"] = a.upscale_quality
    if a.framegen: options["MAST_IOS_TEST_FRAMEGEN"] = "1"
    if a.framegen_slots: options["MAST_IOS_TEST_FRAMEGEN_SLOTS"] = str(a.framegen_slots)
    if a.framegen_held_queue == "skip": options["MAST_IOS_TEST_SKIP_HELD_FRAMEGEN"] = "1"
    if a.dump_frames:
        options["MULLION_D3D12_DUMP_FRAMES"] = a.dump_frames
        # The token-authorized app test hook uses Documents/FrameCaptures.
    if a.nvext:
        options["MULLION_ENABLE_NVEXT"] = "1"
    if a.heap_probe:
        options["MAST_IOS_HEAP_PROBE"] = "1"
    if a.guest_gb:
        options["MAST_IOS_GUEST_GB"] = str(a.guest_gb)
    if a.trace:
        options["MAST_TRACE"] = a.trace
    if a.library:
        options["MAST_IOS_TEST_NO_AUTOSTART"] = "1"
    command = ["process", "launch", "--terminate-existing", "--environment-variables", json.dumps(options), "--json-output", str(launch)]
    if a.jit:
        command += ["--start-stopped"]
    command += [BUNDLE]
    device(*command)
    pid = json.loads(launch.read_text())["result"]["process"]["processIdentifier"]
    if a.jit:
        log = folder / "lldb.log"
        with log.open("w") as output:
            debugger = subprocess.Popen(["xcrun", "lldb", "--no-lldbinit", str(MAST / "build/ios/Payload/Mast.app/Mast")], stdin=subprocess.PIPE, stdout=output, stderr=subprocess.STDOUT, text=True)
            def send(command):
                debugger.stdin.write(command + "\n")
                debugger.stdin.flush()
            try:
                send("settings set use-color false")
                send("settings set show-statusline false")
                if a.watch_fault:
                    send("settings set platform.plugin.darwin.ignored-exceptions EXC_BAD_ACCESS")
                send("device select " + DEVICE)
                time.sleep(3)
                send(f"device process attach -p {pid}")
                wait_for_log(log, f"Process {pid} stopped", debugger, 60)
                send("command script import " + str(ROOT / "scripts/lldb_jit.py"))
                send("mast-enable-jit" + (" --watch-fault" if a.watch_fault else "") + (" --pages" if a.jit_init == "pages" else " --bulk" if a.jit_init == "bulk" else ""))
                wait_for_log(log, "Mast debug: captured fault" if a.watch_fault else "debugger detached after memory request", debugger, 600 if a.library else 240 if a.watch_fault else 120)
            finally:
                if debugger.poll() is None:
                    send("quit")
                    try:
                        debugger.wait(10)
                    except subprocess.TimeoutExpired:
                        debugger.terminate()
    if a.observe:
        for _ in range(a.observe):
            time.sleep(1)
    if a.screenshot:
        time.sleep(3)
        displays = folder / "displays.json"
        device("info", "displays", "--json-output", str(displays), stdout=subprocess.DEVNULL)
        screens = json.loads(displays.read_text())["result"]["displays"]
        active = next(d for d in screens if d["active"])
        device("capture", "screenshot", "--display-unique-id", active["uniqueId"], "--destination", str(folder / "screen.png"))
    if a.observe:
        device("copy", "from", "--source", "Documents/mast.txt", "--destination", str(folder / "mast.txt"), "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE)
        retrieved = folder / "last-run-retrieved.json"
        copy = subprocess.run(["xcrun", "devicectl", "device", "copy", "from", "--device", DEVICE, "--source", "Documents/last-run.json", "--destination", str(retrieved),
                               "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE], capture_output=True)
        observation = dict(program=program, testToken=token, observedSeconds=a.observe, finished=False)
        if copy.returncode == 0:
            result = json.loads(retrieved.read_text())
            if result.get("testToken") == token:
                result_file.write_text(json.dumps(result, indent=2))
                observation.update(finished=True, result=result)
        processes = folder / "processes.json"
        device("info", "processes", "--json-output", str(processes), stdout=subprocess.DEVNULL)
        running = json.loads(processes.read_text())["result"]["runningProcesses"]
        observation["processRunning"] = any(p["processIdentifier"] == pid for p in running)
        observation["hostExited"] = not observation["processRunning"]
        (folder / "observation.json").write_text(json.dumps(observation, indent=2))
        print("Startup observation:", observation)
        if observation["hostExited"]:
            raise RuntimeError("The iOS host process ended; startup was not successful")
        return
    deadline = time.monotonic() + 60
    result_file = folder / "result.json"
    while time.monotonic() < deadline:
        copy = subprocess.run(["xcrun", "devicectl", "device", "copy", "from", "--device", DEVICE, "--source", "Documents/last-run.json", "--destination", str(result_file), "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE], capture_output=True)
        if copy.returncode == 0:
            result = json.loads(result_file.read_text())
            if result.get("testToken") == token:
                break
        time.sleep(1)
    else:
        raise TimeoutError("The Windows program did not finish this test run")
    device("copy", "from", "--source", "Documents/mast.txt", "--destination", str(folder / "mast.txt"), "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE)
    if result["runtimeError"] or result["exitStatus"] or result["translated"] != a.jit or result["completed"] != a.repeat or result["width"] != (1280 if a.hd else 960):
        raise RuntimeError(result)
    print("PASS:", result)


if __name__ == "__main__":
    main()
