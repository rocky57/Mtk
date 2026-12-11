#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Regression-test the host runner with explicit process fixtures.

These are NOT QEMU runs, ARM builds or Linux boot tests. No fixture output
may be published as a kernel/emulator validation result. The tests verify
that the host's subprocess, timeout and result gates reject bad transcripts.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

RUNNER = Path(__file__).resolve().parents[1] / "run-linux.py"
# Keep the expected guest contract independent of the runner implementation.
ASSERTIONS = [
    "PD10_LAB_PID1=READY",
    "PD10_LAB_TIMER=PASS elapsed=0.500000",
    "PD10_LAB_DRIVER=c1220000.mmc:pd10-extra-mmc",
    "PD10_LAB_DRIVER=c1230000.mmc:pd10-msdc-pio",
    "PD10_LAB_READ=MMC lba=0 bytes=512 PASS",
    "PD10_LAB_READ=MMC lba=7936 bytes=8192 PASS",
    "PD10_LAB_READ=SD lba=0 bytes=512 PASS",
    "PD10_LAB_READ=SD lba=7936 bytes=8192 PASS",
]
FINAL = "PD10_LAB_RESULT=PASS"
FIXTURE_PROGRAM = r'''
import json, os, sys, time
from pathlib import Path
scenario = json.loads(Path(__file__).with_suffix('.json').read_text())
for chunk in scenario['chunks']:
    sys.stdout.write(chunk)
    sys.stdout.flush()
    time.sleep(scenario.get('chunk_delay', 0))
time.sleep(scenario.get('sleep', 0))
sys.exit(scenario.get('exit', 0))
'''


def run_case(root, name, scenario, expected, reason=None):
    script = root / f"process-fixture-{name}.py"
    script.write_text("#!" + sys.executable + "\n" + FIXTURE_PROGRAM)
    script.chmod(0o755)
    script.with_suffix(".json").write_text(json.dumps(scenario))
    log = root / f"fixture-{name}.log"
    completed = subprocess.run([
        sys.executable, str(RUNNER), "--qemu", str(script),
        "--kernel-dir", str(root / "kernel"), "--emmc", str(root / "emmc.raw"),
        "--sd", str(root / "sd.raw"), "--log", str(log), "--timeout", "0.7",
    ], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10)
    report = json.loads(log.with_suffix(".result.json").read_text())
    want_status = "PASS" if expected == 0 else "FAIL"
    if completed.returncode != expected or report["result"] != want_status:
        raise AssertionError(f"{name}: expected return {expected}/{want_status}, got {completed.returncode}: {completed.stdout}")
    if reason and reason not in report["reason"]:
        raise AssertionError(f"{name}: unexpected reason {report['reason']}")
    if report["qemu_exit"] is None:
        raise AssertionError(f"{name}: fixture process was not reaped")
    print(f"PASS host-runner process fixture: {name} (not a QEMU/kernel test)")


def main():
    with tempfile.TemporaryDirectory(prefix="pd10-runner-fixtures-") as temp:
        root = Path(temp)
        (root / "kernel").mkdir()
        (root / "kernel/zImage").write_bytes(b"not a kernel; process fixture only")
        (root / "kernel/pd10-qemu.dtb").write_bytes(b"not a DTB; process fixture only")
        with (root / "emmc.raw").open("wb") as image:
            image.truncate(7634944 * 512)
        (root / "sd.raw").write_bytes(bytes(512))
        complete = "\n".join(ASSERTIONS + [FINAL]) + "\n"
        run_case(root, "complete", {"chunks": [complete]}, 0)
        run_case(root, "missing-read", {"chunks": ["\n".join(ASSERTIONS[:-1] + [FINAL]) + "\n"]}, 1,
                 "premature final result")
        run_case(root, "explicit-failure", {"chunks": [complete + "PD10_LAB_RESULT=FAIL\n"]}, 1,
                 "guest failure")
        run_case(root, "panic", {"chunks": [complete + "Kernel panic - not syncing: fixture\n"]}, 1,
                 "kernel fault")
        run_case(root, "reordered-assertions", {"chunks": ["\n".join(list(reversed(ASSERTIONS)) + [FINAL]) + "\n"]}, 0)
        run_case(root, "premature-pass", {"chunks": [FINAL + "\n", complete], "chunk_delay": 0.1}, 1,
                 "premature final result")
        run_case(root, "premature-pass-same-chunk", {"chunks": [FINAL + "\n" + complete]}, 1,
                 "premature final result")
        run_case(root, "fragmented-lines", {"chunks": [complete[:73], complete[73:159], complete[159:]],
                                             "chunk_delay": 0.03}, 0)
        run_case(root, "embedded-marker-strings", {"chunks": ["\n".join("example: " + x for x in ASSERTIONS + [FINAL]) + "\n"]}, 1,
                 "unexpected QEMU exit")
        run_case(root, "incomplete-exit", {"chunks": [ASSERTIONS[0] + "\n"], "exit": 3}, 1,
                 "unexpected QEMU exit")
        run_case(root, "wall-timeout", {"chunks": [ASSERTIONS[0] + "\n"], "sleep": 5}, 1,
                 "wall-clock timeout")
    print("PASS: 11 host-runner control tests. No QEMU or guest kernel was executed.")


if __name__ == "__main__":
    main()
