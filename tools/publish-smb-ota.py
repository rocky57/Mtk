#!/usr/bin/env python3
"""Publish a verified PD10 Delta-OTA / Recovery bundle to a local SMB directory.

Generates pd10-ota-manifest.txt (PD10OTA 1) with exact byte sizes and SHA-256
digests, copies whitelisted artifacts atomically (.tmp -> rename) into the
target directory (e.g. /Volumes/Dane/PD10/OTA -> \\\\pliki\\Dane\\PD10\\OTA).
"""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import sys

ALLOWED_FILES = {
    'pd10-sgx-probe.ko': 1048576,
    'pd10-sgx-test': 524288,
    'pd10-vcodec-ctl': 524288,
    'pd10-mesa-smoke': 524288,
    'pd10-mesa-mini': 524288,
    'nano-home': 3145728,
    'nano-net': 2097152,
    'libdrm.so.2': 524288,
    'libglapi.so.0': 1048576,
    'libgbm.so.1': 524288,
    'libEGL.so.1': 1048576,
    'libGLESv2.so.2': 1048576,
    'sgx_dri.so': 16777216,
    'libpd10_sgx_winsys.so': 1048576,
}
RECOVERY_MAX = 6291456
BOOTIMG_MAX = 6291456
SQUASH_MAX = 134217728


def sha256_file(path: Path) -> tuple[int, str]:
    h = hashlib.sha256()
    total = 0
    with path.open('rb') as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
            total += len(chunk)
    return total, h.hexdigest()


def atomic_copy(src: Path, dst: Path) -> None:
    tmp = dst.with_name(f'.{dst.name}.tmp.{os.getpid()}')
    shutil.copyfile(src, tmp)
    os.replace(tmp, dst)


def main() -> int:
    ap = argparse.ArgumentParser(description='Publish PD10 SMB LAN OTA bundle')
    ap.add_argument('--dest', default='/Volumes/Dane/PD10/OTA',
                    help='Destination directory (default: /Volumes/Dane/PD10/OTA)')
    ap.add_argument('--build', required=True, help='Build tag, e.g. b255-abc1234')
    ap.add_argument('--runtime', default='v32.6', help='Runtime version token')
    ap.add_argument('--kernel', default='5.19.0-rc4-tabletos-nano-pd10-v29.2+',
                    help='Target uname -r for kernel modules')
    ap.add_argument('--file', action='append', default=[],
                    help='Artifact path (repeatable); basename must be whitelisted')
    ap.add_argument('--recovery', help='Optional recovery.img path (<= 6291456 B)')
    ap.add_argument('--bootimg', help='Optional boot.img (BOOTIMG) path (<= 6291456 B)')
    ap.add_argument('--system-squash', help='Optional system.squashfs path (<= 134217728 B)')
    args = ap.parse_args()

    dest = Path(args.dest)
    dest.mkdir(parents=True, exist_ok=True)

    lines = [
        'PD10OTA 1',
        f'BUILD={args.build}',
        f'RUNTIME={args.runtime}',
        f'KERNEL={args.kernel}',
    ]
    seen: set[str] = set()
    for raw in args.file:
        src = Path(raw)
        name = src.name
        if name not in ALLOWED_FILES:
            raise SystemExit(f'Refusing non-whitelisted OTA file: {name}')
        if name in seen:
            raise SystemExit(f'Duplicate OTA file: {name}')
        if not src.is_file():
            raise SystemExit(f'Missing file: {src}')
        size, digest = sha256_file(src)
        if size == 0 or size > ALLOWED_FILES[name]:
            raise SystemExit(f'Size out of bounds for {name}: {size}')
        if src.read_bytes()[:4] != b'\x7fELF':
            raise SystemExit(f'Not an ELF binary/library: {src}')
        atomic_copy(src, dest / name)
        lines.append(f'FILE {name} {size} {digest}')
        seen.add(name)

    if args.recovery:
        rec = Path(args.recovery)
        if not rec.is_file():
            raise SystemExit(f'Missing recovery image: {rec}')
        size, digest = sha256_file(rec)
        if size == 0 or size > RECOVERY_MAX:
            raise SystemExit(f'Recovery image exceeds 6 MiB limit: {size}')
        if rec.read_bytes()[:8] != b'ANDROID!':
            raise SystemExit(f'Invalid ANDROID! magic in {rec}')
        atomic_copy(rec, dest / 'recovery.img')
        lines.append(f'IMAGE recovery.img {size} {digest}')

    if args.bootimg:
        boot = Path(args.bootimg)
        if not boot.is_file():
            raise SystemExit(f'Missing bootimg: {boot}')
        size, digest = sha256_file(boot)
        if size == 0 or size > BOOTIMG_MAX:
            raise SystemExit(f'BOOTIMG exceeds 6 MiB limit: {size}')
        if boot.read_bytes()[:8] != b'ANDROID!':
            raise SystemExit(f'Invalid ANDROID! magic in {boot}')
        atomic_copy(boot, dest / 'boot.img')
        lines.append(f'IMAGE boot.img {size} {digest}')

    if args.system_squash:
        sq = Path(args.system_squash)
        if not sq.is_file():
            raise SystemExit(f'Missing system.squashfs: {sq}')
        size, digest = sha256_file(sq)
        if size == 0 or size > SQUASH_MAX:
            raise SystemExit(f'system.squashfs exceeds 128 MiB limit: {size}')
        if sq.read_bytes()[:4] != b'hsqs':
            raise SystemExit(f'Invalid SquashFS magic in {sq}')
        atomic_copy(sq, dest / 'system.squashfs')
        lines.append(f'IMAGE system.squashfs {size} {digest}')

    if len(lines) == 4:
        raise SystemExit('Nothing to publish (pass at least one --file or --recovery)')

    manifest = '\n'.join(lines) + '\n'
    mtmp = dest / f'.pd10-ota-manifest.txt.tmp.{os.getpid()}'
    mtmp.write_text(manifest, encoding='utf-8')
    os.replace(mtmp, dest / 'pd10-ota-manifest.txt')
    print(f'Published {len(lines) - 4} item(s) to {dest} (BUILD={args.build})')
    return 0


if __name__ == '__main__':
    sys.exit(main())
