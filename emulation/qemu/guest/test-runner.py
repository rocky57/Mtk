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
# Literal failed record from the real third Actions log. It must remain
# invalid: recovering READY as a substring would weaken the protocol.
INTERLEAVED_READY = (
    "PD10_LAB_PID1=READY[    0.952287][   T22] pd10-extra-mmc c1220000.mmc: "
    "MMC/SDIO CMD9 OK INT=00000100 RESP=0a4000c7 PS=01ff0000\r\n"
)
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
    return report


def emitter_checks(root):
    """Compile the real C emitter; pipes replace kmsg, never mount or reboot."""
    source = root / "emitter-fixture.c"
    binary = root / "emitter-fixture"
    init = RUNNER.parent / "guest/init.c"
    source.write_text(r'''
#define main pd10_unused_pid1_main
#define write pd10_fixture_write
#define pause pd10_fixture_pause
#define reboot pd10_forbidden_reboot
#define mount pd10_forbidden_mount
''' + '#include ' + json.dumps(str(init)) + r'''
#undef main
#undef write
#undef pause
#undef reboot
#undef mount
#include <sys/syscall.h>

static const char *fixture_mode;
static unsigned int fixture_writes;

ssize_t pd10_fixture_write(int fd, const void *buf, size_t count)
{
    if (fd == STDOUT_FILENO) {
        fixture_writes++;
        if (!strcmp(fixture_mode, "eintr") && fixture_writes == 1) {
            errno = EINTR;
            return -1;
        }
        if (!strcmp(fixture_mode, "short"))
            return syscall(SYS_write, fd, buf, count - 1);
        if (!strcmp(fixture_mode, "write-error")) {
            errno = EIO;
            return -1;
        }
    }
    return syscall(SYS_write, fd, buf, count);
}

int pd10_fixture_pause(void) { _exit(90); }
int pd10_forbidden_reboot(int command) { (void)command; _exit(91); }
int pd10_forbidden_mount(const char *source, const char *target,
                        const char *type, unsigned long flags, const void *data)
{
    (void)source; (void)target; (void)type; (void)flags; (void)data;
    _exit(92);
}

int main(int argc, char **argv)
{
    char boundary[LAB_RECORD_MAX];
    if (argc != 2) return 2;
    fixture_mode = argv[1];
    lab_kmsg_fd = STDOUT_FILENO; /* subprocess captures this real pipe */
    if (!strcmp(fixture_mode, "closed")) lab_kmsg_fd = -1;
    if (!strcmp(fixture_mode, "boundary") || !strcmp(fixture_mode, "overflow")) {
        size_t length = LAB_RECORD_MAX - 4 + !strcmp(fixture_mode, "overflow");
        memset(boundary, 'x', length);
        boundary[length] = '\0';
        lab_record("%s", boundary);
    } else if (!strcmp(fixture_mode, "newline")) {
        lab_record("PD10_LAB_PID1=READY\nPD10_LAB_RESULT=PASS");
    } else if (!strcmp(fixture_mode, "carriage-return")) {
        lab_record("PD10_LAB_PID1=READY\rPD10_LAB_RESULT=PASS");
    } else {
        lab_record("PD10_LAB_PID1=READY");
    }
    if (!strcmp(fixture_mode, "eintr") && fixture_writes != 2) return 3;
    if (strcmp(fixture_mode, "eintr") && fixture_writes != 1) return 4;
    return 0;
}
''')
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(binary)],
                   check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for mode in ("normal", "eintr", "boundary", "overflow", "newline", "carriage-return",
                 "closed", "short", "write-error"):
        result = subprocess.run([str(binary), mode], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                timeout=3)
        if mode in ("normal", "eintr", "boundary"):
            expected = (b"<5>" + b"x" * 764 + b"\n" if mode == "boundary" else
                        b"<5>PD10_LAB_PID1=READY\n")
            if result.returncode or result.stdout != expected or result.stderr:
                raise AssertionError(f"emitter {mode}: {result}")
        else:
            if result.returncode != 90 or b"PD10_LAB_ERROR=result channel" not in result.stderr:
                raise AssertionError(f"emitter {mode}: did not halt with a channel error: {result}")
            if b"PD10_LAB_RESULT=PASS" in result.stdout + result.stderr:
                raise AssertionError(f"emitter {mode}: emitted fallback PASS")
            if mode == "short" and result.stdout != b"<5>PD10_LAB_PID1=READY":
                raise AssertionError("emitter appended/retried after a short write")
        print(f"PASS C record-emitter pipe fixture: {mode} (no mounts, reboot, QEMU or kernel)")


