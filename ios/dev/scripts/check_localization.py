#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Validate the three complete catalogs and literal localization references."""
import json
from pathlib import Path
import re
import subprocess

from localization_sources import APP, FILES, strings, template


def main():
    tables = {}
    for code in ("fr", "es", "en"):
        path = APP / "Localizations" / (code + ".lproj/Localizable.strings")
        subprocess.run(["plutil", "-lint", str(path)], check=True, stdout=subprocess.DEVNULL)
        tables[code] = json.loads(subprocess.check_output(["plutil", "-convert", "json", "-o", "-", str(path)]))
    keys = set(tables["fr"])
    placeholders = lambda text: sorted(re.findall(r"\{[0-9]+\}|%(?:[0-9]+\$)?[-+0 #]*(?:[0-9]+)?(?:\.[0-9]+)?[sdif@]", text))
    for code, table in tables.items():
        assert set(table) == keys, (code, keys - set(table), set(table) - keys)
        for key, value in table.items():
            assert isinstance(value, str) and value.strip(), (code, key)
            assert placeholders(value) == placeholders(tables["fr"][key]), (code, key, value)
    used = set()
    stable_values = {"Handheld", "Low", "Medium", "High"}
    for name in FILES + ["Localization.swift"]:
        source = (APP / name).read_text()
        for start, _, parts in strings(source):
            prefix = source[max(0, start - 40):start]
            key, arguments = template(parts)
            localized = re.search(r"L10n\.(?:text|format)\(\s*$", prefix)
            if name != "Localization.swift" and key in keys and key not in stable_values:
                assert localized, ("Unlocalized UI key", name, key)
            if localized:
                assert not arguments and key in keys, (name, key)
                used.add(key)
    for name in ("main.m", "Frontend.inc"):
        source = (APP / name).read_text()
        for key in re.findall(r'frontend_localized\(@"([^"\n]+)"\)', source):
            assert key in keys, (name, key)
            used.add(key)
    # These are persisted IDs and cannot change with a label's translation.
    source = (APP / "Library.swift").read_text()
    assert 'var graphicsPreset = "Handheld"' in source
    assert 'var kind = "application"' in source
    assert '["Handheld","Low","Medium","High"]' in source
    result = dict(passed=True, languages=list(tables), keysPerLanguage=len(keys), literalReferences=len(used),
                  scope="Property-list syntax, key coverage, nonempty values, format placeholders and stable stored IDs")
    out = Path(__file__).resolve().parents[1] / "reports/localization/catalog-validation.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
