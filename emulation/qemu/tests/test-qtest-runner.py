#!/usr/bin/env python3
"""Qtest runner diagnostics regression tests using explicit process fixtures.

No QEMU binary, MMIO/card model or Linux kernel is executed here. The child
processes negotiate QMP, exit, close a socket, report an error or stop replying.
Their expected failures test diagnostic retention and cleanup, not hardware.
"""
import importlib.util
import json
import os
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
RUNNER = Path(__file__).with_name("qtest-pd10.py")
spec = importlib.util.spec_from_file_location("pd10_qtest_runner", RUNNER)
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)

PROCESS_FIXTURE = r'''
import json, os, select, signal, socket, sys, time
from pathlib import Path
mode = Path(__file__).stem
if mode in ('preconnect', 'summary'):
    sys.stderr.write('OLD-LOG-PREFIX-MUST-BE-TRUNCATED\n' + 'x' * 10000 + '\nFIXTURE_PRECONNECT_EXIT\n')
    sys.stderr.flush()
    sys.exit(23)
if mode == 'ignore-term':
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
endpoint = sys.argv[sys.argv.index('-qtest') + 1]
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(endpoint.removeprefix('unix:'))
qmp_arg = sys.argv[sys.argv.index('-chardev') + 1]
qmp_path = next(item[5:] for item in qmp_arg.split(',') if item.startswith('path='))
qmp = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
qmp.connect(qmp_path)
qmp_stream = qmp.makefile('rb')

def send_qmp(message):
    qmp.sendall((json.dumps(message) + '\n').encode())

def expect_qmp(command):
    # Multiplex the two real sockets: any qtest input before the readiness
    # response is a test failure, even if a QMP request is also pending.
    readable, _, _ = select.select([s, qmp], [], [], 3)
    if s in readable:
        sys.stderr.write('FIXTURE_PREMATURE_QTEST_BEFORE_QMP_READY\n')
        sys.stderr.flush()
        sys.exit(26)
    if qmp not in readable:
        sys.stderr.write('FIXTURE_QMP_REQUEST_TIMEOUT\n')
        sys.stderr.flush()
        sys.exit(27)
    request = json.loads(qmp_stream.readline())
    assert request['execute'] == command and isinstance(request['id'], str)
    return request['id']

send_qmp({'QMP': {'version': {'qemu': {'major': 10, 'minor': 1, 'micro': 0}},
                  'capabilities': []}})
ident = expect_qmp('qmp_capabilities')
if mode in ('qmp-id', 'qmp-error', 'qmp-timeout'):
    sys.stderr.write('FIXTURE_' + mode.upper().replace('-', '_') + '_STDERR\n')
    sys.stderr.flush()
    if mode == 'qmp-id':
        send_qmp({'return': {}, 'id': 'wrong-response-id'})
    if mode == 'qmp-error':
        send_qmp({'error': {'class': 'GenericError', 'desc': 'fixture capability error'}, 'id': ident})
    while True:
        time.sleep(1)
send_qmp({'event': 'RESET', 'data': {}})
send_qmp({'return': {}, 'id': ident})
ident = expect_qmp('query-status')
send_qmp({'event': 'STOP', 'data': {}})
if mode == 'qmp-ready':
    # Deliberately hold only this fixture's status reply. Watch the real qtest
    # socket to catch a runner that mistakes the event/request for readiness.
    if select.select([s], [], [], 0.15)[0]:
        sys.stderr.write('FIXTURE_PREMATURE_QTEST_BEFORE_QMP_READY\n')
        sys.stderr.flush()
        sys.exit(26)
send_qmp({'return': {'running': True, 'status': 'running'}, 'id': ident})
stream = s.makefile('rb')
command = stream.readline()
sys.stderr.write('FIXTURE_' + mode.upper().replace('-', '_') + '_STDERR\n')
sys.stderr.flush()
if mode == 'eof':
    os._exit(24)
if mode in ('protocol', 'ignore-term'):
    s.sendall(b'FAIL fixture-protocol-rejected\n')
if mode == 'qmp-ready':
    assert command == b'writel 0x1601000 0xa57a1234\n'
    s.sendall(b'OK\n')
while True:
    time.sleep(1)
'''


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def make_process(root, name, invalid=False):
    script = root / (name + ".py")
    script.write_text("not an executable format\n" if invalid else
                      "#!" + sys.executable + "\n" + PROCESS_FIXTURE)
    script.chmod(0o755)
    return script


def expect_error(call, required):
    try:
        call()
    except RuntimeError as exc:
        message = str(exc)
        for token in required:
            require(token in message, f"missing diagnostic {token!r}: {message}")
        return message
    raise AssertionError("expected a runner diagnostic exception")


