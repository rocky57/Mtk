#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run the actual ARM kernel; a complete PID 1 result is required to pass."""
import argparse
import json
import os
from pathlib import Path
import re
import selectors
import signal
import subprocess
import sys
import time

STORAGE_REQUIRED = (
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
WIFI_BASE = (
    "PD10_LAB_DRIVER=c1240000.mmc:pd10-extra-mmc",
    "PD10_LAB_SDIO=037a:020a fn=1 PASS",
)
WIFI_OWNERSHIP = "PD10_LAB_WIFI_OWNERSHIP=PASS"
WIFI_FIRMWARE = "PD10_LAB_WIFI_FW=synthetic bytes=159280 chunks=78 PASS"
WIFI_REQUIRED = WIFI_BASE + (
    WIFI_OWNERSHIP, WIFI_FIRMWARE,
    "PD10_LAB_WIFI_READY=model PASS",
    "PD10_LAB_WIFI_TXRX=synthetic packets=2 logical_bytes=693 PASS",
    "PD10_LAB_WIFI_IRQ=linux-polling PASS",
    "PD10_LAB_WIFI_RESULT=transport-only PASS",
)
REQUIRED = STORAGE_REQUIRED[:-1] + WIFI_REQUIRED + STORAGE_REQUIRED[-1:]
EXPECTED_FAILURE = {
    "ownership-timeout": "PD10_LAB_WIFI_EXPECTED_FAILURE=ownership-timeout phase=ownership errno=-110 PASS",
    "fw-no-ready": "PD10_LAB_WIFI_EXPECTED_FAILURE=fw-no-ready phase=firmware-ready errno=-110 PASS",
}
EXPECTED_TERMINAL = "PD10_LAB_RESULT=EXPECTED_FAIL"
SD_STOP_RANGE = "PD10_LAB_SD_STOP_RANGE=PASS"
KNOWN_RECORDS = set(REQUIRED) | set(EXPECTED_FAILURE.values()) | {EXPECTED_TERMINAL}
FAILURE = re.compile(r"PD10_LAB_RESULT=FAIL|PD10_LAB_ERROR=|Kernel panic - not syncing:|Oops:|Unable to handle kernel|\bBUG:")
PROTOCOL_LINE = re.compile(
    r"(?:\[[ ]*[0-9]+\.[0-9]{6}\](?:\[[ ]*[TC][0-9]+\])? )?"
    r"(?P<payload>PD10_LAB_[^\r\n]*)"
)
TIMER_RECORD = re.compile(r"PD10_LAB_TIMER=PASS elapsed=([0-9]+\.[0-9]{6})")
SD_STOP_RANGE_RECORD = re.compile(
    r"PD10_LAB_SD_STOP_RANGE=count=([0-9]+) last_resp=80000b00 READ_MULTI=1 "
    r"clock_before=([0-9]+) clock_after=([0-9]+) first_failure=none PASS"
)
CMDLINE = (
    "console=ttyS0,921600n8 earlycon=uart8250,mmio32,0xc100c000 "
    "rdinit=/init maxcpus=1 nosmp nohz=off highres=off "
    "panic=-1 oops=panic loglevel=7 printk.devkmsg=on "
    "pd10_msdc_pio.cycle_vmch=0 pd10_msdc_pio.allow_writes=0 "
    "pd10_extra_mmc.emmc_state_rw=0 pd10_extra_mmc.wlan_runtime=1"
)


def required_markers(expected_failure, sd_stop_range=False):
    if not expected_failure:
        return REQUIRED[:-1] + ((SD_STOP_RANGE,) if sd_stop_range else ()) + REQUIRED[-1:]
    prerequisites = WIFI_BASE
    if expected_failure == "fw-no-ready":
        prerequisites += (WIFI_OWNERSHIP, WIFI_FIRMWARE)
    return STORAGE_REQUIRED[:-1] + prerequisites + (EXPECTED_FAILURE[expected_failure], EXPECTED_TERMINAL)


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
        if payload in KNOWN_RECORDS and payload != "PD10_LAB_TIMER=PASS":
            records.append(payload)
            continue
        timer = TIMER_RECORD.fullmatch(payload)
        if timer and float(timer[1]) >= 0.4:
            records.append("PD10_LAB_TIMER=PASS")
        stop_range = SD_STOP_RANGE_RECORD.fullmatch(payload)
        if (stop_range and int(stop_range[1]) > 0 and
                int(stop_range[2]) > 1000000 and stop_range[2] == stop_range[3]):
            records.append(SD_STOP_RANGE)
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
    scenario = parser.add_mutually_exclusive_group()
    scenario.add_argument("--expect-wifi-failure", choices=tuple(EXPECTED_FAILURE),
                          help="inject this model fault; require its exact guest diagnosis after storage tests")
    scenario.add_argument("--sd-stop-range", action="store_true",
                          help="exercise SD STOP-only OUT_OF_RANGE; require raw status, full reads and no fallback")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    for path in (args.qemu, args.kernel_dir / "zImage", args.kernel_dir / "pd10-qemu.dtb", args.emmc, args.sd):
        if not path.is_file():
            parser.error(f"not a regular file: {path}")
    if args.emmc.stat().st_size != 7634944 * 512:
        parser.error("eMMC must be the 7634944-sector USER-only synthetic fixture")
    args.log.parent.mkdir(parents=True, exist_ok=True)
    required = required_markers(args.expect_wifi_failure, args.sd_stop_range)
    expected_terminal = EXPECTED_TERMINAL if args.expect_wifi_failure else "PD10_LAB_RESULT=PASS"
    cmdline = CMDLINE
    if args.expect_wifi_failure:
        cmdline += " -- pd10-wifi-expect=" + args.expect_wifi_failure
    elif args.sd_stop_range:
        cmdline += " -- pd10-sd-stop-range=1"
    # QEMU -drive escapes commas by doubling them; arguments never use a shell.
    def drive(name, path):
        filename = str(path.resolve()).replace(",", ",,")
        return f"if=none,id={name},format=raw,readonly=on,file={filename}"
    command = [str(args.qemu.resolve()), "-machine", "mt6575-pd10", "-accel", "tcg",
               "-m", "480M", "-display", "none", "-monitor", "none", "-serial", "stdio",
               "-no-reboot", "-kernel", str((args.kernel_dir / "zImage").resolve()),
               "-dtb", str((args.kernel_dir / "pd10-qemu.dtb").resolve()), "-append", cmdline,
               "-global", "pd10-msdc.wifi-loopback=on",
               "-global", "pd10-msdc.wifi-fault=" + (args.expect_wifi_failure or "none"),
               "-drive", drive("emmc", args.emmc), "-drive", drive("sd", args.sd)]
    if args.sd_stop_range:
        command += ["-global", "pd10-msdc.fault=sd-stop-range"]
    start = time.monotonic()
    reason = "unexpected QEMU exit"
    output = bytearray()
    process = None
    passed = False
    exit_before_shutdown = None
    runner_signals = []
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
                terminals = [(i, marker) for i, marker in enumerate(records)
                             if marker in ("PD10_LAB_RESULT=PASS", EXPECTED_TERMINAL)]
                if terminals:
                    # PASS is a terminal message: accepting a premature one
                    # could hide a truncated or broken guest test protocol.
                    terminal, actual_terminal = terminals[0]
                    before_terminal = set(records[:terminal])
                    if actual_terminal != expected_terminal:
                        reason = "unexpected final result for the selected Wi-Fi scenario"
                    elif args.expect_wifi_failure and any(
                            marker in before_terminal for marker in
                            (WIFI_REQUIRED[2:] if args.expect_wifi_failure == "ownership-timeout" else WIFI_REQUIRED[4:])):
                        reason = "unexpected Wi-Fi success contradicts the expected failure"
                    elif not args.expect_wifi_failure and any(
                            marker in before_terminal for marker in EXPECTED_FAILURE.values()):
                        reason = "unexpected Wi-Fi failure in the positive integration scenario"
                    elif all(marker == expected_terminal or marker in before_terminal for marker in required):
                        passed = True
                        reason = ("expected Wi-Fi failure verified after storage and SDIO assertions"
                                  if args.expect_wifi_failure else
                                  "SD STOP-only OUT_OF_RANGE exercised without fallback; all integration assertions completed"
                                  if args.sd_stop_range else
                                  "all kernel/storage/synthetic-SDIO transport assertions completed")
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
        if process:
            if passed:
                # Observe an immediate natural exit/crash after the final
                # record before requesting our own shutdown. This is a
                # bounded wait on the process, not a substitute guest gate.
                try:
                    process.wait(timeout=0.1)
                except subprocess.TimeoutExpired:
                    pass
            exit_before_shutdown = process.poll()
            if exit_before_shutdown is None:
                process.terminate()
                # Popen.send_signal() polls again: if it reaped the process,
                # it sent no signal and that exit is still spontaneous.
                if process.returncode is None:
                    runner_signals.append(signal.SIGTERM)
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    if process.returncode is None:
                        runner_signals.append(signal.SIGKILL)
                    process.wait(timeout=5)
    if passed and (process is None or
                   (process.returncode != 0 and process.returncode not in
                    {-sent for sent in runner_signals})):
        passed = False
        reason = f"unexpected QEMU exit after complete guest result: {process.returncode if process else None}"
    text = output.decode("utf-8", errors="replace")
    report = {
        "result": "PASS" if passed else "FAIL", "reason": reason,
        "elapsed_seconds": round(time.monotonic() - start, 3),
        "qemu_exit": process.returncode if process else None,
        "qemu_exit_before_shutdown": exit_before_shutdown,
        "runner_signals": [signal.Signals(sent).name for sent in runner_signals],
        "missing_assertions": [marker for marker in required if marker not in seen_markers(text)],
        "expected_wifi_failure": args.expect_wifi_failure,
        "sd_stop_range": args.sd_stop_range,
        "test_kind": ("expected-wifi-failure" if args.expect_wifi_failure else
                      "sd-stop-range-integration" if args.sd_stop_range else "positive-integration"),
        "command": command,
        "scope": "synthetic MMIO/card/SDIO model; unchanged PIO hosts; software GPIO/fixed supplies; no firmware execution or RF",
        "hardware_validation": False,
    }
    args.log.with_suffix(".result.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"\nPD10 Linux laboratory: {report['result']} — {reason}")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
