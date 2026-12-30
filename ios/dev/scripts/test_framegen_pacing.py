#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Mac-only framegen cadence checks. Never discovers or connects to devices."""
from pathlib import Path
import argparse
import re
import shlex
import subprocess

from project_paths import ROOT, MAST
MULLION = MAST / 'src/mullion'
OUT = ROOT / 'artifacts/framegen-pacing-validation'


def run(args):
    print('+', shlex.join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), check=True, cwd=ROOT)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-reference', type=Path, help='Read existing Mullion compiler flags/headers without rebuilding that checkout')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    clang = subprocess.check_output(['xcrun', '-f', 'clang'], text=True).strip()
    for name in ('pacing', 'framegen_pacing'):
        run([clang + '++', '-std=c++20', '-O2', '-Wall', '-Wextra', '-Werror', MULLION / f'tests/host/{name}.cpp', '-o', OUT / name])
        run([OUT / name])
    policy = (MAST / 'ios/app/GraphicsPolicy.m').read_text()
    start = policy.index('static _Atomic int display_link_rate;')
    end = policy.index('static double bounded', start)
    (OUT / 'display-rate.inc').write_text(policy[start:end])
    header = (MULLION / 'src/winemetal/winemetal.h').read_text()
    timing = re.search(r'struct WMTScreenTiming \{.*?\n\};', header, re.S).group()
    bridge = (MULLION / 'src/winemetal/unix/window_display.c').read_text()
    function = bridge[bridge.index('unix_WMTGetScreenTiming('):]
    ios = function[function.index('#ifdef MULLION_IOS') + len('#ifdef MULLION_IOS'):function.index('#endif')]
    (OUT / 'screen-timing.inc').write_text(timing + '\nstatic void screen_timing(struct WMTScreenTiming *timing) {\nuint32_t display_id = timing->display_id;\nmemset(timing, 0, sizeof(*timing));\n' + ios + '\n}\n')
    run([clang, '-fobjc-arc', '-fblocks', '-Wall', '-Wextra', '-Werror', '-I', OUT, ROOT / 'tests/framegen-pacing/display_timing.m', '-framework', 'Foundation', '-framework', 'QuartzCore', '-Wl,-export_dynamic', '-o', OUT / 'display-timing'])
    run([OUT / 'display-timing'])
    sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
    for name in ('GraphicsPolicy', 'Graphics', 'main'):
        run([clang, '-target', 'arm64-apple-ios17.4', '-fobjc-arc', '-fblocks', '-isysroot', sdk, '-DMAST_APPLE_SDK', '-I', MAST, '-Wall', '-Werror', '-c', MAST / f'ios/app/{name}.m', '-o', OUT / f'{name}-ios.o'])
    if args.build_reference:
        # Reuse only read-only toolchain inputs; all object/dependency files go to OUT.
        reference = args.build_reference.resolve()
        ninja = (reference / 'build/ios/mullion/build.ninja').read_text()
        variables = dict(re.findall(r'^(\w+) = (.*)$', ninja, re.M))
        for name, rule in [('src/d3d12/d3d12_swapchain.cpp', 'cpp'), ('src/winemetal/unix/window_display.c', 'objc')]:
            command = re.search(r'^rule ' + rule + r'\n  command = (.*)$', ninja, re.M).group(1)
            obj = OUT / (Path(name).name + '.o')
            values = dict(variables, out=str(obj), **{'in': str(MULLION / name), 'extra': ''})
            for _ in range(3):
                command = re.sub(r'\$(\w+)', lambda m: values.get(m.group(1), m.group()), command)
            tokens = shlex.split(command)
            tokens[0] = clang + ('++' if rule == 'cpp' else '')
            # Keep generated headers/libc++ from the reference; compile the isolated sources.
            for i, token in enumerate(tokens[1:], 1):
                tokens[i] = token.replace(str(reference / 'src/mullion'), str(MULLION)).replace(str(reference / 'ios'), str(MAST / 'ios')).replace('-I' + str(reference / 'include'), '-I' + str(MAST / 'include'))
            mac_sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
            tokens.extend(["-idirafter", str(Path(mac_sdk) / "usr/include")])
            tokens.extend(["-I" + str(reference / "src/mullion/include/native/directx"), "-I" + str(reference / "src/mullion/include/native/windows")])
            run(tokens)
    print('PASS: Mac-only cadence validation; no game/device performance claim')


if __name__ == '__main__':
    main()
