#!/usr/bin/env python3
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
#
# metal-headers.py METAL_CPP OUTPUT: writes Objective-C declarations of Metal, MetalFX and CAMetalLayer into OUTPUT, made
# from metal-cpp (Apple's C++ headers of them, Apache 2.0): its inline functions name each method's selector and types.
import re, sys
from pathlib import Path

root, out = Path(sys.argv[1]), Path(sys.argv[2])
frameworks = {'Metal': 'Metal', 'MetalFX': 'MetalFX', 'QuartzCore': 'QuartzCore'}
prefixes = {'MTL': 'MTL', 'MTL4': 'MTL4', 'MTLFX': 'MTLFX', 'MTL4FX': 'MTL4FX', 'CA': 'CA', 'NS': 'NS', 'CG': 'CG'}

def read(path):
    text = path.read_text().replace('std::uint64_t', 'uint64_t').replace('std::uint32_t', 'uint32_t')
    text = re.sub(r'//[^\n]*', '', text)
    return re.sub(r'/\*.*?\*/', '', text, flags=re.S)

sources = {name: {p: re.sub(r'(?m)^    ', '', read(p)) if name == 'MetalFX' else read(p) for p in sorted((root / name).glob('*.hpp'))} for name in frameworks}
bridges = '\n'.join(read(p) for name in ('Metal', 'MetalFX', 'QuartzCore', 'Foundation') for p in (root / name).glob('*.hpp')
                    if 'Bridge' in p.name or 'Private' in p.name or name in ('MetalFX', 'QuartzCore'))
selectors = dict(re.findall(r'_DEF_SEL\(\s*(\w+)\s*,\s*"([^"]+)"\s*\)', bridges))

# classes: (namespace, name) -> [base, is a class and no protocol]
classes, order = {}, []
functions = []
for name, files in sources.items():
    for path, text in files.items():
        for block in re.finditer(r'^namespace (\w+)\s*\{(.*?)^\}$', text, flags=re.S | re.M):
            space = block[1]
            for m in re.finditer(r'^class (\w+)\s*:\s*public\s+([^{]+)\{(.*?)\};', block[2], flags=re.S | re.M):
                inner = re.search(r'<(.*)>', m[2])
                bases = [b.strip() for b in inner[1].split(',')] if inner else [m[2].strip()]
                base = bases[1] if len(bases) > 1 else (None if inner else bases[0])
                if base and '::' not in base: base = f'{space}::{base}'
                classes[space, m[1]] = [base, bool(re.search(r'\balloc\(\)|static', m[3])), name]
                order.append((space, m[1]))
allocated = set(re.findall(r'_PRIVATE_CLS\(\s*(\w+)\s*\)', '\n'.join(t for f in sources.values() for t in f.values())))
for (space, name), entry in classes.items():
    entry[1] = prefixes[space] + name in allocated
known = {'NS': {'String': 1, 'Error': 1, 'Array': 1, 'Dictionary': 1, 'Data': 1, 'URL': 1, 'Bundle': 1, 'Set': 1, 'Number': 1, 'Value': 1, 'Object': 1, 'Date': 1, 'Enumerator': 1, 'ProcessInfo': 1}}
aliases = {}

def kind(space, name):
    if (space, name) in classes: return 'class' if classes[space, name][1] else 'protocol'
    if name in known.get(space, {}): return 'class'
    return None

