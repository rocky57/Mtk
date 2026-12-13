#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Regression-test the host runner with explicit process fixtures.

These are NOT QEMU runs, ARM builds or Linux boot tests. No fixture output
may be published as a kernel/emulator validation result. The tests verify
that the host's subprocess, timeout and result gates reject bad transcripts.
"""
import json
from pathlib import Path
import signal
import subprocess
import sys
import tempfile

RUNNER = Path(__file__).resolve().parents[1] / "run-linux.py"
# Keep the expected guest contract independent of the runner implementation.
STORAGE_ASSERTIONS = [
    "PD10_LAB_PID1=READY",
    "PD10_LAB_TIMER=PASS elapsed=0.500000",
    "PD10_LAB_DRIVER=c1220000.mmc:pd10-extra-mmc",
    "PD10_LAB_DRIVER=c1230000.mmc:pd10-msdc-pio",
    "PD10_LAB_READ=MMC lba=0 bytes=512 PASS",
    "PD10_LAB_READ=MMC lba=7936 bytes=8192 PASS",
    "PD10_LAB_READ=SD lba=0 bytes=512 PASS",
    "PD10_LAB_READ=SD lba=7936 bytes=8192 PASS",
]
WIFI_ASSERTIONS = [
    "PD10_LAB_DRIVER=c1240000.mmc:pd10-extra-mmc",
    "PD10_LAB_SDIO=037a:020a fn=1 PASS",
    "PD10_LAB_WIFI_OWNERSHIP=PASS",
    "PD10_LAB_WIFI_FW=synthetic bytes=159280 chunks=78 PASS",
    "PD10_LAB_WIFI_READY=model PASS",
    "PD10_LAB_WIFI_TXRX=synthetic packets=2 logical_bytes=693 PASS",
    "PD10_LAB_WIFI_IRQ=linux-polling PASS",
    "PD10_LAB_WIFI_RESULT=transport-only PASS",
]
ASSERTIONS = STORAGE_ASSERTIONS + WIFI_ASSERTIONS
FINAL = "PD10_LAB_RESULT=PASS"
SD_STOP_RANGE = ("PD10_LAB_SD_STOP_RANGE=count=1 last_resp=80000b00 READ_MULTI=1 "
                 "clock_before=9850000 clock_after=9850000 first_failure=none PASS")
RUNNER_CASES = 0
# Literal failed record from the real third Actions log. It must remain
# invalid: recovering READY as a substring would weaken the protocol.
INTERLEAVED_READY = (
    "PD10_LAB_PID1=READY[    0.952287][   T22] pd10-extra-mmc c1220000.mmc: "
    "MMC/SDIO CMD9 OK INT=00000100 RESP=0a4000c7 PS=01ff0000\r\n"
)
FIXTURE_PROGRAM = r'''
import json, os, signal, sys, time
from pathlib import Path
scenario = json.loads(Path(__file__).with_suffix('.json').read_text())
if 'terminate_exit' in scenario:
    signal.signal(signal.SIGTERM, lambda signum, frame: os._exit(scenario['terminate_exit']))
for chunk in scenario['chunks']:
    sys.stdout.write(chunk)
    sys.stdout.flush()
    time.sleep(scenario.get('chunk_delay', 0))
time.sleep(scenario.get('sleep', 0))
if 'signal' in scenario:
    os.kill(os.getpid(), scenario['signal'])
os._exit(scenario.get('exit', 0))
'''


def run_case(root, name, scenario, expected, reason=None, expected_failure=None, sd_stop_range=False):
    global RUNNER_CASES
    script = root / f"process-fixture-{name}.py"
    script.write_text("#!" + sys.executable + "\n" + FIXTURE_PROGRAM)
    script.chmod(0o755)
    script.with_suffix(".json").write_text(json.dumps(scenario))
    log = root / f"fixture-{name}.log"
    command = [
        sys.executable, str(RUNNER), "--qemu", str(script),
        "--kernel-dir", str(root / "kernel"), "--emmc", str(root / "emmc.raw"),
        "--sd", str(root / "sd.raw"), "--log", str(log), "--timeout", "0.7",
    ]
    if expected_failure:
        command += ["--expect-wifi-failure", expected_failure]
    if sd_stop_range:
        command += ["--sd-stop-range"]
    completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10)
    report = json.loads(log.with_suffix(".result.json").read_text())
    want_status = "PASS" if expected == 0 else "FAIL"
    if completed.returncode != expected or report["result"] != want_status:
        raise AssertionError(f"{name}: expected return {expected}/{want_status}, got {completed.returncode}: {completed.stdout}")
    if reason and reason not in report["reason"]:
        raise AssertionError(f"{name}: unexpected reason {report['reason']}")
    if report["qemu_exit"] is None:
        raise AssertionError(f"{name}: fixture process was not reaped")
    if report["expected_wifi_failure"] != expected_failure:
        raise AssertionError(f"{name}: report lost expected failure selection")
    if report["sd_stop_range"] != sd_stop_range:
        raise AssertionError(f"{name}: report lost SD STOP-range selection")
    if sd_stop_range and ("pd10-msdc.fault=sd-stop-range" not in report["command"] or
                          "pd10-sd-stop-range=1" not in report["command"][report["command"].index("-append") + 1]):
        raise AssertionError(f"{name}: profile and guest gate were not both selected")
    RUNNER_CASES += 1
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


def sd_status_checks(root):
    """Compile the actual PID1 status parser and fallback guard, without I/O."""
    source = root / "sd-status-fixture.c"
    binary = root / "sd-status-fixture"
    source.write_text('#define main pd10_unused_pid1_main\n#include ' +
                      json.dumps(str(RUNNER.parent / "guest/init.c")) + r'''
#undef main
#include <assert.h>
int main(void)
{
    const char *good = "CD=0 PRESENT CMD=1 DAT=f PS=010f8001 CARD=1 FORCE=0 CLOCK=9850000 WIDTH=4 READ_MULTI=1\n"
                       "SD_FIRST_FAILURE=none\nSD_STOP_OOR_IGNORED count=1 last_resp=80000b00";
    struct sd_status before = {.clock=9850000,.read_multi=1}, after;
    char text[1024];
    assert(parse_sd_status(good,&after) && sd_stop_range_preserved(&before,&after));
    assert(after.ignored==1 && after.last_resp==0x80000b00);
    snprintf(text,sizeof(text),"%s\n",good);assert(parse_sd_status(text,&after));
    snprintf(text,sizeof(text),"%s extra",good);assert(!parse_sd_status(text,&after));
    snprintf(text,sizeof(text),"%s",good);
    char *failure=strstr(text,"SD_FIRST_FAILURE=none");assert(failure);failure[17]='x';
    assert(!parse_sd_status(text,&after));
    assert(!parse_sd_status("CLOCK=9850000 READ_MULTI=1",&after));
    assert(parse_sd_status(good,&after));after.ignored=0;assert(!sd_stop_range_preserved(&before,&after));
    assert(parse_sd_status(good,&after));after.last_resp=0x80400b00;assert(!sd_stop_range_preserved(&before,&after));
    assert(parse_sd_status(good,&after));after.read_multi=0;assert(!sd_stop_range_preserved(&before,&after));
    assert(parse_sd_status(good,&after));after.clock=985000;assert(!sd_stop_range_preserved(&before,&after));
    before.clock=985000;assert(!sd_stop_range_preserved(&before,&after));
    before.clock=9850000;before.ignored=2;assert(parse_sd_status(good,&after));
    assert(!sd_stop_range_preserved(&before,&after));
    before.ignored=1;assert(sd_stop_range_preserved(&before,&after)); /* injection during probing */
    puts("PASS actual guest SD status parser/guard: exercised status, full response, no first failure, no fallback");
    return 0;
}
''')
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(binary)],
                   check=True)
    subprocess.run([str(binary)], check=True, timeout=3)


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
        sd_status_checks(root)
        complete = "\n".join(ASSERTIONS + [FINAL]) + "\n"
        missing_read = [item for item in ASSERTIONS if item != STORAGE_ASSERTIONS[-1]]
        run_case(root, "complete", {"chunks": [complete]}, 0)
        report = run_case(root, "complete-spontaneous-exit-42",
                          {"chunks": [complete], "exit": 42}, 1,
                          "unexpected QEMU exit after complete guest result")
        if report["qemu_exit"] != 42 or report["runner_signals"]:
            raise AssertionError(f"nonzero natural exit was not distinguished from runner shutdown: {report}")
        report = run_case(root, "complete-spontaneous-sigterm",
                          {"chunks": [complete], "signal": signal.SIGTERM}, 1,
                          "unexpected QEMU exit after complete guest result")
        if report["qemu_exit"] != -signal.SIGTERM or report["runner_signals"]:
            raise AssertionError(f"unsolicited SIGTERM was treated as runner shutdown: {report}")
        report = run_case(root, "complete-runner-sigterm",
                          {"chunks": [complete], "sleep": 5}, 0)
        if report["qemu_exit"] != -signal.SIGTERM or report["runner_signals"] != ["SIGTERM"]:
            raise AssertionError(f"controlled SIGTERM was not recorded: {report}")
        report = run_case(root, "complete-clean-exit-on-runner-sigterm",
                          {"chunks": [complete], "sleep": 5, "terminate_exit": 0}, 0)
        if report["qemu_exit"] != 0 or report["runner_signals"] != ["SIGTERM"]:
            raise AssertionError(f"controlled clean shutdown was not recorded: {report}")
        report = run_case(root, "complete-nonzero-exit-on-runner-sigterm",
                          {"chunks": [complete], "sleep": 5, "terminate_exit": 42}, 1,
                          "unexpected QEMU exit after complete guest result")
        if report["qemu_exit"] != 42 or report["runner_signals"] != ["SIGTERM"]:
            raise AssertionError(f"nonzero exit during shutdown was not rejected: {report}")
        run_case(root, "missing-read", {"chunks": ["\n".join(missing_read + [FINAL]) + "\n"]}, 1,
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
                 {"chunks": ["\n".join(prefix + item for item in missing_read + [FINAL]) + "\n"]}, 1,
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
        run_case(root, "storage-only-cannot-pass-new-suite",
                 {"chunks": ["\n".join(STORAGE_ASSERTIONS + [FINAL]) + "\n"]}, 1,
                 "premature final result")
        expected_terminal = "PD10_LAB_RESULT=EXPECTED_FAIL"
        negative = {}
        for fault, phase, prerequisites in (("ownership-timeout", "ownership", WIFI_ASSERTIONS[:2]),
                                             ("fw-no-ready", "firmware-ready", WIFI_ASSERTIONS[:4])):
            diagnosis = f"PD10_LAB_WIFI_EXPECTED_FAILURE={fault} phase={phase} errno=-110 PASS"
            negative[fault] = "\n".join(STORAGE_ASSERTIONS + prerequisites + [diagnosis, expected_terminal]) + "\n"
            report = run_case(root, "expected-" + fault, {"chunks": [negative[fault]]}, 0,
                              "expected Wi-Fi failure verified", expected_failure=fault)
            if report["test_kind"] != "expected-wifi-failure":
                raise AssertionError("negative scenario mislabeled as positive integration")
            report = run_case(root, "expected-" + fault + "-spontaneous-exit-42",
                              {"chunks": [negative[fault]], "exit": 42}, 1,
                              "unexpected QEMU exit after complete guest result", expected_failure=fault)
            if report["qemu_exit"] != 42 or report["runner_signals"]:
                raise AssertionError(f"expected-failure transcript hid a process failure: {report}")
        run_case(root, "negative-missing-storage",
                 {"chunks": [negative["ownership-timeout"].replace(STORAGE_ASSERTIONS[-1] + "\n", "")]}, 1,
                 "premature final result", expected_failure="ownership-timeout")
        run_case(root, "negative-wrong-phase",
                 {"chunks": [negative["ownership-timeout"].replace("phase=ownership", "phase=firmware-ready")]}, 1,
                 "premature final result", expected_failure="ownership-timeout")
        run_case(root, "negative-missing-firmware-proof",
                 {"chunks": [negative["fw-no-ready"].replace(WIFI_ASSERTIONS[3] + "\n", "")]}, 1,
                 "premature final result", expected_failure="fw-no-ready")
        run_case(root, "unexpected-positive-in-negative", {"chunks": [complete]}, 1,
                 "unexpected final result", expected_failure="ownership-timeout")
        run_case(root, "unexpected-negative-in-positive", {"chunks": [negative["ownership-timeout"]]}, 1,
                 "unexpected final result")
        run_case(root, "negative-contradictory-success",
                 {"chunks": [WIFI_ASSERTIONS[-1] + "\n" + negative["ownership-timeout"]]}, 1,
                 "contradicts the expected failure", expected_failure="ownership-timeout")
        run_case(root, "negative-terminal-without-newline",
                 {"chunks": [negative["ownership-timeout"].rstrip("\n")]}, 1,
                 "unexpected QEMU exit", expected_failure="ownership-timeout")
        run_case(root, "negative-does-not-hide-actual-failure",
                 {"chunks": ["PD10_LAB_ERROR=storage mismatch\n" + negative["ownership-timeout"]]}, 1,
                 "guest failure", expected_failure="ownership-timeout")
        sd_complete = "\n".join(ASSERTIONS + [SD_STOP_RANGE, FINAL]) + "\n"
        report = run_case(root, "sd-stop-range", {"chunks": [sd_complete]}, 0,
                          "SD STOP-only OUT_OF_RANGE exercised", sd_stop_range=True)
        if report["test_kind"] != "sd-stop-range-integration":
            raise AssertionError("STOP-range scenario mislabeled as default integration")
        run_case(root, "sd-stop-range-not-exercised", {"chunks": [complete]}, 1,
                 "premature final result", sd_stop_range=True)
        for name, old, new in (
                ("zero-count", "count=1", "count=0"),
                ("other-r1-error", "last_resp=80000b00", "last_resp=80400b00"),
                ("multi-disabled", "READ_MULTI=1", "READ_MULTI=0"),
                ("clock-downgraded", "clock_after=9850000", "clock_after=985000"),
                ("failure-recorded", "first_failure=none", "first_failure=stop-status"),
                ("trailing-text", "first_failure=none PASS", "first_failure=none PASS extra")):
            run_case(root, "sd-stop-range-" + name,
                     {"chunks": [sd_complete.replace(old, new)]}, 1,
                     "premature final result", sd_stop_range=True)
        run_case(root, "sd-stop-range-already-slow",
                 {"chunks": [sd_complete.replace("9850000", "985000")]}, 1,
                 "premature final result", sd_stop_range=True)
        run_case(root, "sd-stop-range-missing-valid-bytes",
                 {"chunks": [sd_complete.replace(STORAGE_ASSERTIONS[-1] + "\n", "")]}, 1,
                 "premature final result", sd_stop_range=True)
    print(f"PASS: {RUNNER_CASES} host-runner, 9 C-emitter and actual SD status guard tests. "
          "No QEMU or guest kernel was executed.")


if __name__ == "__main__":
    main()
