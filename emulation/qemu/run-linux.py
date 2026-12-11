#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run the actual ARM kernel; a complete PID 1 result is required to pass."""
import argparse
import json
import os
from pathlib import Path
import re
import selectors
import subprocess
import sys
import time

REQUIRED = (
    "PD10_LAB_PID1=READY",
    "PD10_LAB_TIMER=PASS",
    "PD10_LAB_DRIVER=c1220000.mmc:pd10-extra-mmc",
    "PD10_LAB_DRIVER=c1230000.mmc:pd10-msdc-pio",
    "PD10_LAB_READ=MMC lba=0 bytes=512 PASS",
    "PD10_LAB_READ=MMC lba=7936 bytes=8192 PASS",
    "PD10_LAB_READ=SD lba=0 bytes=512 PASS",
    "PD10_LAB_READ=SD lba=7936 bytes=8192 PASS",
    "PD10_LAB_RESULT=PASS",
)
FAILURE = re.compile(r"PD10_LAB_RESULT=FAIL|PD10_LAB_ERROR=|Kernel panic - not syncing:|Oops:|Unable to handle kernel|\bBUG:")
PROTOCOL_LINE = re.compile(
    r"(?:\[[ ]*[0-9]+\.[0-9]{6}\](?:\[[ ]*[TC][0-9]+\])? )?"
    r"(?P<payload>PD10_LAB_[^\r\n]*)"
)
TIMER_RECORD = re.compile(r"PD10_LAB_TIMER=PASS elapsed=([0-9]+\.[0-9]{6})")
CMDLINE = (
    "console=ttyS0,921600n8 earlycon=uart8250,mmio32,0xc100c000 "
    "rdinit=/init maxcpus=1 nosmp nohz=off highres=off "
    "panic=-1 oops=panic loglevel=7 printk.devkmsg=on "
    "pd10_msdc_pio.cycle_vmch=0 pd10_msdc_pio.allow_writes=0 "
    "pd10_extra_mmc.emmc_state_rw=0 pd10_extra_mmc.wlan_runtime=0"
)


def protocol_records(text):
    """Return ordered, complete LF/CRLF records, with a known printk prefix.

    Bare complete records remain valid for older guests. Do not recover
    fragments from a line interleaved with a TTY write or from quoted text.
    The unfinished final line is not a record, including a terminal PASS.
    """
    records = []
    for line in text.split("\n")[:-1]:
        if line.endswith("\r"):
            line = line[:-1]
        match = PROTOCOL_LINE.fullmatch(line)
        if not match:
            continue
        payload = match["payload"]
        if payload in REQUIRED and payload != "PD10_LAB_TIMER=PASS":
            records.append(payload)
            continue
        timer = TIMER_RECORD.fullmatch(payload)
        if timer and float(timer[1]) >= 0.4:
            records.append("PD10_LAB_TIMER=PASS")
    return records


def seen_markers(text):
    return set(protocol_records(text))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", required=True, type=Path)
    parser.add_argument("--kernel-dir", required=True, type=Path)
    parser.add_argument("--emmc", required=True, type=Path)
    parser.add_argument("--sd", required=True, type=Path)
    parser.add_argument("--log", required=True, type=Path)
    parser.add_argument("--timeout", type=float, default=180)
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    for path in (args.qemu, args.kernel_dir / "zImage", args.kernel_dir / "pd10-qemu.dtb", args.emmc, args.sd):
        if not path.is_file():
            parser.error(f"not a regular file: {path}")
    if args.emmc.stat().st_size != 7634944 * 512:
        parser.error("eMMC must be the 7634944-sector USER-only synthetic fixture")
    args.log.parent.mkdir(parents=True, exist_ok=True)
    # QEMU -drive escapes commas by doubling them; arguments never use a shell.
    def drive(name, path):
        filename = str(path.resolve()).replace(",", ",,")
        return f"if=none,id={name},format=raw,readonly=on,file={filename}"
    command = [str(args.qemu.resolve()), "-machine", "mt6575-pd10", "-accel", "tcg",
               "-m", "480M", "-display", "none", "-monitor", "none", "-serial", "stdio",
               "-no-reboot", "-kernel", str((args.kernel_dir / "zImage").resolve()),
               "-dtb", str((args.kernel_dir / "pd10-qemu.dtb").resolve()), "-append", CMDLINE,
               "-drive", drive("emmc", args.emmc), "-drive", drive("sd", args.sd)]
    start = time.monotonic()
    reason = "unexpected QEMU exit"
    output = bytearray()
    process = None
    passed = False
    try:
        with args.log.open("wb") as log:
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT)
            sel = selectors.DefaultSelector()
            sel.register(process.stdout, selectors.EVENT_READ)
            while time.monotonic() - start < args.timeout:
                events = sel.select(timeout=0.25)
                for key, _ in events:
                    chunk = os.read(key.fileobj.fileno(), 65536)
                    if not chunk:
                        sel.unregister(key.fileobj)
                        continue
                    output.extend(chunk)
                    log.write(chunk)
                    log.flush()
                    sys.stdout.buffer.write(chunk)
                    sys.stdout.buffer.flush()
                text = output.decode("utf-8", errors="replace")
                if FAILURE.search(text):
                    reason = "guest failure or kernel fault"
                    break
                records = protocol_records(text)
                if "PD10_LAB_RESULT=PASS" in records:
                    # PASS is a terminal message: accepting a premature one
                    # could hide a truncated or broken guest test protocol.
                    terminal = records.index("PD10_LAB_RESULT=PASS")
                    before_terminal = set(records[:terminal])
                    if all(marker == "PD10_LAB_RESULT=PASS" or marker in before_terminal
                           for marker in REQUIRED):
                        passed = True
                        reason = "all kernel/PIO read integration assertions completed"
                    else:
                        reason = "premature final result; guest assertions are missing"
                    break
                if process.poll() is not None and not sel.get_map():
                    break
            else:
                reason = "wall-clock timeout; no complete guest result"
            sel.close()
    except OSError as exc:
        reason = f"could not execute QEMU: {exc}"
    finally:
        # A guest result is authoritative only after every required assertion.
        # This machine intentionally has no PMIC poweroff peripheral.
        if process and process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
    text = output.decode("utf-8", errors="replace")
    report = {
        "result": "PASS" if passed else "FAIL", "reason": reason,
        "elapsed_seconds": round(time.monotonic() - start, 3),
        "qemu_exit": process.returncode if process else None,
        "missing_assertions": [marker for marker in REQUIRED if marker not in seen_markers(text)],
        "command": command,
        "scope": "synthetic MMIO/card model; unchanged PIO drivers; fixed clock/regulator providers",
        "hardware_validation": False,
    }
    args.log.with_suffix(".result.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"\nPD10 Linux laboratory: {report['result']} — {reason}")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
