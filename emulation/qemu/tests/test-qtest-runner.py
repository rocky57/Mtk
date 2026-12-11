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

def terminate(signum, frame):
    if mode == 'shutdown-order':
        # A readable, empty socket means the client closed it before SIGTERM.
        for transport in (s, qmp):
            if select.select([transport], [], [], 0)[0] and not transport.recv(1, socket.MSG_PEEK):
                sys.stderr.write('FIXTURE_TRANSPORT_CLOSED_BEFORE_TERMINATE\n')
                sys.stderr.flush()
                sys.exit(29)
        sys.stderr.write('FIXTURE_SHUTDOWN_SOCKETS_OPEN\n')
    if mode == 'shutdown-glib':
        sys.stderr.write("qemu-system-arm: GLib: g_timer_elapsed: assertion 'timer != NULL' failed\n")
    sys.stderr.write('FIXTURE_TERMINATED\n')
    sys.stderr.flush()
    sys.exit(31 if mode == 'shutdown-exit' else 0)

signal.signal(signal.SIGTERM, terminate)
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
if mode in ('qmp-ready', 'shutdown-order', 'shutdown-exit', 'shutdown-glib'):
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


def cleanup_checks():
    # Exercise the real cleanup method without sockets or an emulator. These
    # resource/process probes assert lifetime ordering, not MMIO behavior.
    count = 0
    transports = ('stream', 'conn', 'server', 'qmp_conn', 'qmp_server')

    class Resource:
        def __init__(self, name, events, error=False, path=None):
            self.name, self.events, self.error, self.path = name, events, error, path
            self.closed = False

        def close(self):
            self.events.append('close:' + self.name)
            self.closed = True
            if self.error:
                raise OSError('fixture resource close failure')

        def cleanup(self):
            self.events.append('cleanup:directory')
            self.path.rmdir()

    class Process:
        pid = 12345

        def __init__(self, events, resources, exit_code, timeout):
            self.events, self.resources = events, resources
            self.exit_code, self.timeout = exit_code, timeout
            self.returncode = None
            self.killed = False

        def poll(self):
            return self.returncode

        def terminate(self):
            self.events.append('terminate')

        def kill(self):
            self.events.append('kill')
            self.killed = True

        def wait(self, timeout):
            self.events.append('wait')
            require(all(not resource.closed for resource in self.resources),
                    'transport was closed before child was reaped')
            if self.timeout and not self.killed:
                raise subprocess.TimeoutExpired('fixture-process', timeout)
            self.returncode = -signal.SIGKILL if self.killed else self.exit_code
            return self.returncode

    def passed(name):
        nonlocal count
        count += 1
        print(f'PASS qtest cleanup: {name} (resource probes, no sockets or QEMU)', flush=True)

    with tempfile.TemporaryDirectory(prefix='pd10-qtest-cleanup-') as temp:
        root = Path(temp)
        serial = 0

        def make(exit_code=0, timeout=False, log=b'', close_error=None):
            nonlocal serial
            serial += 1
            q = runner.QTest.__new__(runner.QTest)
            q.closed, q.ready, q.cleanup_errors = False, True, []
            q.startup_stage, q.args = 'ready', ['fixture-process']
            q.path = root / ('sockets-' + str(serial))
            q.path.mkdir()
            q.logpath = root / (str(serial) + '.log')
            q.logpath.write_bytes(log)
            q.argvpath = q.logpath.with_suffix('.argv.json')
            events, resources = [], []
            for name in transports:
                resource = Resource(name, events, name == close_error)
                setattr(q, name, resource)
                resources.append(resource)
            q.log = Resource('log', events)
            q.dir = Resource('directory', events, path=q.path)
            q.proc = Process(events, resources, exit_code, timeout)
            return q, events

        q, events = make()
        q.close()
        require(events[:2] == ['terminate', 'wait'], f'wrong process order: {events}')
        require(events[2:] == ['close:' + name for name in transports] + ['close:log', 'cleanup:directory'],
                f'resources did not close after reaping: {events}')
        check_cleaned(q)
        before = list(events)
        q.close()
        require(events == before and not q.cleanup_errors, 'cleanup was not idempotent')
        passed('terminate/reap precedes every transport close; repeat close is inert')

        q, events = make(timeout=True)
        expect_error(q.close, ["command='<shutdown>'", 'timed out', 'sending SIGKILL',
                               f'exit={-signal.SIGKILL}', 'expected=0'])
        require(events[:4] == ['terminate', 'wait', 'kill', 'wait'], 'missing bounded kill/reap fallback')
        check_cleaned(q)
        q.close()
        passed('termination timeout kills/reaps before releasing transports and fails shutdown')

        q, events = make(exit_code=19)
        q.proc.returncode = 19
        expect_error(q.close, ['unexpected QEMU exit=19', 'expected=0'])
        require('terminate' not in events, 'terminated a child that already exited')
        check_cleaned(q)
        passed('unexpected prior process exit cannot pass cleanup')

        for critical in (
                b"qemu-system-arm: GLib: g_timer_elapsed: assertion 'timer != NULL' failed\n",
                b'(fixture:1): GLib-GObject-CRITICAL **: g_object_unref: assertion failed\n'):
            q, _ = make(log=critical + b'x' * 10000 + b'\nfixture tail\n')
            expect_error(q.close, ['GLib critical in QEMU log', critical.decode().strip()])
            require('GLib' not in q.stderr_tail(), 'fixture did not exercise full-log scanning')
            require(q.logpath.read_bytes().startswith(critical), 'critical was filtered from retained log')
            check_cleaned(q)
        passed('GLib critical fails exit=0 even outside diagnostic tail; log remains complete')

        q, _ = make(log=b'GLib-WARNING: fixture ordinary warning\nunsupported DMA: expected model error\n')
        q.close()
        require(not q.cleanup_errors, 'ordinary model/warning output became a false critical')
        check_cleaned(q)
        passed('ordinary warning and expected model diagnostic remain diagnostic output')

        q, _ = make(exit_code=31, close_error='conn')
        primary = AssertionError('fixture original card assertion')
        try:
            with q:
                raise primary
        except AssertionError as exc:
            require(exc is primary and str(exc) == 'fixture original card assertion',
                    'cleanup replaced or rewrote the primary assertion')
            notes = '\n'.join(getattr(exc, '__notes__', []))
            require('unexpected QEMU exit=31' in notes and 'fixture resource close failure' in notes,
                    'primary assertion lost cleanup diagnosis')
        else:
            raise AssertionError('context manager suppressed the original assertion')
        check_cleaned(q)
        passed('original assertion survives failed exit and socket close; remaining resources released')

        q, events = make(timeout=True)
        failure = q.failure('fixture-command', TimeoutError('fixture original command deadline'))
        require('TimeoutError: fixture original command deadline' in str(failure) and
                'sending SIGKILL' in str(failure) and 'expected=0' in str(failure),
                'command diagnostic lost its original failure or cleanup evidence')
        before = list(events)
        q.__exit__(RuntimeError, failure, None)
        require(events == before and not getattr(failure, '__notes__', []),
                'command cleanup was repeated or diagnostic duplicated')
        check_cleaned(q)
        passed('command failure retains cleanup evidence once; subsequent context exit is inert')

    print(f'PASS: {count} qtest cleanup checks without sockets; process fixtures remain mandatory.', flush=True)


