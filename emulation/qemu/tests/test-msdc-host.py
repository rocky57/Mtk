#!/usr/bin/env python3
"""Compile real MSDC C + host adapters; not a full QEMU compile or guest boot."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent / "overlay/hw/arm/pd10-msdc.c"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sanitize", action="store_true")
    ap.add_argument("--sdio", action="store_true", help="Test the MSDC + MT6620 PIO integration")
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="pd10-msdc-host-") as temp:
        root = Path(temp)
        # Only header plumbing is adapted. All register/card functions come
        # from the real overlay, included by msdc-model-host.c.
        for name in re.findall(r'^#include "([^"]+)"', SOURCE.read_text(), re.M):
            if name == "pd10-mt6620.h":
                continue  # The real model header is resolved beside MSDC.
            header = root / name
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_text('#include "msdc-test-shim.h"\n')
        binary = root / "msdc-host"
        flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                        "-Wno-unused-parameter", *flags, "-I", str(root), "-I", str(HERE),
                        str(HERE / ("sdio-model-host.c" if args.sdio else "msdc-model-host.c")),
                        str(SOURCE.with_name("pd10-mt6620.c")), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=60)


if __name__ == "__main__":
    main()
