#!/usr/bin/env python3
"""Compile and run the actual GPT/SYSIRQ model C with a small host adapter.

This verifies model arithmetic and state transitions. It does not replace the
compiled QEMU qtest or the Linux guest boot gate.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="pd10-gpt-host-") as directory:
        binary = Path(directory) / "gpt-host"
        command = [
            args.cc, "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
            "-Wno-unused-parameter",
            "-I", str(HERE / "stubs/gpt"),
            str(HERE / "gpt-model-host.c"), "-o", str(binary),
        ]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)

if __name__ == "__main__":
    main()