def spell(space, word):
    """a C++ type name as Objective-C's"""
    given = re.match(r'(?:(\w+)::)?(\w+)$', word)
    if not given: raise ValueError(word)
    own, name = given[1] or space, given[2]
    if not given[1] and name in ('void', 'bool', 'float', 'double', 'int', 'char', 'unsigned', 'uint32_t', 'uint64_t', 'uint8_t', 'uint16_t', 'int32_t', 'int64_t', 'size_t', 'kern_return_t', 'task_id_token_t', 'CFTimeInterval', 'CGSize', 'CGFloat', 'CGColorSpaceRef', 'IOSurfaceRef', 'dispatch_queue_t', 'dispatch_data_t', 'id', 'simd_float4x4', 'std', 'Class', 'mach_port_t', 'CGRect'):
        return ('BOOL' if name == 'bool' else name), None
    if own == 'CA' and (space, name) in classes and not given[1]: own = space
    if not given[1] and kind(own, name) is None and kind('MTL', name) and own != 'NS': own = 'MTL'
    if not given[1] and (own, name) in named: pass
    elif not given[1] and ('MTL', name) in named: own = 'MTL'
    if own == 'CG': return 'CG' + name, None
    if own == 'std': return name, None
    if own == 'simd': return 'simd_' + name, None
    if own == 'NS' and name == 'Integer': return 'NSInteger', None
    return prefixes[own] + name, kind(own, name)

def convert(space, text, name=''):
    """a declaration's type and name"""
    text = text.strip()
    text = re.sub(r'\bclass\s+', '', text)
    text = re.sub(r'\bstruct\s+', '', text)
    block = re.match(r'(.*?)\(\s*\^\s*(\w*)\s*\)\s*\((.*)\)$', text, flags=re.S)
    if block:
        arguments = split(block[3])
        inner = ', '.join(' '.join(convert(space, a)).strip() for a in arguments) or 'void'
        return convert(space, block[1])[0] + f' (^)({inner})', block[2] or name
    array = re.search(r'\[\s*\w*\s*\]$', text)
    if array: text = text[:array.start()].strip()
    m = re.match(r'(const\s+)?((?:\w+::)?\w+)((?:\s*(?:const|\*|&))*)\s*(\w+)?$', re.sub(r'\bunsigned long long\b', 'uint64_t', text))
    if not m: raise ValueError(text)
    base, is_object = spell(space, m[2])
    tail = m[3].replace('&', '')
    if is_object:
        stars = tail.count('*')
        if is_object == 'protocol':
            result = f'id<{base}>'
            stars -= 1
            if array or (stars and m[1]): result = 'const ' + result if array or stars else result
        else:
            result = base
            if stars > 1 and m[1] and base != 'NSError': result = base + ' *const'; stars -= 1
        if array: stars += 1
        result += ' ' + '*' * stars if stars > 0 else ''
        if array and is_object == 'class': result = f'{base} *const *'
    else:
        result = (m[1] or '') + base + tail + (' *' if array else '')
    return ' '.join(result.split()), m[4] or name

def split(text):
    parts, depth, now = [], 0, ''
    for c in text:
        if c in '(<[{': depth += 1
        if c in ')>]}': depth -= 1
        if c == ',' and not depth: parts.append(now); now = ''
        else: now += c
    if now.strip(): parts.append(now)
    return parts

named = set()
declarations = {name: [] for name in frameworks}
for name, files in sources.items():
    for path, text in files.items():
        for block in re.finditer(r'^namespace (\w+)\s*\{(.*?)^\}$', text, flags=re.S | re.M):
            for m in re.finditer(r'_(?:MTL|MTLFX|CA|NS)_(?:ENUM|OPTIONS)\([^,]+,\s*(\w+)\s*\)|^using (\w+)\s*=|^struct (\w+)|^typedef [^;]*?(\w+);|^typedef [^;]*?\^(\w+)\)', block[2], flags=re.M):
                named.add((block[1], next(g for g in m.groups() if g)))