def check_cleaned(q):
    require(q.stream is None and q.conn is None and q.server is None,
            "socket or stream remains open")
    require(q.qmp_conn is None and q.qmp_server is None, "QMP socket remains open")
    require(not q.ready, "closed runner still reports ready")
    require(q.log is None and q.dir is None, "log or temporary directory remains open")
    if q.path is not None:
        require(not q.path.exists(), "socket directory was not removed")
    if q.proc is not None:
        require(q.proc.poll() is not None, "child process remains alive")


def parser_checks():
    # These are pure diagnostic-parser checks. They do not open a socket,
    # run an emulator, or substitute for the mandatory process fixtures.
    def rejected(call, kind, token):
        try:
            call()
        except kind as exc:
            require(token in str(exc), f"expected {token!r}, got {exc}")
            return
        raise AssertionError(f"expected {kind.__name__}")

    decode = runner.QTest.decode_qmp
    require(decode(b'{"return": {}, "id": "cap"}\r\n') == {"return": {}, "id": "cap"},
            "QMP CRLF reply did not decode")
    rejected(lambda: decode(b''), EOFError, 'closed')
    rejected(lambda: decode(b'{}'), ValueError, 'newline')
    rejected(lambda: decode(b' ' * 65536 + b'\n'), ValueError, 'oversized')
    rejected(lambda: decode(b'[]\n'), ValueError, 'object')
    rejected(lambda: decode(b'{broken}\n'), ValueError, 'property name')
    response = runner.QTest.qmp_response
    require(response({'event': 'RESET', 'data': {}}, 'cap') == (False, None), 'event not skipped')
    require(response({'return': {}, 'id': 'cap'}, 'cap') == (True, {}), 'matching reply rejected')
    rejected(lambda: response({'return': {}, 'id': 'other'}, 'cap'), ValueError, 'ID mismatch')
    rejected(lambda: response({'error': {'desc': 'fixture'}, 'id': 'cap'}, 'cap'), RuntimeError, 'fixture')
    rejected(lambda: response({'event': 'STOP', 'id': 'cap'}, 'cap'), ValueError, 'event')
    rejected(lambda: response({'id': 'cap'}, 'cap'), ValueError, 'return value')
    check = runner.QTest.check_qmp_status
    for status in ('running', 'paused', 'prelaunch'):
        check({'status': status, 'running': status == 'running'})
    for status in ({'status': 'preconfig', 'running': False},
                   {'status': 'internal-error', 'running': False},
                   {'status': 'running', 'running': False},
                   {'status': 'running', 'running': 1}, {}):
        rejected(lambda: check(status), ValueError, 'ready machine')
    print('PASS qtest runner diagnostic parser checks (no sockets, QEMU or hardware)', flush=True)


