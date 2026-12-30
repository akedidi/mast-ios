#!/usr/bin/env python3
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# shaders.py source SHADER.metal OUTPUT.h: a Metal shader with what it includes, as text that Metal compiles on the device
# (Apple's compiler of Metal libraries is part of Xcode, which a build on Linux has not).
# shaders.py air SHADER.metal OUTPUT.h: a library of helper functions as LLVM bitcode with the names and types of AIR,
# which Mullion's converter links into the shaders it makes: made by clang, with air/metal_stdlib for Metal's own.
import os, re, subprocess, sys, tempfile
from pathlib import Path

mode, shader, output = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
here = Path(__file__).resolve().parent
tools = os.environ.get('LLVM', '/usr/lib/llvm-18/bin')

def write(name, data):
    text = f'unsigned char {name}[] = {{\n'
    text += '\n'.join('  ' + ', '.join(map(str, data[i:i + 24])) + ',' for i in range(0, len(data), 24))
    output.write_text(text + f'\n}};\nunsigned int {name}_len = {len(data)};\n')

if mode == 'source':
    seen = set()
    def flat(path):
        if path in seen: return ''
        seen.add(path)
        text = path.read_text().replace('#pragma once', '')
        return re.sub(r'(?m)^\s*#include "([^"]+)"', lambda m: flat((path.parent / m[1]).resolve()), text)
    write(shader.stem, flat(shader.resolve()).encode('ascii', 'replace'))
    sys.exit()

if os.environ.get('IOS_SDK'):
    # With Xcode, use Apple's compiler for the same helper bitcode as the Mac's
    # build, targeting iOS. The portable LLVM conversion below is for no SDK.
    with tempfile.TemporaryDirectory() as temporary:
        air = Path(temporary) / (shader.stem + '.air')
        subprocess.run(['xcrun', '--sdk', 'iphoneos', 'metal', '-std=metal3.1', '--target=air64-apple-ios17.4', '-c', str(shader), '-o', str(air)], check=True)
        write(shader.stem, air.read_bytes())
    sys.exit()

# a target with address spaces like AIR's, whose IR differs from AIR's only in its header and its calling convention
layout = ('e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64'
          '-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32')
# The tessellator's functions work on pointers to Metal's object data, device memory and meshes, and copy structures from
# there, which C++ has no way to do in other address spaces. So they are compiled with one address space, and the pointers
# of the finished code get theirs here, from those of the functions that Mullion's converter calls (this gives each one's
# parameters) and of the values they come from.
SPACES = {'thread': '', 'object': ' addrspace(6)', 'device': ' addrspace(1)', 'group': ' addrspace(3)', 'mesh': ' addrspace(7)'}
KEPT = ('group', 'group', 'group') # what is kept of the vertices for the primitives: cull distances, layers, viewports
TESSELLATION = {
    **{f'write_patch.{d}': ('object', 'device') for d in ('quad', 'triangle', 'isoline')},
    **{f'generate_workload.{d}': ('thread', 'object') for d in ('quad', 'triangle', 'isoline')},
    'get_domain_patch_index': ('object',), 'get_domain_location': ('object',),
    'get_domain_primitive_location': ('object',), 'get_domain_piece_location': ('object',),
    'domain_generate_piece': ('object', 'mesh', *KEPT),
    **{f'domain_generate_primitives.{p}': ('object', 'mesh', *KEPT) for p in ('triangle', 'triangle_ccw', 'line', 'point')},
    'take_part': ('object', 'device', 'thread'), 'get_part_point': ('thread', 'device'),
    'domain_generate_part': ('thread', 'mesh', 'device', *KEPT),
}

