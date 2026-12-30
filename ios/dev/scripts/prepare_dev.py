#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Prepare pinned public inputs for local iOS development; never signs an app."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.request
from project_paths import ROOT, MAST


def run(*args):
    subprocess.run(list(map(str, args)), cwd=MAST, check=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive', type=Path, help='Existing official Mast 1.0.3 developer archive')
    p.add_argument('--download', action='store_true', help='Download that archive from the pinned official URL')
    p.add_argument('--mullion', action='store_true', help='Fetch pinned Mullion and apply the separate iOS patch')
    a = p.parse_args()
    sources = json.loads((ROOT / 'sources.json').read_text())
    spec = sources['developer_tables']
    archive = a.archive
    if a.download:
        if archive is not None:
            p.error('Choose --archive or --download')
        archive = ROOT / 'downloads/Mast-1.0.3-dev-arm64.tar.gz'
        archive.parent.mkdir(parents=True, exist_ok=True)
        if not archive.exists():
            temporary = archive.with_suffix('.partial')
            try:
                urllib.request.urlretrieve(spec['url'], temporary)
                temporary.replace(archive)
            finally:
                temporary.unlink(missing_ok=True)
    if archive is None:
        p.error('Pass --archive PATH or --download')
    digest = hashlib.sha256()
    with archive.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    if digest.hexdigest() != spec['sha256']:
        raise SystemExit('Developer archive checksum mismatch; nothing extracted')
    # Only these instruction/data tables are reused. No archived runtime is installed.
    with tarfile.open(archive) as package:
        for name in ['build/probe.txt', 'build/probe32.txt', 'build/tables.s']:
            entry = package.getmember(name)
            if not entry.isfile() or entry.size > 32 * 1024 * 1024:
                raise SystemExit('Unexpected archive entry: ' + name)
            dest = MAST / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            with package.extractfile(entry) as source, dest.open('wb') as target:
                shutil.copyfileobj(source, target)
    if a.mullion:
        run('bash', 'tools/engines.sh', 'fetch', 'mullion')
        engine = MAST / 'src/mullion'
        at = subprocess.check_output(['git', '-C', str(engine), 'rev-parse', 'HEAD'], text=True).strip()
        if at != sources['mullion']['commit']:
            raise SystemExit('Mullion is not at the pinned commit; no patch applied')
        patch = ROOT / 'patches/mullion-ios.patch'
        already = subprocess.run(['git', '-C', str(engine), 'apply', '--reverse', '--check', str(patch)], capture_output=True)
        if already.returncode != 0:
            run('git', '-C', engine, 'apply', '--check', patch)
            run('git', '-C', engine, 'apply', patch)
    print('Prepared pinned tables' + (' and Mullion iOS patch' if a.mullion else ''))


if __name__ == '__main__':
    main()