def main():
    count = 0
    parser_checks()
    cleanup_checks()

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

        order = make_process(root, 'shutdown-order')
        with runner.QTest(order, root, cards=False) as q:
            q.write(0x01601000, 0xa57a1234)
        require('FIXTURE_SHUTDOWN_SOCKETS_OPEN' in q.logpath.read_text(),
                'child did not observe both live transports at SIGTERM')
        require(q.proc.returncode == 0, 'order fixture did not shut down successfully')
        check_cleaned(q)
        passed('child observes both transports open at SIGTERM; parent reaps before closing')

        for mode, token in (('shutdown-exit', 'unexpected QEMU exit=31'),
                            ('shutdown-glib', 'GLib critical in QEMU log')):
            fixture = make_process(root, mode)

            def finish():
                nonlocal q
                with runner.QTest(fixture, root, cards=False) as q:
                    q.write(0x01601000, 0xa57a1234)

            expect_error(finish, ["command='<shutdown>'", token, 'FIXTURE_TERMINATED'])
            check_cleaned(q)
            passed(f'{mode} after successful command fails context exit and retains diagnostics')

        fixture = make_process(root, 'shutdown-exit')
        primary = AssertionError('fixture original MMIO assertion')
        try:
            with runner.QTest(fixture, root, cards=False) as q:
                q.write(0x01601000, 0xa57a1234)
                raise primary
        except AssertionError as exc:
            require(exc is primary, 'shutdown failure replaced the test assertion')
            require('unexpected QEMU exit=31' in '\n'.join(getattr(exc, '__notes__', [])),
                    'original test assertion lost the shutdown diagnostic')
        else:
            raise AssertionError('test assertion was suppressed')
        check_cleaned(q)
        passed('real child shutdown failure is attached to the original test assertion')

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
