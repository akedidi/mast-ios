#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Measure an existing Duo session's launch without replacing its process/JIT."""
import argparse
from contextlib import redirect_stdout
import json
from pathlib import Path
import shutil
import time

from input_duo import native_input


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--program", default="CONTROLResonant/CONTROLResonant.exe")
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    if args.output.resolve() != args.session.resolve():
        shutil.copy2(args.session / "launch.json", args.output / "launch.json")
    def request(**values):
        defaults = dict(hide_keyboard=False, shell=None, launch=None, text=None, shortcut=None,
                        profile=None, measure=None, key=None, axis=None, tap=None, wheel=None, at=None)
        defaults.update(values)
        with (args.output / "input.log").open("a") as log, redirect_stdout(log):
            return native_input(args.output, argparse.Namespace(**defaults))[-1]
    before = request(shell="state")["frontend"]
    if before["running"] or not before["jitReady"]:
        raise RuntimeError("Start with the library idle and JIT active; no app is restarted by this measurement")
    began = time.monotonic()
    request(launch=args.program)
    samples = []
    while time.monotonic() - began < args.timeout:
        state = request(shell="state")["frontend"]
        elapsed = time.monotonic() - began
        samples.append(dict(seconds=elapsed, state=state))
        (args.output / "samples.json").write_text(json.dumps(samples, indent=2) + "\n")
        if state["pid"] != before["pid"] or not state["running"]:
            raise RuntimeError("The program ended before its first presented image; keep this run's logs")
        if state["hasWindow"] and state["fps"] > 0:
            result = dict(passed=True, firstObservedPresentationSeconds=elapsed, appPID=state["pid"],
                          jitAlreadyReady=True, nativeFirstPresentedSeconds=state.get("launch", {}).get("firstPresentedSeconds"), state=state,
                          scope="Host-observed first window with a presentation rate, including command/poll transfer overhead. Not time to a playable scene.")
            (args.output / "measurement.json").write_text(json.dumps(result, indent=2) + "\n")
            print(json.dumps(result, indent=2), flush=True)
            return
        time.sleep(0.5)
    raise TimeoutError("No first presented image within the observation limit")


if __name__ == "__main__":
    main()
