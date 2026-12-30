#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Inventory Swift UI literals, retaining nested interpolation expressions."""
from pathlib import Path
import json

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "upstream/mast/ios/app"
FILES = ["Library.swift", "LibrarySupport.swift", "StoreIntegration.swift", "ProgramImportView.swift", "LauncherViews.swift", "DesktopControls.swift", "Artwork.swift", "ArtworkSupport.swift", "MiniPlayer.swift"]


def literal(source, start):
    i, pieces, value = start + 1, [], ""
    while i < len(source):
        c = source[i]
        if c == '"':
            pieces.append((False, value))
            return i + 1, pieces
        if c == "\\":
            if source[i + 1] == "(":
                pieces.append((False, value)); value = ""
                j, depth = i + 2, 1
                begin = j
                while depth:
                    if source[j] == '"': j = literal(source, j)[0]; continue
                    if source[j] == "(": depth += 1
                    if source[j] == ")": depth -= 1
                    j += 1
                pieces.append((True, source[begin:j - 1])); i = j; continue
            value += {"n": "\n", "r": "\r", "t": "\t", "0": "\0"}.get(source[i + 1], source[i + 1])
            i += 2; continue
        value += c; i += 1
    raise ValueError("Unterminated Swift string")


def strings(source):
    i = 0
    while i < len(source):
        if source.startswith("//", i):
            end = source.find("\n", i); i = len(source) if end < 0 else end + 1
        elif source.startswith("/*", i):
            i = source.index("*/", i + 2) + 2
        elif source[i] == '"':
            end, parts = literal(source, i)
            yield i, end, parts
            i = end
        else: i += 1


def template(parts):
    values, key = [], ""
    for expression, value in parts:
        if expression:
            key += "{" + str(len(values)) + "}"; values.append(value)
        else: key += value
    return key, values


if __name__ == "__main__":
    all_keys = {}
    for file in FILES:
        source = (APP / file).read_text()
        for start, end, parts in strings(source):
            key, expressions = template(parts)
            if key and (any(c.isupper() or ord(c) > 127 for c in key) or " " in key):
                all_keys.setdefault(key, []).append(f"{file}:{source.count(chr(10), 0, start) + 1}")
    (ROOT / "reports/localization").mkdir(parents=True, exist_ok=True)
    (ROOT / "reports/localization/source-inventory.json").write_text(json.dumps(all_keys, ensure_ascii=False, indent=2))
    for i, (key, locations) in enumerate(all_keys.items()):
        print(i, json.dumps(key, ensure_ascii=False))
