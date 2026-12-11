#!/usr/bin/env python3
"""Compile/run the actual SDIO client with host API plumbing and actual HIF model.

This verifies client control flow and packet/error handling, not Linux SDIO
enumeration, QEMU MMIO, ARM execution, firmware execution or a radio link.
"""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MODEL = HERE.parent / "overlay/hw/arm"


def main():
    with tempfile.TemporaryDirectory(prefix="pd10-sdio-client-unit-") as temp:
        binary = Path(temp) / "sdio-client-unit"
        command = ["cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                   "-I" + str(HERE / "test-support"),
                   "-I" + str(ROOT / "current/payload/module"), "-I" + str(MODEL),
                   str(HERE / "sdio-client-host.c"), str(MODEL / "pd10-mt6620.c"),
                   "-o", str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True, timeout=30)
    print("PASS: native client/model unit checks only; actual guest boot remains required.")


if __name__ == "__main__":
    main()
