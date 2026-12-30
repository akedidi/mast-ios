#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Send ordinary input through Mast's native desktop API on the active Duo test."""
import argparse
import json
from pathlib import Path
import subprocess
import time
import uuid

from test_duo import BUNDLE, DEVICE, device

KEYS = {"enter": (40, 13), "escape": (41, 0), "space": (44, 32),
        "up": (82, 0), "down": (81, 0), "left": (80, 0), "right": (79, 0),
        "end": (77, 0), "pagedown": (78, 0)}
KEYS.update({chr(97 + n): (4 + n, 97 + n) for n in range(26)})


def native_input(folder, args):
    launch = json.loads((folder / "launch.json").read_text())
    command_line = launch["info"]["arguments"]
    environment = json.loads(command_line[command_line.index("--environment-variables") + 1])
    token = environment["MAST_IOS_TEST_TOKEN"]
    # iOS suspends this test channel in the background. Bring the existing
    # process forward, preserving its JIT, and never send input to a fresh run.
    foreground = folder / "input-foreground.json"
    device("process", "launch", BUNDLE, "--json-output", str(foreground), "--timeout", "10", stdout=subprocess.DEVNULL, timeout=15)
    actual = json.loads(foreground.read_text())["result"]["process"]["processIdentifier"]
    expected = launch["result"]["process"]["processIdentifier"]
    if actual != expected:
        raise RuntimeError(f"The test app restarted (expected PID {expected}, got {actual}); start a fresh test launch")
    actions = []
    if args.hide_keyboard:
        actions.append(dict(action="hideKeyboard"))
    if args.shell:
        actions.append(dict(action="shell", name=args.shell))
    if args.launch:
        actions.append(dict(action="launch", program=args.launch))
    if args.text is not None:
        actions.append(dict(action="text", text=args.text))
    if args.shortcut:
        usage, modifiers = {"ctrl-a": (4, 2), "ctrl-c": (6, 2), "ctrl-v": (25, 2), "ctrl-s": (22, 2), "tab": (43, 0), "escape": (41, 0), "enter": (40, 0)}[args.shortcut]
        actions.append(dict(action="shortcut", usage=usage, modifiers=modifiers))
    if args.profile:
        actions.append(dict(action="settings", program=args.game or environment["MAST_IOS_TEST_PROGRAM"], settings=json.loads(args.profile.read_text())))
    if args.measure:
        usage, character = KEYS[args.key] if args.key else (0, 0)
        benchmark = dict(action="benchmark", usage=usage, character=character, seconds=args.measure)
        if args.axis:
            benchmark.update(axis=int(args.axis[0]), value=args.axis[1])
        if args.axes:
            benchmark['axes'] = [[int(args.axes[i]), args.axes[i + 1]] for i in range(0, len(args.axes), 2)]
        actions.append(benchmark)
    elif args.key:
        usage, character = KEYS[args.key]
        actions.append(dict(action="key", usage=usage, character=character, hold=args.hold or 0.2))
    elif args.axis:
        actions.append(dict(action="pad", axis=int(args.axis[0]), value=args.axis[1], hold=args.hold or 0.2))
    if args.tap:
        actions.append(dict(action="tap", x=args.tap[0], y=args.tap[1], hold=0.15))
    if args.wheel:
        x, y = args.at or args.tap or (480, 270)
        actions.append(dict(action="wheel", x=x, y=y, right=args.wheel[0], up=args.wheel[1]))
    results = []
    for action in actions:
        identifier = str(uuid.uuid4())
        action.update(id=identifier, testToken=token, issuedAt=time.time())
        request = folder / ("input-" + identifier + ".json")
        answer = folder / ("input-" + identifier + "-result.json")
        request.write_text(json.dumps(action, indent=2))
        device("copy", "to", "--source", str(request), "--destination", "Documents/test-input.json",
               "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE, "--timeout", "10", stdout=subprocess.DEVNULL, timeout=15)
        deadline = time.monotonic() + (60 if action["action"] == "launch" else 15) + action.get("seconds", 0)
        # The phone acknowledges a timed benchmark only when it ends. Avoid
        # repeatedly opening file-transfer sessions while measuring its GPU.
        if action["action"] == "benchmark":
            time.sleep(action["seconds"])
        while time.monotonic() < deadline:
            try:
                copied = subprocess.run(["xcrun", "devicectl", "device", "copy", "from", "--device", DEVICE,
                                         "--source", f"Documents/test-input-{identifier}-result.json", "--destination", str(answer),
                                         "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE, "--timeout", "5"], capture_output=True, timeout=7)
            except subprocess.TimeoutExpired:
                continue
            if copied.returncode == 0:
                result = json.loads(answer.read_text())
                if result.get("id") == identifier and result.get("testToken") == token:
                    results.append(result)
                    print("Input completed:", action["action"], identifier)
                    if action["action"] in ("benchmark", "shell", "settings"):
                        print(json.dumps(result, indent=2))
                    break
            elif copied.returncode == 64:
                raise RuntimeError(copied.stderr.decode(errors="replace"))
            time.sleep(0.25)
        else:
            raise TimeoutError(f"No acknowledgement for {action['action']}; see {request}")
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--key", choices=KEYS)
    parser.add_argument("--tap", nargs=2, type=float, metavar=("X", "Y"), help="Windows desktop coordinates")
    parser.add_argument("--hide-keyboard", action="store_true")
    parser.add_argument("--wheel", nargs=2, type=int, metavar=("RIGHT", "UP"))
    parser.add_argument("--at", nargs=2, type=float, metavar=("X", "Y"), help="Pointer position for wheel input")
    parser.add_argument("--hold", type=float, default=0, help="Hold the key for this many seconds while the guest runs")
    parser.add_argument("--measure", type=float, help="Measure presented Metal frames for 1 to 30 seconds; optionally hold --key")
    parser.add_argument("--axis", nargs=2, type=float, metavar=("AXIS", "VALUE"), help="Operate the same analog state as the SwiftUI sticks (axes 0 to 5)")
    parser.add_argument("--axes", nargs="+", type=float, help="Hold multiple AXIS VALUE pairs during --measure, then release them together")
    parser.add_argument("--shell", choices=["state", "test-input-lock", "test-input-unlock", "graphics-probe", "menu", "resume", "quit", "settings", "settings-display", "settings-close", "mini-player", "mini-player-restore", "console", "statistics", "language-fr", "language-es", "language-en", "language-system", "artwork-settings", "artwork-search", "artwork-done", "touch-controls", "chrome-hide", "chrome-show", "haptics-test"])
    parser.add_argument("--launch", help="Launch a library-relative executable through the SwiftUI host API")
    parser.add_argument("--text", help="Type text into the active Windows field")
    parser.add_argument("--shortcut", choices=["ctrl-a", "ctrl-c", "ctrl-v", "ctrl-s", "tab", "escape", "enter"])
    parser.add_argument("--profile", type=Path, help="Save a game settings JSON through the same API as the SwiftUI editor")
    parser.add_argument("--game", help="Game for --profile; defaults to the launch test program")
    args = parser.parse_args()
    if not (args.key or args.tap or args.hide_keyboard or args.wheel or args.measure or args.axis or args.shell or args.launch or args.profile or args.text is not None or args.shortcut):
        parser.error("Select an input action")
    if args.hold < 0 or args.hold > 10 or (args.hold and not (args.key or args.axis)):
        parser.error("--hold requires --key and a duration from 0 to 10 seconds")
    if args.measure is not None and not 1 <= args.measure <= 30:
        parser.error("--measure must be from 1 to 30 seconds")
    if args.axis and (args.axis[0] != int(args.axis[0]) or not 0 <= args.axis[0] <= 5 or not -1 <= args.axis[1] <= 1):
        parser.error("--axis requires an integer axis 0 to 5 and a value from -1 to 1")
    if args.axes and (not args.measure or args.axis or len(args.axes) % 2 or any(
            args.axes[i] != int(args.axes[i]) or not 0 <= args.axes[i] <= 5 or not -1 <= args.axes[i + 1] <= 1
            for i in range(0, len(args.axes), 2))):
        parser.error("--axes requires --measure and AXIS VALUE pairs; use it separately from --axis")
    folder = args.folder.resolve()
    native_input(folder, args)


if __name__ == "__main__":
    main()
