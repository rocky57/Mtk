#!/usr/bin/env python3
"""Verify the existing PD10/MTK recovery header and the physical partition bound."""
import importlib.util, sys
from pathlib import Path

def verify(img, boot_format):
    p=Path(img)
    if not 0 < p.stat().st_size <= 6291456:
        raise ValueError('Recovery image exceeds physical 6 MiB partition or is empty')
    spec=importlib.util.spec_from_file_location('pd10_boot_format',boot_format)
    m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
    m.parse(p.read_bytes())
    print(f'PASS: exact legacy MTK KERNEL/RECOVERY headers, Android SHA1, size={p.stat().st_size}/6291456 bytes')
if __name__=='__main__':
    if len(sys.argv)!=3:raise SystemExit('Usage: verify-recovery.py IMAGE BOOT_FORMAT_PY')
    verify(*sys.argv[1:])