def main():
    count = 0
    parser_checks()

    # Keep a denied transport distinct from a passing diagnostic test. Never
    # replace the real Unix socket with a pretend MMIO/protocol responder.
    try:
        probe = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        probe.close()
    except PermissionError as exc:
        print(f"BLOCKED: qtest runner diagnostic process fixtures need AF_UNIX sockets: {exc}",
              file=sys.stderr, flush=True)
        return 2

    def passed(name):
        nonlocal count
        count += 1
        print(f"PASS qtest runner diagnostics: {name} (process fixture, no QEMU)", flush=True)

    with tempfile.TemporaryDirectory(prefix="pd10-qtest-runner-diagnostics-") as temp:
        root = Path(temp)
        preconnect = make_process(root, "preconnect")
        q = runner.QTest.__new__(runner.QTest)
        start = time.monotonic()
        message = expect_error(lambda: q.__init__(preconnect, root, cards=False),
                               ["command='<startup>'", "exit=23", "FIXTURE_PRECONNECT_EXIT", "argv:"])
        elapsed = time.monotonic() - start
        require(elapsed < 3, f"preconnect exit took {elapsed:.3f}s; should not await 15s deadline")
        require("OLD-LOG-PREFIX-MUST-BE-TRUNCATED" not in message, "stderr tail was not bounded")
        tail = message.split(f"log={q.logpath}:\n", 1)[1]
        require(len(tail.encode()) <= 8192, "stderr tail exceeds 8 KiB")
        require(q.logpath.stat().st_size > 8192, "complete stderr log was truncated")
        require(json.loads(q.argvpath.read_text())["argv"][0] == str(preconnect), "argv not retained")
        check_cleaned(q)
        passed("early pre-connect exit, bounded tail, full log and argv retention")

        ready = make_process(root, "qmp-ready")
        with runner.QTest(ready, root, cards=False) as q:
            require(q.ready, "constructor returned before QMP ready")
            q.write(0x01601000, 0xa57a1234)
            require("FIXTURE_PREMATURE_QTEST" not in q.logpath.read_text(), "qtest preceded QMP ready")
        check_cleaned(q)
        passed("no qtest before QMP greeting, capabilities and status; asynchronous events handled")

        for mode, token in (("qmp-id", "ID mismatch"), ("qmp-error", "fixture capability error")):
            fixture = make_process(root, mode)
            q = runner.QTest.__new__(runner.QTest)
            expect_error(lambda: q.__init__(fixture, root, cards=False),
                         ["command='<startup>'", "QMP qmp_capabilities", token,
                          "FIXTURE_" + mode.upper().replace("-", "_") + "_STDERR"])
            check_cleaned(q)
            passed(f"{mode} fails startup and retains QMP stage and stderr")

        fixture = make_process(root, "qmp-timeout")
        q = runner.QTest.__new__(runner.QTest)
        q.STARTUP_TIMEOUT = 1.0  # Fixture only; production keeps one 15s deadline.
        start = time.monotonic()
        expect_error(lambda: q.__init__(fixture, root, cards=False),
                     ["command='<startup>'", "QMP qmp_capabilities", "TimeoutError",
                      "FIXTURE_QMP_TIMEOUT_STDERR"])
        require(time.monotonic() - start < 5, "QMP startup ignored its deadline")
        check_cleaned(q)
        passed("QMP negotiation shares bounded startup deadline and releases both sockets")

        eof = make_process(root, "eof")
        with runner.QTest(eof, root, cards=False) as q:
            expect_error(lambda: q.read(0x1234),
                         ["command='readl 0x1234'", "EOFError", "process=", "FIXTURE_EOF_STDERR"])
            check_cleaned(q)
        passed("socket then EOF includes command, status and stderr")

        protocol = make_process(root, "protocol")
        with runner.QTest(protocol, root, cards=False) as q:
            expect_error(lambda: q.read(0x4321),
                         ["command='readl 0x4321'", "FAIL fixture-protocol-rejected", "process=",
                          "FIXTURE_PROTOCOL_STDERR"])
            check_cleaned(q)
        passed("protocol FAIL includes command, status and stderr")

        timeout = make_process(root, "timeout")
        with runner.QTest(timeout, root, cards=False) as q:
            # Only this fixture uses a short deadline. Production remains 5s.
            q.COMMAND_TIMEOUT = 0.15
            expect_error(lambda: q.write(0x4321, 1),
                         ["command='writel 0x4321 0x1'", "TimeoutError", "process=",
                          "FIXTURE_TIMEOUT_STDERR"])
            check_cleaned(q)
        passed("command timeout includes diagnostics and reaps child")

        ignoring = make_process(root, "ignore-term")
        with runner.QTest(ignoring, root, cards=False) as q:
            q.TERMINATE_TIMEOUT = 0.15
            expect_error(lambda: q.step(), ["FAIL fixture-protocol-rejected", "FIXTURE_IGNORE_TERM_STDERR"])
            require(q.proc.returncode == -signal.SIGKILL, "unresponsive child was not killed/reaped")
            check_cleaned(q)
        passed("terminate timeout falls back to kill and releases resources")

        bad = make_process(root, "bad-format", invalid=True)
        q = runner.QTest.__new__(runner.QTest)
        expect_error(lambda: q.__init__(bad, root, cards=False),
                     ["command='<startup>'", "OSError", "process=not started"])
        check_cleaned(q)
        require(q.argvpath.is_file() and q.logpath.is_file(), "Popen failure lost diagnostics")
        passed("Popen failure releases listening socket and retains argv")

        summary = make_process(root, "summary")
        out = root / "cli-diagnostics"
        env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
        result = subprocess.run([sys.executable, str(RUNNER), "--qemu", str(summary), "--out", str(out)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=5, env=env)
        require(result.returncode != 0, "preconnect fixture unexpectedly passed the real suite")
        report = json.loads((out / "qtest-results.json").read_text())
        require(not report["suite_complete"] and not report["all_passed"], "incomplete suite reported success")
        require(report["error"] and "FIXTURE_PRECONNECT_EXIT" in report["error"] and
                "exit=23" in report["error"], "startup error absent from qtest-results.json")
        require(report["tests"] == [], "fixture pretended to execute MMIO tests")
        require((out / "none.log").is_file() and (out / "none.argv.json").is_file(),
                "CLI did not retain startup log/argv")
        require("START: qtest process" in result.stdout, "launch START was not printed")
        passed("CLI startup failure saves explicit error JSON and diagnostics")

    print(f"PASS: {count} qtest runner diagnostics checks; no emulator or hardware tests executed.")


if __name__ == "__main__":
    raise SystemExit(main())
