#!/usr/bin/env python3
"""Install the PD10 overlay only into the pinned, dedicated QEMU source checkout."""
import argparse
import json
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("qemu_source", type=Path)
    args = ap.parse_args()
    root = args.qemu_source.resolve(strict=True)
    pin = json.loads((HERE / "versions.json").read_text())["qemu_commit"]
    actual = subprocess.check_output(["git", "-C", str(root), "rev-parse", "HEAD"],
                                     text=True).strip()
    if actual != pin or (root / "VERSION").read_text().strip() != "10.1.0":
        raise SystemExit("Refusing an unpinned QEMU tree; expected v10.1.0 " + pin)
    originals = {}
    for name in ("hw/arm/Kconfig", "hw/arm/meson.build"):
        originals[name] = subprocess.check_output(
            ["git", "-C", str(root), "show", f"{pin}:{name}"], text=True)
    kconfig = """
# PD10 laboratory model; PIO storage, SDIO/HIF and direct kernel boot.
config MT6575_PD10
    bool
    default y
    depends on TCG && ARM
    select DEVICE_TREE
    select A9MPCORE
    select PL310
    select SERIAL
"""
    anchor = "arm_common_ss.add(files('boot.c'))"
    meson = """arm_common_ss.add(when: 'CONFIG_MT6575_PD10', if_true: files(
  'pd10.c', 'pd10-gpt.c', 'pd10-sysirq.c', 'pd10-uart.c', 'pd10-msdc.c',
  'pd10-mt6620.c'))

"""
    if originals["hw/arm/meson.build"].count(anchor) != 1:
        raise SystemExit("Unexpected upstream Meson integration point")
    targets = {
        "hw/arm/Kconfig": (originals["hw/arm/Kconfig"] + kconfig).encode(),
        "hw/arm/meson.build": originals["hw/arm/meson.build"].replace(
            anchor, meson + anchor).encode(),
    }
    for src in sorted((HERE / "overlay").rglob("*")):
        if src.is_file():
            targets[src.relative_to(HERE / "overlay").as_posix()] = src.read_bytes()
    if "hw/arm/pd10-msdc.c" not in targets or "hw/arm/pd10.c" not in targets:
        raise SystemExit("Incomplete PD10 model sources")
    # Preflight all paths before any writes. Repeated applications are idempotent.
    for name, data in targets.items():
        p = root / name
        if any(c.is_symlink() for c in (p, *p.parents) if c != root and root in c.parents):
            raise SystemExit("Symlink in overlay destination: " + name)
        if p.exists() and p.read_bytes() != data:
            original = originals.get(name)
            if original is None or p.read_bytes() != original.encode():
                raise SystemExit("Unexpected local modification in QEMU tree: " + name)
    for name, data in targets.items():
        p = root / name
        p.parent.mkdir(parents=True, exist_ok=True)
        if not p.exists() or p.read_bytes() != data:
            p.write_bytes(data)
    print(f"Installed {len(targets)} overlay/integration files at pinned QEMU {pin}")


if __name__ == "__main__":
    main()
