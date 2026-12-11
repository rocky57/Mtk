#!/usr/bin/env python3
"""Create new, synthetic USER-only card fixtures. Never open physical devices."""
import argparse
import json
import os
from pathlib import Path

HERE = Path(__file__).resolve().parent
VERSIONS = json.loads((HERE / "versions.json").read_text())
TEST_LBAS = (0, *range(7936, 7952))


def pattern(lba):
    return bytes((i + lba) & 255 for i in range(512))


def create_media(directory):
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    sizes = {"emmc-user.raw": VERSIONS["emmc_user_sectors"] * 512,
             "sd.raw": VERSIONS["sd_bytes"]}
    # Refuse the entire operation if any destination exists (including symlinks).
    for name in (*sizes, "media.json"):
        if os.path.lexists(directory / name):
            raise SystemExit(f"Destination already exists: {directory / name}")
    created = []
    try:
        for name, length in sizes.items():
            path = directory / name
            with path.open("xb") as f:
                created.append(path)
                f.truncate(length)
                for lba in TEST_LBAS:
                    f.seek(lba * 512)
                    f.write(pattern(lba))
                f.flush()
                os.fsync(f.fileno())
        manifest = directory / "media.json"
        with manifest.open("x") as f:
            created.append(manifest)
            json.dump({"synthetic": True, "layout": "USER-only; no boot/RPMB prefix",
                       "files": sizes, "pattern_lbas": TEST_LBAS,
                       "pattern": "byte[i] = (i + LBA) & 255; other sectors zero"},
                      f, indent=2)
            f.write("\n")
    except BaseException:
        for path in reversed(created):
            path.unlink(missing_ok=True)
        raise
    return {name: directory / name for name in sizes}


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("directory", type=Path)
    args = ap.parse_args()
    for name, path in create_media(args.directory).items():
        print(f"CREATED {name}: {path.stat().st_size} bytes, sparse, synthetic")