troubles = []
later = {name: [] for name in frameworks}
for name, files in sources.items():
    for path, text in files.items():
        if path.name == 'MTLAccelerationStructureTypes.hpp': continue
        for block in re.finditer(r'^namespace (\w+)\s*\{(.*?)^\}$', text, flags=re.S | re.M):
            space, body = block[1], block[2]
            prefix = prefixes[space]
            for m in re.finditer(r'_(?:MTL|MTLFX|CA|NS)_(ENUM|OPTIONS)\(([^,]+),\s*(\w+)\s*\)\s*\{(.*?)\}', body, flags=re.S):
                values = re.sub(r'(?m)(^\s*|\|\s*|=\s*)([A-Z]\w*)', lambda v: v[1] + prefix + v[2], m[4])
                values = re.sub(r'(\w+)::', '', values).replace('MTLUIntegerMax', 'NSUIntegerMax').replace(' UIntegerMax', ' NSUIntegerMax')
                declarations[name].append(f'typedef NS_{m[1]}({spell(space, m[2].strip())[0]}, {prefix}{m[3]}) {{{values}}};')
            for m in re.finditer(r'^struct (\w+)\s*\{(.*?)^\}([^;]*);', body, flags=re.S | re.M):
                fields = []
                for field in m[2].split(';'):
                    field = field.strip()
                    if not field or '(' in field and '^' not in field or field.startswith(('static', 'using')): continue
                    try:
                        size = re.search(r'\[(\w+)\]$', field)
                        t, n = convert(space, re.sub(r'\[\w+\]$', '', field))
                        fields.append(f'    {t} {n}{size[0] if size else ""};')
                    except (ValueError, KeyError) as e: troubles.append((path.name, field))
                packed = ' __attribute__((packed))' if 'PACKED' in m[3] else ''
                declarations[name].append(f'typedef struct {{\n' + '\n'.join(fields) + f'\n}}{packed} {prefix}{m[1]};')
            for m in re.finditer(r'^using (\w+)\s*=\s*([^;]+);', body, flags=re.S | re.M):
                if 'std::' in m[2]: continue
                try: t, _ = convert(space, m[2])
                except (ValueError, KeyError): troubles.append((path.name, m[0])); continue
                if '(^)' in t: later[name].append('typedef ' + t.replace('(^)', f'(^{prefix}{m[1]})') + ';')
                elif t != prefix + m[1]: declarations[name].append(f'typedef {t} {prefix}{m[1]};')
            for m in re.finditer(r'^typedef\s+([^;]+);', body, flags=re.S | re.M):
                try: t, n = convert(space, m[1])
                except (ValueError, KeyError): troubles.append((path.name, m[0])); continue
                if '(^)' in t: later[name].append('typedef ' + t.replace('(^)', f'(^{prefix}{n})') + ';')
                elif t != prefix + n: declarations[name].append(f'typedef {t} {prefix}{n};')
            for m in re.finditer(r'_(?:MTL|MTLFX|CA|NS)_CONST\(([^,]+),\s*(\w+)\)', body):
                later[name].append(f'extern {spell(space, m[1].strip())[0]} const {prefix}{m[2]};')
# the methods
methods = {}
for name, files in sources.items():
    for path, text in files.items():
        for m in re.finditer(r'^_(?:MTL|MTLFX|CA)_INLINE\s+([^\n{]*?)\b(\w+)::(\w+)::(\w+)\(([^{]*?)\)\s*(?:const)?\s*\{(.*?)^\}$', text, flags=re.S | re.M):
            space, owner, body = m[2], m[3], m[6]
            if (space, owner) not in classes: continue
            call = re.search(r'sendMessage(?:Safe)?<.*?>\(\s*(\w+)[^,]*,\s*_\w+_PRIVATE_SEL\(\s*(\w+)\s*\)', body, flags=re.S)
            if not call: continue
            selector = selectors.get(call[2])
            if not selector: troubles.append((path.name, call[2])); continue
            static = call[1] != 'this'
            parts = selector.split(':')
            arguments = split(m[5])
            if any('std::' in a for a in arguments): continue
            if len(parts) - 1 != len(arguments): troubles.append((path.name, selector, m[5])); continue
            try:
                returned = convert(space, m[1])[0]
                if selector.startswith('init') and returned.endswith('*'): returned = 'instancetype'
                if arguments: given = ' '.join(f'{p}:({t}){n or "a%d" % i}' for i, (p, (t, n)) in enumerate(zip(parts, [convert(space, a) for a in arguments])))
                else: given = selector
            except (ValueError, KeyError) as e: troubles.append((path.name, selector, str(e))); continue
            methods.setdefault((space, owner), {})[('+' if static else '-') + selector] = f'{"+" if static else "-"} ({returned}){given};'
