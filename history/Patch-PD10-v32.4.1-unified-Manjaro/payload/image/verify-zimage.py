#!/usr/bin/env python3
"""Verify the actual final 5.19 ARM zImage, not just its build inputs."""
import lzma, struct, sys
from pathlib import Path

def verify(k, archive=None):
    boot=k/'arch/arm/boot'
    cpio=(archive if archive is not None else k/'usr/initramfs_data.cpio').read_bytes()
    inc=(k/'usr/initramfs_inc_data').read_bytes()
    image=(boot/'Image').read_bytes()
    piggy=(boot/'compressed/piggy_data').read_bytes()
    zimage=(boot/'zImage').read_bytes()
    if not cpio.startswith(b'070701') or cpio!=inc or cpio not in image:
        raise ValueError('Raw initramfs not embedded byte-for-byte in ARM Image')
    if len(piggy)<10 or piggy[:6]!=b'\xfd7zXZ\x00' or struct.unpack('<I',piggy[-4:])[0]!=len(image):
        raise ValueError('Invalid Linux 5.19 ARM XZ payload or size trailer')
    if lzma.decompress(piggy[:-4],format=lzma.FORMAT_XZ)!=image or piggy not in zimage:
        raise ValueError('Final zImage does not contain the verified compressed ARM Image')
    return len(cpio),len(image),len(zimage)

if __name__=='__main__':
    c,i,z=verify(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv)>2 else None)
    print(f'PASS: exact raw CPIO in ARM Image, XZ payload roundtrip and zImage embedding; cpio={c} raw-Image={i} zImage={z} bytes')
