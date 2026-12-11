#!/usr/bin/env python3
"""Compile/test the actual pure-C MT6620 model. No QEMU boot, firmware CPU or RF."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
MODEL = HERE.parent / "overlay/hw/arm/pd10-mt6620.c"
REPO = HERE.parents[2]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sanitize", action="store_true")
    args = ap.parse_args()
    # Independent golden CRCs: zlib uses neither C model nor firmware helper.
    # The harness serializes wire headers, then checks the production helper.
    data = bytes((i * 37 + 0x5a) & 255 for i in range(159280))
    crcs = [zlib.crc32(data[i:i + 2048]) for i in range(0, len(data), 2048)]
    with tempfile.TemporaryDirectory(prefix="pd10-mt6620-host-") as temp:
        root = Path(temp)
        (root / "mt6620-vectors.h").write_text(
            "static const uint32_t vector_crc[] = {\n" +
            ",\n".join(f"0x{v:08x}U" for v in crcs) + "\n};\n")
        binary = root / "mt6620-host"
        flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []
        command = [os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g",
                   "-Wall", "-Wextra", "-Werror", *flags,
                   "-I", str(root), "-I", str(MODEL.parent),
                   "-I", str(REPO / "current/payload/module"),
                   str(HERE / "mt6620-model-host.c"), str(MODEL), "-o", str(binary)]
        subprocess.run(command, check=True)
        env = dict(os.environ)
        if args.sanitize:
            # LeakSanitizer cannot run under the workspace tracer. The model
            # allocates no heap; ASAN and UBSAN remain enabled.
            env.setdefault("ASAN_OPTIONS", "detect_leaks=0")
        subprocess.run([str(binary)], env=env, check=True, timeout=60)


if __name__ == "__main__":
    main()
