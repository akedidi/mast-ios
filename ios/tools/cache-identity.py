#!/usr/bin/env python3
# Copyright 2026 MetalSharp
# SPDX-License-Identifier: AGPL-3.0-only
"""Namespace experimental iOS caches by their generated core and host sources."""
import hashlib
from pathlib import Path
import sys
out = Path(sys.argv[1])
hash = hashlib.sha256(b'mast-ios-translation-cache-v1\0arm64-ios17.4\0')
files = [out / 'cpu.o', out / 'runtime.a']
for folder in ('ios', 'host'):
    files.extend(p for p in Path(folder).rglob('*') if p.suffix in ('.c', '.h', '.m', '.s', '.py') and p.name != 'cache-identity.h')
for path in sorted(files):
    hash.update(str(path).encode() + b'\0' + path.read_bytes() + b'\0')
print('#define MAST_IOS_CACHE_IDENTITY "' + hash.hexdigest() + '"')