# What metal-cpp has not, or has by a setter with a name that is not the property's.
more = {('MTL', 'Device'): ['- (NSUInteger)supportsPlacementSparse;'],
        ('MTL', 'LogContainer'): ['- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)state objects:(id *)buffer count:(NSUInteger)count;'],
        ('MTLFX', 'FrameInterpolatorBase'): ['@property (retain, setter=setUITexture:) id<MTLTexture> uiTexture;', '@property (getter=isUITextureComposited, setter=setIsUITextureComposited:) BOOL uiTextureComposited;'],
        ('MTLFX', 'FrameInterpolatorDescriptor'): ['- (void)setUiTextureFormat:(MTLPixelFormat)format;']}
for c, lines in more.items(): methods.setdefault(c, {}).update({f'more {i}': line for i, line in enumerate(lines)})
def base_of(space, name):
    base = classes[space, name][0]
    if not base: return None
    own, n = base.split('::')
    return (own, n) if (own, n) in classes else None
# These have C++ in them: written by hand.
declarations['Metal'].insert(0, '''typedef struct { float x, y, z; } MTLPackedFloat3;
typedef struct { float x, y, z, w; } MTLPackedFloatQuaternion;
typedef struct { MTLPackedFloat3 columns[4]; } MTLPackedFloat4x3;
typedef struct { MTLPackedFloat3 min, max; } MTLAxisAlignedBoundingBox;
typedef struct { MTLPackedFloat3 scale, shear, pivot; MTLPackedFloatQuaternion rotation; MTLPackedFloat3 translation; } MTLComponentTransform;''')
declarations['Metal'].insert(0, 'typedef uint64_t MTLGPUAddress;\ntypedef struct { MTLGPUAddress bufferAddress; uint64_t length; } MTL4BufferRange;')
helpers = '''#define MTLCounterDontSample ((NSUInteger)-1)
static inline MTL4BufferRange MTL4BufferRangeMake(MTLGPUAddress address, uint64_t length) { return (MTL4BufferRange){ address, length }; }
static inline MTLOrigin MTLOriginMake(NSUInteger x, NSUInteger y, NSUInteger z) { return (MTLOrigin){ x, y, z }; }
static inline MTLSize MTLSizeMake(NSUInteger width, NSUInteger height, NSUInteger depth) { return (MTLSize){ width, height, depth }; }
static inline MTLRegion MTLRegionMake3D(NSUInteger x, NSUInteger y, NSUInteger z, NSUInteger width, NSUInteger height, NSUInteger depth) {
    return (MTLRegion){ { x, y, z }, { width, height, depth } };
}
static inline MTLRegion MTLRegionMake2D(NSUInteger x, NSUInteger y, NSUInteger width, NSUInteger height) { return MTLRegionMake3D(x, y, 0, width, height, 1); }
static inline MTLClearColor MTLClearColorMake(double red, double green, double blue, double alpha) { return (MTLClearColor){ red, green, blue, alpha }; }
static inline MTLSamplePosition MTLSamplePositionMake(float x, float y) { return (MTLSamplePosition){ x, y }; }
static inline MTLTextureSwizzleChannels MTLTextureSwizzleChannelsMake(MTLTextureSwizzle r, MTLTextureSwizzle g, MTLTextureSwizzle b, MTLTextureSwizzle a) {
    return (MTLTextureSwizzleChannels){ r, g, b, a };
}
extern NSErrorDomain const MTL4CommandQueueErrorDomain;
extern NSErrorDomain const MTLLibraryErrorDomain;
'''
def sort(given):
    """enumerations first, and each structure after those it has in it"""
    names = {re.search(r'(?:NS_\w+\([^,]+,\s*(\w+)\)|(\w+);$)', d.split('{')[0] if d.startswith('typedef NS_') else d): d for d in given}
    names = {next(g for g in m.groups() if g): d for m, d in names.items() if m}
    left, result = dict(names), [d for d in given if d not in names.values()]
    while left:
        ready = [n for n, d in left.items() if not any(w in left and w != n for w in re.findall(r'\w+', d))] or list(left)
        ready.sort(key=lambda n: not left[n].startswith('typedef NS_'))
        result += [left.pop(n) for n in ready]
    return result
