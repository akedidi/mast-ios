#!/usr/bin/env python3
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# build.py MULLION OUT: writes OUT/build.ninja, which compiles Mullion's bridge for iOS with clang on Linux. Its own meson
# build asks for Xcode; this one takes the lists of sources from its meson.build files and the flags from them by hand.
import os, re, shutil, subprocess, sys
from pathlib import Path

mullion, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
here = Path(__file__).resolve().parent
root = here.parent.parent
env = lambda name: Path(os.environ[name])
llvm_source, llvm_built, sdk, cxx = env('LLVM_SOURCE'), env('LLVM_BUILT'), env('SYSROOT'), env('LIBCXX')
apple_sdk = os.environ.get('IOS_SDK')
if apple_sdk: sdk = Path(apple_sdk)
out.mkdir(parents=True, exist_ok=True)

src = mullion / 'src'

def sources(file, start='', end=None):
    text = re.sub(r'(?m)^\s*#.*$', '', (src / file / 'meson.build').read_text())
    text = text[text.index(start):] if start else text
    if end: text = text[:text.index(end)]
    return [os.path.normpath(src / file / s) for s in re.findall(r"'([\w./]+\.(?:cpp|c))'", text)]

cpp = sources('util', end='if not mullion_crossbuild') + [str(src / 'util/wsi_mast.cpp'), str(src / 'util/wsi_platform_darwin.cpp')]
cpp += sources('mullion', end='if not mullion_crossbuild') + [str(src / 'mullion/mullion_shm_texture.cpp')]
for part in ('dxgi', 'd3d10', 'd3d9'): cpp += sources(part)
cpp += sources('d3d11') + [s for s in sources('d3d12') if not s.endswith('d3d12_loader.cpp')]
cpp += [str(p) for p in sorted((mullion / 'libs/DXBCParser').glob('*.cpp'))]
airconv = sources('airconv', end='airconv_cli_src')
bridge = [s for s in sources('mast', "shared_library('mullion-bridge'", 'mast_tables ]')]
bridge += [str(root.parent.parent / ("ports/amd-fidelityfx/" + part)) for part in ["MastFidelityFX.cpp", "MastFrameGeneration.cpp"]]
objc = [str(src / s) for s in ('winemetal/winemetal_thunks.c', 'winemetal/winemetal_latency.c', 'winemetal/unix/airconv_bridge.c',
                               'winemetal/unix/diagnostics.c', 'winemetal/unix/dispatch.c', 'winemetal/unix/ipc_sync.c',
                               'winemetal/unix/metal_device.c', 'winemetal/unix/metal_encoders.c', 'winemetal/unix/metalfx.c',
                               'winemetal/unix/window_display.c',
                               'winemetal/unix/cache.c', 'mast/mast_objects.c', 'mast/mast_kernel32.c', 'mast/mast_view.m', 'mast/mast_end.m')] + [str(here / 'mac.m')]
cxxlib = sorted(str(p) for p in (cxx / 'libcxx/src').glob('*.cpp') if p.name not in ('print.cpp',)) + \
         sorted(str(p) for p in (cxx / 'libcxx/src/filesystem').glob('*.cpp') if p.name != 'int128_builtins.cpp') + \
         sorted(str(p) for p in (cxx / 'libcxx/src/ryu').glob('*.cpp')) + \
         sorted(str(p) for p in (cxx / 'libcxxabi/src').glob('*.cpp') if p.name not in ('cxa_noexception.cpp', 'cxa_thread_atexit.cpp', 'stdlib_new_delete.cpp'))
includes = [here / 'include', out / 'headers', out / 'made', src / 'nativemetal', src / 'mast', mullion / 'include', mullion / 'libs',
            mullion / 'include/native/directx-overlay', mullion / 'include/native/windows', mullion / 'include/native/directx',
            src / 'util', src / 'mullion', src / 'winemetal', src / 'dxgi', src / 'd3d11', src / 'd3d12', src / 'airconv',
            src / 'airconv/shaders', mullion / 'tests/host/metal', mullion / 'external/nvapi', root / 'include']
base = f'-target arm64-apple-ios17.4 -mcpu=apple-a12 -isysroot {sdk} -O2 -fvisibility=hidden -fblocks -ffunction-sections -fmacro-prefix-map={mullion}/='
defines = '-DNDEBUG -DMULLION_MAST=1 -DMULLION_NATIVE=1 -DMULLION_PAGE_SIZE=4096 -DMULLION_IOS=1'
quiet = '-Wno-nullability-completeness -Wno-extern-c-compat -Wno-microsoft-exception-spec -Wno-unused-command-line-argument -Wno-unknown-pragmas -Wno-visibility -Wno-incompatible-pointer-types'
library = f'-nostdinc++ -include {cxx}/libcxx/include/__config_site -isystem {cxx}/libcxx/include'
if apple_sdk:
    # Keep the C++ implementation in this image: its condition-variable waits
    # must pass through ios/ends.c when a guest ends. The system dylib's waits
    # cannot be intercepted here and can leave the graphics engine occupied.
    library = f'-nostdinc++ -isystem {env("LIBCXX_BUILT")}/include/c++/v1'
    cxxlib = []
