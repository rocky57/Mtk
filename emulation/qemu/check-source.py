#!/usr/bin/env python3
"""Offline source/package preflight. Does not report emulator boot success."""
import ast
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def main():
    for path in sorted(HERE.rglob("*.py")):
        ast.parse(path.read_bytes(), filename=str(path))
    for path in sorted(HERE.rglob("*.sh")):
        subprocess.run(["bash", "-n", str(path)], check=True)
    print("PASS: Python parsing and Bash syntax")
    versions = json.loads((HERE / "versions.json").read_text())
    for name in ("qemu_commit", "kernel_commit", "mt6620_commit"):
        if len(versions[name]) != 40 or any(c not in "0123456789abcdef" for c in versions[name]):
            raise SystemExit("Invalid pinned source: " + name)
    for name in ("pd10.c", "pd10-gpt.c", "pd10-sysirq.c", "pd10-uart.c", "pd10-msdc.c",
                 "pd10-mt6620.c", "pd10-mt6620.h"):
        if not (HERE / "overlay/hw/arm" / name).is_file():
            raise SystemExit("Missing emulator source: " + name)
    with tempfile.TemporaryDirectory(prefix="pd10-media-check-") as tmp:
        root = Path(tmp) / "media"
        subprocess.run([sys.executable, str(HERE / "make-media.py"), str(root)], check=True)
        for name, length in (("emmc-user.raw", 7634944 * 512), ("sd.raw", 67108864)):
            path = root / name
            if path.stat().st_size != length:
                raise SystemExit("Media geometry mismatch: " + name)
            with path.open("rb") as f:
                for lba in (0, 7936, 7937, 7951):
                    f.seek(lba * 512)
                    if f.read(512) != bytes((i + lba) & 255 for i in range(512)):
                        raise SystemExit("Media payload mismatch")
                f.seek(7000 * 512)
                if f.read(512) != bytes(512):
                    raise SystemExit("Unwritten fixture region is not zero")
        attempt = subprocess.run([sys.executable, str(HERE / "make-media.py"), str(root)],
                                 capture_output=True, text=True)
        if attempt.returncode == 0:
            raise SystemExit("Fixture builder overwrote an existing destination")
        with (root / "emmc-user.raw").open("rb") as f:
            if f.read(512) != bytes(range(256)) * 2:
                raise SystemExit("Failed fixture invocation modified existing data")
    print("PASS: synthetic USER geometry, offsets and overwrite refusal")
    guest = HERE / "guest/init.c"
    if guest.exists() and shutil.which("cc"):
        subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-fsyntax-only", str(guest)], check=True)
        print("PASS: guest PID1 C syntax (host compiler, not ARM boot)")
    print("NOTE: source preflight is not a QEMU build, kernel build, or hardware test.")


if __name__ == "__main__":
    main()
