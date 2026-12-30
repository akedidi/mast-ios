#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Capture the active Duo display and current Mast log without restarting it."""
import argparse
import json
from pathlib import Path
import subprocess

from test_duo import BUNDLE, device


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("name")
    parser.add_argument("--screen-only", action="store_true", help="Skip a live log that may grow during transfer")
    args = parser.parse_args()
    if Path(args.name).name != args.name:
        parser.error("name must be a filename stem")
    folder = args.folder.resolve()
    folder.mkdir(parents=True, exist_ok=True)
    stem = folder / args.name
    displays = Path(str(stem) + "-displays.json")
    device("info", "displays", "--json-output", str(displays), stdout=subprocess.DEVNULL)
    active = next(x for x in json.loads(displays.read_text())["result"]["displays"] if x["active"])
    screen = Path(str(stem) + ".png")
    device("capture", "screenshot", "--display-unique-id", active["uniqueId"], "--destination", str(screen))
    subprocess.run(["sips", "-Z", "1280", str(screen), "--out", str(stem) + "-preview.png"], check=True, stdout=subprocess.DEVNULL)
    if not args.screen_only:
        device("copy", "from", "--source", "Documents/mast.txt", "--destination", str(stem) + "-mast.txt",
               "--domain-type", "appDataContainer", "--domain-identifier", BUNDLE, stdout=subprocess.DEVNULL)
    device("info", "processes", "--json-output", str(stem) + "-processes.json", stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
