#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate the installed shell, live controls/stats and a same-process relaunch."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import time

from project_paths import ROOT, MAST


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--measure-walking", action="store_true", help="Only use after visually confirming an active playable scene")
    args = parser.parse_args()
    folder = args.folder.resolve()
    history = []

    def input_step(name, *options):
        with (folder / (name + "-command.log")).open("w") as log:
            subprocess.run([sys.executable, str(ROOT / "scripts/input_duo.py"), str(folder), *options], check=True, stdout=log, stderr=subprocess.STDOUT)
        files = sorted(folder.glob("input-*-result.json"), key=lambda p: p.stat().st_mtime_ns)
        result = json.loads(files[-1].read_text())
        history.append(dict(step=name, result=result))
        (folder / "shell-validation-progress.json").write_text(json.dumps(history, indent=2))
        print(name, json.dumps(result.get("frontend", {})), flush=True)
        return result

    def snapshot(name):
        subprocess.run([sys.executable, str(ROOT / "scripts/snapshot_duo.py"), str(folder), name, "--screen-only"], check=True, stdout=subprocess.DEVNULL)

    state = input_step("initial-state", "--shell", "state")["frontend"]
    pid = state["pid"]
    if not state["running"] or not state["jitReady"]:
        raise RuntimeError("Control must be running with the JIT before this validation")
    measure = None
    if args.measure_walking:
        snapshot("before-stick-walk")
        measure = input_step("analog-walk", "--axis", "1", "0.55", "--measure", "10")
        (folder / "analog-walking-fps.json").write_text(json.dumps(measure, indent=2))
        if measure["presentedFrames"] < 1 or measure["fps"] <= 0:
            raise RuntimeError("No actual presented frames during analog movement")
        snapshot("analog-walking")
        state = measure["frontend"]
    if not state["statisticsVisible"]:
        input_step("show-stats-initial", "--shell", "statistics")
    state = input_step("hide-stats", "--shell", "statistics")["frontend"]
    if state["statisticsVisible"]:
        raise RuntimeError("The statistics switch did not hide the overlay")
    snapshot("statistics-hidden")
    state = input_step("show-stats", "--shell", "statistics")["frontend"]
    if not state["statisticsVisible"] or state["memoryFootprintBytes"] <= 0 or state["metalAllocatedBytes"] <= 0:
        raise RuntimeError("Statistics or memory counters are not available")
    snapshot("statistics-visible")
    input_step("open-mast-menu", "--shell", "menu")
    snapshot("mast-menu")
    # The request is processed while a SwiftUI sheet is on screen.
    state = input_step("state-under-menu-sheet", "--shell", "state")["frontend"]
    if not state["running"] or state["pid"] != pid:
        raise RuntimeError("The menu test lost the running guest or app")
    input_step("quit-to-library", "--shell", "quit")
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        state = input_step("waiting-library", "--shell", "state")["frontend"]
        if not state["running"]:
            break
        time.sleep(0.5)
    else:
        raise RuntimeError("The runtime did not return to the library")
    if state["pid"] != pid or not state["jitReady"]:
        raise RuntimeError("The app process or JIT was lost during exit")
    snapshot("library-after-exit")
    input_step("console-mode-on", "--shell", "console")
    snapshot("console-mode")
    input_step("console-mode-off", "--shell", "console")
    input_step("relaunch-control", "--launch", "CONTROLResonant/CONTROLResonant.exe")
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        state = input_step("waiting-relaunch", "--shell", "state")["frontend"]
        if state["hasWindow"] and state["running"]:
            break
        time.sleep(1)
    else:
        raise RuntimeError("Control did not create its window after relaunch")
    if state["pid"] != pid or not state["jitReady"]:
        raise RuntimeError("Relaunch did not keep the same app and JIT")
    time.sleep(4)
    input_step("relaunch-continue", "--key", "enter", "--hold", "0.3")
    time.sleep(3)
    input_step("relaunch-skip", "--key", "space", "--hold", "0.2")
    time.sleep(3)
    snapshot("relaunch-rendering")
    final = input_step("final-state", "--shell", "state")["frontend"]
    rendering = input_step("relaunch-presented-frames", "--measure", "2")
    if rendering["presentedFrames"] < 1:
        raise RuntimeError("No actual Metal presentation after relaunch")
    report = dict(passed=True, appPID=pid, final=final, analogFPS=measure["fps"] if measure else None, observedSteps=len(history),
                  relaunchPresentedFrames=rendering["presentedFrames"],
                  scope="Native shell/input APIs, stats, same-process/JIT relaunch with Metal presentation; screenshots require visual review. No physical controller attached; no gameplay FPS unless explicitly requested.")
    (folder / "shell-validation.json").write_text(json.dumps(report, indent=2))
    print("PASS", json.dumps(report), flush=True)


if __name__ == "__main__":
    main()
