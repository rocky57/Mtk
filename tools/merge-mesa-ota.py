#!/usr/bin/env python3
"""Merge verified Mesa or Nano Net OTA files into the current release manifest."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess

MANIFEST = 'pd10-ota-manifest.txt'
MESA_FILES = frozenset({'nano-home', 'sgx_dri.so'})
NET_FILES = frozenset({'nano-net'})


def entries(directory):
    lines = (directory / MANIFEST).read_text(encoding='ascii').splitlines()
    if len(lines) < 5 or lines[0] != 'PD10OTA 1':
        raise ValueError(f'Invalid PD10OTA header in {directory}')
    for key, line in zip(('BUILD', 'RUNTIME', 'KERNEL'), lines[1:4]):
        if not re.fullmatch(rf'{key}=[A-Za-z0-9._+\-]+', line):
            raise ValueError(f'Invalid {key} in {directory}')
    records = {}
    for line in lines[4:]:
        match = re.fullmatch(r'(?:FILE|IMAGE) ([A-Za-z0-9._+\-]+) ([1-9][0-9]*) ([0-9a-f]{64})', line)
        if not match or match[1] in records:
            raise ValueError(f'Invalid or repeated record in {directory}: {line}')
        records[match[1]] = line
    return lines[1:4], records


def check_file(path, record):
    _, name, size, digest = record.split()
    with path.open('rb') as binary:
        actual = hashlib.file_digest(binary, 'sha256').hexdigest()
    if name != path.name or path.stat().st_size != int(size) or actual != digest:
        raise ValueError(f'Asset differs from its manifest: {path}')


def elf_abi(path):
    env = dict(os.environ, LC_ALL='C')
    elf = subprocess.check_output(['readelf', '-h', '-d', '-V', str(path)], text=True, env=env)
    if not re.search(r'Machine:\s*ARM\s*\n', elf) or 'hard-float ABI' not in elf:
        raise ValueError(f'Expected ARM hard-float ELF: {path}')
    sonames = re.findall(r'\(SONAME\).*\[(.*?)\]', elf)
    libraries = set(re.findall(r'\(NEEDED\).*\[(.*?)\]', elf))
    needs = elf.partition('Version needs section')[2]
    versions = {}
    library = None
    for line in needs.splitlines():
        file_match = re.search(r'File:\s+(\S+)', line)
        name_match = re.search(r'Name:\s+(\S+)', line)
        if file_match:
            library = file_match[1]
        if name_match and library:
            versions.setdefault(library, set()).add(name_match[1])
    return sonames, libraries, versions


def merge(previous, update, output, files=MESA_FILES):
    old_header, old = entries(previous)
    new_header, new = entries(update)
    if old_header[1] != new_header[1]:
        raise ValueError('Runtime version differs from the rolling release')
    if set(new) != files or not files <= old.keys():
        expected = ", ".join(sorted(files))
        raise ValueError(f"Both manifests must declare {expected}, with only those files in the update")
    for name in sorted(files):
        for directory, records in ((previous, old), (update, new)):
            if not records[name].startswith('FILE '):
                raise ValueError(f'Expected a FILE entry for {name}')
            check_file(directory / name, records[name])
        old_soname, old_deps, old_versions = elf_abi(previous / name)
        soname, deps, versions = elf_abi(update / name)
        if name == 'nano-net' and (soname or deps):
            raise ValueError('nano-net must be a static executable')
        if name == 'sgx_dri.so' and (len(soname) != 1 or not soname[0].startswith('libgallium-')):
            raise ValueError('sgx_dri.so must contain Gallium itself')
        if soname != old_soname or not deps <= old_deps or any(
            not needed <= old_versions.get(lib, set()) for lib, needed in versions.items()
        ):
            raise ValueError(f'{name} requires a new library or symbol version. Use the full image workflow.')
    old.update(new)
    manifest = '\n'.join(['PD10OTA 1', new_header[0], *old_header[1:], *old.values(), ''])
    if len(manifest) > 8192:
        raise ValueError('Manifest exceeds the PD10 limit')
    output.write_text(manifest, encoding='ascii')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--net-only', action='store_true', help='Update only nano-net')
    parser.add_argument('previous', type=Path)
    parser.add_argument('update', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    try:
        merge(args.previous, args.update, args.output, NET_FILES if args.net_only else MESA_FILES)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'{error}\n')


if __name__ == '__main__':
    main()