def tessellation(shader, ir, flags):
    text = shader.read_text()
    text = re.sub(r'(\bmesh|\(mesh\)\s*)\.set_', r'\1->set_', text)
    # Its two constants as what they are, so that no memory of a third kind is copied from.
    text = re.sub(r'constexpr constant (tess_edge|tess_frame) (no_\w+) = (\{.*\});', r'#define \2 \1\3', text)
    text = re.sub(r'\b(short3|uint2) (\w+)\((0(?:, 0)+)\)', r'\1 \2 = \1(\3)', text)
    subprocess.run([f'{tools}/clang++', *flags, '-DONE_SPACE', '-Xclang', '-disable-llvm-passes', '-S', '-emit-llvm', '-o', ir, '-I', shader.parent, '-'], input=text, text=True, check=True)
    text = ir.read_text()
    # A location is given back as it is, as Metal's compiler has it, and not through memory of the caller's.
    wrappers = ''
    def direct(m):
        nonlocal wrappers
        parameters = [x.strip().split()[0] if not x.strip().startswith('<') else x.strip()[:x.strip().index('>') + 1] for x in split(m[3])]
        names = ', '.join(f'{t} %{i}' for i, t in enumerate(parameters))
        wrappers += (f'define %struct.domain_location @{m[2]}({names}) {{\n  %r = alloca %struct.domain_location, align 8\n'
                     f'  call spir_func void @through.{m[2]}(ptr sret(%struct.domain_location) align 8 %r, {names})\n'
                     f'  %v = load %struct.domain_location, ptr %r, align 8\n  ret %struct.domain_location %v\n}}\n')
        return f'define internal spir_func void @through.{m[2]}({m[1]}, {m[3]})'
    text, n = re.subn(r'(?m)^define [^@\n]*void @(?=mullion)', 'define void @', text)
    text = re.sub(r'(?m)^define void @(mullion\.get_[\w.]+)\((ptr [^,]*sret[^,]*), (.*?)\)(?= )', lambda m: direct([0, m[2], m[1], m[3]]), text)
    text = re.sub(r'@(mullion\.get_\w+)(?=\(ptr [^,]*sret)', r'@through.\1', text).replace('@through.through.', '@through.')
    # Only what Mullion calls is left, with all else inside it.
    text = re.sub(r'(?m)^define (?!internal)([^@\n]*)@(?!mullion)', lambda m: 'define internal ' + re.sub(r'\b(linkonce_odr|weak_odr|dso_local) ', '', m[1]) + '@', text)
    text = re.sub(r' comdat\b|^\$.*comdat any\n', '', text, flags=re.M)
    text = re.sub(r'\b(noinline|optnone) ', '', text)
    ir.write_text(text + wrappers)
    subprocess.run([f'{tools}/opt', '-passes=default<O2>', '-inline-threshold=1000000', '-vectorize-loops=false', '-vectorize-slp=false', '-S', '-o', ir, ir], check=True)
    ir.write_text(spaced(ir.read_text()))

def split(parameters):
    parts, depth, at = [], 0, 0
    for i, c in enumerate(parameters):
        depth += (c in '(<{[') - (c in ')>}]')
        if c == ',' and not depth: parts.append(parameters[at:i]); at = i + 1
    return parts + [parameters[at:]]

