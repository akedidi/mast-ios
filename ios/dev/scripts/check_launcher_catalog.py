#!/usr/bin/env python3
"""Keep the iOS launcher catalogue aligned with the pinned original Mast."""
from pathlib import Path
import re

from project_paths import MAST
original = (MAST / "app/Sources/MastKit/Launchers.swift").read_text()
ios = (MAST / "ios/app/MastStoreCore.swift").read_text()

def cases(source):
    return re.search(r"case steam, [^\n]+", source)[0]

def urls(source):
    return dict(re.findall(r'case \.(\w+): "(https://[^\"]+)"', source))

assert cases(original) == cases(ios), "Launcher list differs from original Mast"
assert urls(original) == urls(ios), "Official installer addresses differ from original Mast"
assert len(urls(ios)) == 7
print("PASS: all seven launchers and official installer URLs match original Mast")
