#!/usr/bin/env python3
"""Extract the known MT6575 H.264 microcode from a local PD10 Android dump."""
import argparse
import hashlib
from pathlib import Path

FW_OFFSET = 0x371C8
FW_SIZE = 6864
FW_NAME = "pd10-mfv-h264.bin"
FW_SHA256 = "18d72cd9848301e6fe3f547953aad36a057870b1d82d610aeb47de899f295c39"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path, help="stock libh264dec_ca9_lib.so")
    parser.add_argument("destination", type=Path, help="output directory")
    args = parser.parse_args()
    with args.library.open("rb") as source:
        if source.read(20) != b"\x7fELF\x01\x01\x01\x00" + bytes(8) + b"\x03\x00\x28\x00":
            parser.error("expected a little-endian ARM ELF32 stock library")
        source.seek(FW_OFFSET)
        fw = source.read(FW_SIZE)
    if len(fw) != FW_SIZE or hashlib.sha256(fw).hexdigest() != FW_SHA256:
        parser.error("firmware symbol contents do not match the PD10 dump")
    out = args.destination / FW_NAME
    try:
        with out.open("xb") as target:
            target.write(fw)
    except FileExistsError:
        if out.read_bytes() != fw:
            parser.error(f"{out} exists with different contents")
    print(out)


if __name__ == "__main__":
    main()