def main():
    with tempfile.TemporaryDirectory(prefix="pd10-runner-fixtures-") as temp:
        root = Path(temp)
        (root / "kernel").mkdir()
        (root / "kernel/zImage").write_bytes(b"not a kernel; process fixture only")
        (root / "kernel/pd10-qemu.dtb").write_bytes(b"not a DTB; process fixture only")
        with (root / "emmc.raw").open("wb") as image:
            image.truncate(7634944 * 512)
        (root / "sd.raw").write_bytes(bytes(512))
        emitter_checks(root)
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

        prefix = "[    1.234567][    T1] "
        framed = "\r\n".join(prefix + item for item in ASSERTIONS + [FINAL]) + "\r\n"
        run_case(root, "printk-framed-crlf", {"chunks": [framed]}, 0)
        run_case(root, "printk-time-only", {"chunks": [framed.replace(prefix, "[    1.234567] ")]}, 0)
        report = run_case(root, "real-interleaved-ready-record",
                          {"chunks": [INTERLEAVED_READY + "\n".join(ASSERTIONS[1:] + [FINAL]) + "\n"]}, 1,
                          "premature final result")
        if report["missing_assertions"] != ["PD10_LAB_PID1=READY"]:
            raise AssertionError(f"real interleaved record: wrong missing assertions: {report}")
        run_case(root, "printk-prefix-in-quoted-diagnostic",
                 {"chunks": ["\n".join("example: " + prefix + item for item in ASSERTIONS + [FINAL]) + "\n"]}, 1,
                 "unexpected QEMU exit")
        for name, transcript in (("bare", complete), ("printk", framed)):
            run_case(root, f"{name}-terminal-without-newline",
                     {"chunks": [transcript.rstrip("\r\n")]}, 1, "unexpected QEMU exit")
        run_case(root, "printk-missing-read",
                 {"chunks": ["\n".join(prefix + item for item in ASSERTIONS[:-1] + [FINAL]) + "\n"]}, 1,
                 "premature final result")
        run_case(root, "printk-premature-pass-same-chunk",
                 {"chunks": [prefix + FINAL + "\n" + framed]}, 1, "premature final result")
        run_case(root, "printk-premature-pass-separate-chunk",
                 {"chunks": [prefix + FINAL + "\n", framed], "chunk_delay": 0.1}, 1,
                 "premature final result")
        run_case(root, "printk-fragmented-transport",
                 {"chunks": [framed[:11], framed[11:73], framed[73:159], framed[159:]], "chunk_delay": 0.03}, 0)
        run_case(root, "malformed-printk-prefix",
                 {"chunks": [framed.replace(prefix + ASSERTIONS[0], "[bad timestamp][    T1] " + ASSERTIONS[0])]}, 1,
                 "premature final result")
        run_case(root, "timer-with-trailing-diagnostic",
                 {"chunks": [framed.replace("elapsed=0.500000", "elapsed=0.500000 suffix")]}, 1,
                 "premature final result")
        run_case(root, "timer-below-required-delay",
                 {"chunks": [framed.replace("elapsed=0.500000", "elapsed=0.100000")]}, 1,
                 "premature final result")
    print("PASS: 24 host-runner and 9 C-emitter control tests. No QEMU or guest kernel was executed.")


if __name__ == "__main__":
    main()
