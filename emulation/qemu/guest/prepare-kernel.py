#!/usr/bin/env python3
"""Apply bounded, idempotent laboratory changes to the pinned kernel copy.

No substitution in the driver sources: the unchanged project's PIO hosts
are copied into this test-only source tree and linked into the guest.
"""
import argparse
import hashlib
import json
import re
import shutil
from pathlib import Path

REV = "9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce"
ROOT = Path(__file__).resolve().parents[3]


def once(path, old, new):
    text = path.read_text()
    if new in text:
        return
    if text.count(old) != 1:
        raise SystemExit(f"Source mismatch: {path.name}, expected one matching block")
    path.write_text(text.replace(old, new, 1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source", type=Path)
    ap.add_argument("manifest", type=Path)
    args = ap.parse_args()
    source = args.source.resolve()
    head = source / "arch/arm/boot/compressed/head.S"
    text = head.read_text()
    replacement = "\t\tldr\tr0, =0x01600000\t@ TabletOS PD10 RAM base"
    if replacement not in text:
        pattern = r"(?m)^\s*mov\s+r0,\s*pc\s*\n\s*and\s+r0,\s*r0,\s*#0xf8000000\s*$"
        text, count = re.subn(pattern, replacement, text)
        if count != 1:
            raise SystemExit(f"PD10 decompressor patch expected one match, got {count}")
        head.write_text(text)
    machine = source / "arch/arm/mach-mediatek/mt6577.c"
    once(machine, '\t"mediatek,mt6577",', '\t"mediatek,mt6575",\n\t"mediatek,mt6577",')
    needle = '\tnp = of_find_compatible_node(NULL, NULL, "mediatek,mt6577-infracfg");'
    once(machine, needle, '\tif (of_machine_is_compatible("yecon,pd10"))\n\t\treturn;\n\n' + needle)
    dts = source / "arch/arm/boot/dts"
    shutil.copyfile(Path(__file__).with_name("pd10-qemu.dts"), dts / "pd10-qemu.dts")
    makefile = dts / "Makefile"
    line = "dtb-$(CONFIG_MACH_MT6577) += pd10-qemu.dtb\n"
    text = makefile.read_text()
    if line not in text:
        makefile.write_text(text + "\n# Isolated PD10 QEMU laboratory\n" + line)
    module = ROOT / "current/payload/module"
    names = ["pd10-extra-mmc.c", "pd10-msdc-pio.c", "pd10-extra-policy.h",
             "pd10-sdio-runtime.h", "pd10-emmc-state.h", "pd10-emmc-layout.h",
             "pd10-read-policy.h", "pd10-dma-policy.h", "pd10-mt6620-proto.h"]
    dest = source / "drivers/mmc/host"
    inputs = {}
    for name in names:
        src = module / name
        shutil.copyfile(src, dest / name)
        inputs[str(src.relative_to(ROOT))] = hashlib.sha256(src.read_bytes()).hexdigest()
    makefile = dest / "Makefile"
    text = makefile.read_text()
    line = "obj-y += pd10-extra-mmc.o pd10-msdc-pio.o\n"
    if line not in text:
        makefile.write_text(text + "\n# Unchanged hosts, test tree only\n" + line)
    lab_names = ("pd10-qemu-gpio.c", "pd10-qemu-sdio.c")
    for name in lab_names:
        src = Path(__file__).with_name(name)
        shutil.copyfile(src, dest / name)
    line = "obj-y += pd10-qemu-gpio.o pd10-qemu-sdio.o\n"
    text = makefile.read_text()
    if line not in text:
        makefile.write_text(text + "\n# Explicit QEMU-only GPIO and SDIO clients\n" + line)
    for name in ("init.c", "pd10-qemu.dts", *lab_names):
        src = Path(__file__).with_name(name)
        inputs[str(src.relative_to(ROOT))] = hashlib.sha256(src.read_bytes()).hexdigest()
    args.manifest.write_text(json.dumps({"kernel_revision": REV, "inputs_sha256": inputs}, indent=2) + "\n")


if __name__ == "__main__":
    main()