def spaced(text):
    """The pointers of each function with their address spaces."""
    out, declared = [], {}
    if re.search(r'(?m)^@', text): sys.exit('shaders.py: the tessellator has constants in memory, which nothing here gives a space')
    for part in re.split(r'(?m)(^define .*?^}\n)', text, flags=re.S | re.M):
        if not part.startswith('define'):
            out.append(part)
            continue
        head = re.match(r'define [^@\n]*@([\w.]+)\((.*?)\)[^()\n]*\{\n', part)
        if not head: sys.exit(f'shaders.py: this function is not understood: {part[:200]}')
        name = head[1].removeprefix('mullion.')
        if not head[1].startswith('mullion.') or name not in TESSELLATION: sys.exit(f'shaders.py: {head[1]} is not one that Mullion calls')
        pointers = [re.search(r'(%[\w.]+)$', p.strip())[1] for p in split(head[2]) if p.strip().startswith('ptr')]
        if len(pointers) != len(TESSELLATION[name]): sys.exit(f'shaders.py: {name} has other pointers')
        space = {p: SPACES[s] for p, s in zip(pointers, TESSELLATION[name])}
        # A value's is that of what it comes from. Loops give values that are named before them, so until nothing is new.
        while True:
            before = len(space)
            for m in re.finditer(r'(?m)^  (%[\w.]+) = (getelementptr|phi ptr|select|alloca)\b(.*)$', part):
                if m[1] in space or m[2] == 'select' and ', ptr ' not in m[3]: continue
                if m[2] == 'alloca': space[m[1]] = ''; continue
                used = [v for v in re.findall(r'[%@][\w.$]+', m[3]) if v in space and v != m[1]]
                if used: space[m[1]] = space[used[0]]
            if len(space) == before: break
        def result(m):
            return f'  {m[1]} = phi ptr{space[m[1]]}' if m[1] in space else m[0]
        part = re.sub(r'(?m)^  (%[\w.]+) = phi ptr\b', result, part)
        part = re.sub(r'\bptr ((?:(?:nocapture|readonly|writeonly|readnone|noundef|align \d+|nonnull|noalias|captures\([^)]*\)|dereferenceable\(\d+\)|nofree) )*)([%@][\w.$]+)',
                      lambda m: f'ptr{space[m[2]]} {m[1]}{m[2]}', part)
        # Null has the space of what stands beside it.
        def null(line):
            if not re.search(r'\bptr null\b', line): return line
            beside = re.findall(r'ptr( addrspace\(\d+\))? [^,\s]*[%@]', line)
            if not beside: sys.exit(f'shaders.py: whose null is it: {line}')
            return re.sub(r'\bptr null\b', f'ptr{beside[0]} null', line)
        part = '\n'.join(null(line) for line in part.split('\n'))
        part = re.sub(r'\bicmp (\w+) ptr (%[\w.]+)', lambda m: f'icmp {m[1]} ptr{space[m[2]]} {m[2]}', part)
        # Memory's own functions have the spaces in their names.
        def memory(m):
            spaces = re.findall(r'ptr(?: addrspace\((\d+)\))?', m[4])
            own = ''.join(f'.p{s or 0}' for s in spaces)
            whole = f'@llvm.{m[1]}{own}{m[3]}'
            types = [re.match(r'(ptr(?: addrspace\(\d+\))?|<[^>]*>|\w+)', a.strip())[1] for a in split(m[4])]
            declared[whole] = f'declare void {whole}({", ".join(t + (" immarg" if i == len(types) - 1 else "") for i, t in enumerate(types))})\n'
            return f'{whole}({m[4]})'
        part = re.sub(r'@llvm\.(memcpy|memset|memmove|lifetime\.start|lifetime\.end)((?:\.p\d+)+)(\.i\d+)?\((.*?)\)(?=(?: #\d+)?(?:, ![\w.]+ !\d+)*$)', memory, part, flags=re.M)
        out.append(part)
    text = ''.join(out)
    text = re.sub(r'(?m)^declare .*@llvm\.(memcpy|memset|memmove|lifetime).*\n', '', text) + ''.join(d for n, d in declared.items() if 'lifetime' not in n)
    text = re.sub(r'(?m)^.*call void @llvm\.lifetime.*\n', '', text)
    text = re.sub(r'(@air\.set_\w+_mesh(?:\.i32)?\()ptr\b(?! addrspace)', r'\1ptr addrspace(7)', text)
    text = re.sub(r', ![\w.]+ !\d+', '', text)
    text = re.sub(r' (?:noundef|zeroext|signext|nofpclass\([^)]*\))(?=[ ,)])', '', text).replace('declare zeroext ', 'declare ')
    # A SIMD group's threads come to these together: they stay where they are.
    return re.sub(r'(?m)^(declare .*@air\.simd.*\)).*$', r'\1 convergent nounwind willreturn', text)

with tempfile.TemporaryDirectory() as folder:
    ir = Path(folder) / 'a.ll'
    flags = ['-target', 'spir64-unknown-unknown', '-x', 'c++', '-std=c++17', '-O2', '-fno-exceptions', '-fno-rtti', '-ffast-math',
             '-fno-vectorize', '-fno-slp-vectorize', '-fno-discard-value-names', '-Wno-everything', '-nostdinc', '-I', here / 'air', '-include', 'metal_stdlib']
    if shader.stem == 'air_tessellation': tessellation(shader, ir, flags)
    else: subprocess.run([f'{tools}/clang++', *flags, '-S', '-emit-llvm', '-o', ir, shader], check=True)
    text = ir.read_text()
    text = re.sub(r'(?m)^target (datalayout|triple).*\n|^attributes #.*\n|^!.*\n|^source_filename.*\n', '', text)
    text = re.sub(r'\bspir_func ', '', text)
    text = re.sub(r' #\d+\b|, !tbaa !\d+|, !llvm\.loop !\d+|\bdso_local |\bnoundef |\bnofpclass\([^)]*\) ', '', text)
    text = re.sub(r' (?:local_)?unnamed_addr', '', text)
    text = f'source_filename = "{shader.name}"\ntarget datalayout = "{layout}"\ntarget triple = "air64-apple-macosx14.0.0"\n' + text
    ir.write_text(text)
    if '--print' in sys.argv: print(text, flush=True)
    code = subprocess.run([f'{tools}/llvm-as', '-o', '-', ir], check=True, capture_output=True).stdout
write(shader.stem, code)