head = '''// Made by metal-headers.py from metal-cpp, which is:
// Copyright 2020-2025 Apple Inc.
// Licensed under the Apache License, Version 2.0: http://www.apache.org/licenses/LICENSE-2.0
// Changed: its C++ classes are written as Objective-C's declarations of the same methods.
#pragma once
'''
needs = {'Metal': '#import <Foundation/Foundation.h>\n#include <CoreFoundation/CoreFoundation.h>\n#include <CoreGraphics/CoreGraphics.h>\n#include <IOSurface/IOSurfaceRef.h>\n#include <dispatch/dispatch.h>\n#include <mach/mach.h>\n',
         'MetalFX': '#import <Metal/Metal.h>\n#include <simd/simd.h>\n', 'QuartzCore': '#import <Metal/Metal.h>\n#import <QuartzCore/CALayer.h>\n'}
for name in frameworks:
    lines = [head, needs[name]]
    mine = [c for c in dict.fromkeys(order) if classes[c][2] == name]
    lines += [f'@{"class" if classes[c][1] else "protocol"} {prefixes[c[0]]}{c[1]};' for c in mine]
    lines += sort(declarations[name]) + later[name]
    done = set()
    def write(c):
        if c in done or c not in classes or classes[c][2] != name: return
        done.add(c)
        base = base_of(*c)
        if base: write(base)
        own = prefixes[c[0]] + c[1]
        above = prefixes[base[0]] + base[1] if base else None
        if own == 'CAMetalLayer': above = 'CALayer'
        if classes[c][1] and base and not classes[base][1]: lines.append(f'@interface {own} : NSObject <{above}>')
        elif classes[c][1]: lines.append(f'@interface {own} : {above or "NSObject"}' + ('' if base else ' <NSCopying>'))
        else: lines.append(f'@protocol {own} <{above or "NSObject"}>')
        have = methods.get(c, {})
        for selector in list(have):
            m = re.match(r'-is([A-Z]\w*)$', selector)
            if m and m[1] != 'Equal':
                setter = f'-set{m[1]}:'
                lines.append(f'@property ({"" if setter in have else "readonly, "}getter=is{m[1]}) BOOL {m[1][0].lower() + m[1][1:]};')
                have.pop(selector), have.pop(setter, None)
        lines.extend(have.values())
        lines.append('@end')
    for c in mine: write(c)
    if name == 'Metal': lines += [helpers, '__BEGIN_DECLS', 'extern id<MTLDevice> MTLCreateSystemDefaultDevice(void);', 'NSArray<id<MTLDevice>> *mast_metal_devices(void);', 'id<MTLDevice> mast_metal_device(void);', '#ifndef MAST_MAC', '#define MTLCreateSystemDefaultDevice mast_metal_device', '#define MTLCopyAllDevices mast_metal_devices', '#endif', '__END_DECLS']
    (out / name).mkdir(parents=True, exist_ok=True)
    (out / name / f'{"CAMetalLayer" if name == "QuartzCore" else name}.h').write_text('\n'.join(lines) + '\n')
for t in troubles: print('not declared:', *t, file=sys.stderr)
print(len(classes), 'classes,', sum(map(len, methods.values())), 'methods')