version = subprocess.run(['git', '-C', mullion, 'describe', '--always'], capture_output=True, text=True).stdout.strip() or 'unknown'
inc = ' '.join(f'-I{i}' for i in includes)
tools = os.environ.get('LLVM', '/usr/lib/llvm-18/bin')
rules = f'''cc = {tools}/clang
base = {base}
inc = {inc}
rule objc
  command = $cc $base -fobjc-runtime=ios-17.0 -Werror=objc-method-access -x objective-c $inc {defines} {quiet} -MD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule cpp
  command = {tools}/clang++ $base {library} -std=c++20 $inc {defines} -DNOMINMAX -D_WIN32_WINNT=0xa00 {quiet} $extra -MD -MF $out.d -c $in -o $out
  depfile = $out.d
  deps = gcc
rule cxxlib
  command = {tools}/clang++ $base {library} -std=c++23 -I{cxx}/libcxx/src -I{cxx}/libcxx/libc -I{cxx}/libcxxabi/include -I{cxx}/libcxxabi/src -DLIBC_NAMESPACE=__llvm_libc_mast -D_LIBCPP_BUILDING_LIBRARY -D_LIBCXXABI_BUILDING_LIBRARY -DLIBCXX_BUILDING_LIBCXXABI -D_LIBCPP_REMOVE_TRANSITIVE_INCLUDES -DHAVE___CXA_THREAD_ATEXIT_IMPL=0 {quiet} -Wno-everything -c $in -o $out
rule python
  command = python3 $args
rule archive
  command = rm -f $out && {tools}/llvm-ar --format=darwin rcs $out @$out.rsp
  rspfile = $out.rsp
  rspfile_content = $in
'''
lines, made = [rules], []
def rel(path):
    return re.sub(r'[/+]', '_', os.path.relpath(path, mullion if str(path).startswith(str(mullion)) else cxx if str(path).startswith(str(cxx)) else here))
generated = [out / 'made/mullion_command.h', out / 'made/version.h', out / 'made/mast_tables_made.hpp'] + [out / f'made/air_{n}.h' for n in ('msad', 'denorm', 'samplepos', 'tessellation')]
def add(rule, items, extra=''):
    for s in dict.fromkeys(items):
        o = out / 'o' / (rel(s) + '.o')
        lines.append(f'build {o}: {rule} {s} || made' + (f'\n  extra = {extra}' if extra else ''))
        made.append(o)
add('objc', objc)
add('cpp', cpp + bridge + [str(out / 'made/mast_tables_made.cpp')], f'-DMULLION_BRIDGE_VERSION=\'"0.1"\' -Wno-c++11-narrowing')
llvm = f'-I{llvm_source}/llvm/include -I{llvm_built}/include'
add('cpp', airconv, f'{llvm} -fno-exceptions -funwind-tables -fno-rtti -D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS -D__STDC_LIMIT_MACROS -Wno-unnecessary-virtual-specifier -Wno-unknown-warning-option')
lines.append(f'build made: phony {" ".join(map(str, generated))}')
work = [str(o) for o in made]
made.clear()
add('cxxlib', cxxlib)
lines.append(f'build {out}/libmullion.a: archive {" ".join(work)}')
lines.append(f'build {out}/libcxx.a: archive {" ".join(map(str, made))}')
tables = f"{src}/mast/generate_tables.py {src}/mast/mast_interfaces.hpp {src}/mast/narrow_types.py {src}/mast/narrow_layouts.py"
flags = ' '.join([f'{tools}/clang++', base.replace('-fvisibility=hidden ', ''), library, '-std=c++20', inc, defines, '-DNOMINMAX -D_WIN32_WINNT=0xa00', quiet])
lines.append(f'build {out}/made/mast_tables_made.hpp {out}/made/mast_tables_made.cpp: python {tables}\n  args = {src}/mast/generate_tables.py {out}/made/mast_tables_made.hpp {out}/made/mast_tables_made.cpp {flags}')
lines.append(f'build {out}/made/mullion_command.h: python {here}/shaders.py {src}/mullion/mullion_command.metal\n  args = {here}/shaders.py source {src}/mullion/mullion_command.metal {out}/made/mullion_command.h')
for n in ('msad', 'denorm', 'samplepos', 'tessellation'):
    lines.append(f'build {out}/made/air_{n}.h: python {here}/shaders.py {here}/air/metal_stdlib {src}/airconv/shaders/air_{n}.metal\n  args = {here}/shaders.py air {src}/airconv/shaders/air_{n}.metal {out}/made/air_{n}.h')
(out / 'made').mkdir(exist_ok=True)
# iOS has the library, and its header is the same everywhere.
shutil.copy(Path(os.environ.get('SQLITE', '/usr/include')) / 'sqlite3.h', out / 'made')
(out / 'made/version.h').write_text((mullion / 'version.h.in').read_text().replace('@VCS_TAG@', version))
lines.append(f'build {out}/made/version.h: phony')
(out / 'build.ninja').write_text('\n'.join(lines) + '\n')
