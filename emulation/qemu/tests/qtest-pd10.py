#!/usr/bin/env python3
"""Exercise the compiled QEMU device models via its real qtest protocol.

No fake qtest fallback. Missing QEMU is an error. This validates model contracts,
not MT6575 silicon, radio, SGX, or the Linux guest (tested separately).
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time

HERE = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("pd10_media", HERE / "make-media.py")
media = importlib.util.module_from_spec(spec)
spec.loader.exec_module(media)

CFG, PS, INT, INTEN, FIFO, TX, RX = 0, 8, 12, 16, 20, 24, 28
CMD, ARG, STS, RESP, BLKNUM = 0x34, 0x38, 0x3c, 0x40, 0x50
CMDOK, CMDTO, XFER, DATTO, DATCRC = 1 << 8, 1 << 9, 1 << 12, 1 << 14, 1 << 15
EMMC, SD, GPT, SYSIRQ, UART = 0xc1220000, 0xc1230000, 0xc1002000, 0xc0009050, 0xc100c000


def require(condition, message):
    if not condition:
        raise AssertionError(message)


class QTest:
    STARTUP_TIMEOUT = 15.0
    COMMAND_TIMEOUT = 5.0
    ACCEPT_POLL = 0.1
    TERMINATE_TIMEOUT = 2.0
    STDERR_TAIL_BYTES = 8192

    def __init__(self, binary, root, fault="none", cards=True, log_root=None,
                 wifi_fault="none", wifi_loopback=False, label=None):
        # All resources exist as attributes before the first fallible operation.
        # Logs/argv live outside the disposable socket directory.
        self.dir = self.server = self.conn = self.stream = self.log = self.proc = None
        self.qmp_server = self.qmp_conn = None
        self.qmp_buffer = b""
        self.path = None
        self.args = []
        self.cleanup_errors = []
        self.closed = False
        self.ready = False
        self.startup_stage = "prepare resources"
        stem = label or (fault + ("" if cards else "-empty"))
        self.logpath = (log_root or root) / (stem + ".log")
        self.argvpath = self.logpath.with_suffix(".argv.json")
        try:
            self.dir = tempfile.TemporaryDirectory(prefix="pd10-qt-")
            self.path = Path(self.dir.name)
            self.logpath.parent.mkdir(parents=True, exist_ok=True)
            self.log = self.logpath.open("wb")
            self.args = [str(binary), "-machine", "mt6575-pd10", "-accel", "qtest",
                         "-display", "none", "-monitor", "none", "-serial", "null", "-nodefaults",
                         "-qtest", f"unix:{self.path / 'qtest.sock'}", "-qtest-log", "/dev/null",
                         "-chardev", f"socket,path={self.path / 'qmp.sock'},id=pd10-qmp",
                         "-mon", "chardev=pd10-qmp,mode=control",
                         "-d", "guest_errors,unimp", "-global", "pd10-msdc.fault=" + fault]
            self.args += ["-global", "pd10-msdc.wifi-fault=" + wifi_fault,
                          "-global", "pd10-msdc.wifi-loopback=" + ("on" if wifi_loopback else "off")]
            if cards:
                for ident, name in (("emmc", "emmc-user.raw"), ("sd", "sd.raw")):
                    self.args += ["-drive", f"if=none,id={ident},file={root / name},format=raw,readonly=on"]
            self.argvpath.write_text(json.dumps({"argv": self.args}, indent=2) + "\n")
            print(f"START: qtest process fault={fault} cards={cards}; argv={self.argvpath}", flush=True)
            self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.server.bind(str(self.path / "qtest.sock"))
            self.server.listen(1)
            self.qmp_server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.qmp_server.bind(str(self.path / "qmp.sock"))
            self.qmp_server.listen(1)
            self.startup_stage = "launch emulator"
            self.proc = subprocess.Popen(self.args, stdin=subprocess.DEVNULL,
                                         stdout=self.log, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + self.STARTUP_TIMEOUT
            self.conn = self.accept_connection(self.server, deadline, "qtest connection")
            self.qmp_conn = self.accept_connection(self.qmp_server, deadline, "QMP connection")
            self.conn.settimeout(self.COMMAND_TIMEOUT)
            self.stream = self.conn.makefile("rwb", buffering=0)
            self.qmp_ready(deadline)
        except BaseException as exc:
            if isinstance(exc, (KeyboardInterrupt, SystemExit)):
                self.close(check=False)
                raise
            raise self.failure("<startup>", exc) from exc

    def accept_connection(self, server, deadline, stage):
        self.startup_stage = stage
        while True:
            if self.proc.poll() is not None:
                raise RuntimeError(f"emulator exited before {stage}")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"startup deadline expired waiting for {stage}")
            server.settimeout(min(self.ACCEPT_POLL, remaining))
            try:
                conn, _ = server.accept()
                return conn
            except socket.timeout:
                continue

    @staticmethod
    def decode_qmp(raw):
        if not raw:
            raise EOFError("QMP socket closed before a reply")
        if len(raw) > 65536 or not raw.endswith(b"\n"):
            raise ValueError("QMP reply is oversized or has no terminating newline")
        reply = json.loads(raw.decode("utf-8"))
        if not isinstance(reply, dict):
            raise ValueError("QMP reply must be a JSON object")
        return reply

    def read_qmp(self, deadline):
        # recv() with an absolute deadline also bounds partial/trickled lines;
        # a file object's readline timeout only bounds each underlying read.
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("startup deadline expired waiting for QMP")
            newline = self.qmp_buffer.find(b"\n")
            if newline >= 0:
                raw, self.qmp_buffer = self.qmp_buffer[:newline + 1], self.qmp_buffer[newline + 1:]
                return self.decode_qmp(raw)
            if len(self.qmp_buffer) > 65536:
                raise ValueError("QMP reply is oversized or has no terminating newline")
            self.qmp_conn.settimeout(remaining)
            chunk = self.qmp_conn.recv(4096)
            if not chunk:
                raise EOFError("QMP socket closed before a complete reply")
            self.qmp_buffer += chunk

    @staticmethod
    def qmp_response(reply, ident):
        if "event" in reply:
            if not isinstance(reply["event"], str) or any(k in reply for k in ("id", "return", "error")):
                raise ValueError("malformed asynchronous QMP event")
            return False, None
        if reply.get("id") != ident:
            raise ValueError(f"QMP response ID mismatch: expected {ident!r}, got {str(reply.get('id'))[:256]!r}")
        if "error" in reply:
            raise RuntimeError(f"QMP {ident}: {json.dumps(reply['error'])[:1024]}")
        if "return" not in reply:
            raise ValueError(f"QMP {ident}: response has no return value")
        return True, reply["return"]

    def qmp_command(self, command, ident, deadline):
        self.startup_stage = f"QMP {command}"
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError(f"startup deadline expired before {command}")
        self.qmp_conn.settimeout(remaining)
        self.qmp_conn.sendall((json.dumps({"execute": command, "id": ident}) + "\n").encode())
        while True:
            matched, result = self.qmp_response(self.read_qmp(deadline), ident)
            if matched:
                return result

    @staticmethod
    def check_qmp_status(status):
        if (not isinstance(status, dict) or type(status.get("running")) is not bool or
                status.get("status") not in ("running", "paused", "prelaunch") or
                status["running"] != (status["status"] == "running")):
            raise ValueError(f"QMP query-status did not report a ready machine: {str(status)[:1024]}")

    def qmp_ready(self, deadline):
        # QEMU opens qtest before machine initialization. Its official libqtest
        # negotiates QMP before tests; a connection or greeting alone is not a
        # readiness barrier. Wait for in-band responses from the main loop.
        self.startup_stage = "QMP greeting"
        greeting = self.read_qmp(deadline).get("QMP")
        if (not isinstance(greeting, dict) or not isinstance(greeting.get("version"), dict) or
                not isinstance(greeting.get("capabilities"), list)):
            raise ValueError("missing or malformed QMP greeting")
        self.qmp_command("qmp_capabilities", "pd10-capabilities", deadline)
        status = self.qmp_command("query-status", "pd10-status", deadline)
        self.check_qmp_status(status)
        self.ready = True
        self.startup_stage = "ready"
        print(f"READY: QMP negotiation and query-status complete ({status['status']})", flush=True)

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, traceback):
        already_closed = self.closed
        self.close(check=exc is None)
        if exc is not None and not already_closed and self.cleanup_errors:
            # Keep the original assertion/exception and traceback. Command
            # failures already include cleanup diagnostics from failure().
            note = (f"qtest cleanup={self.cleanup_errors!r}; after_cleanup={self.process_status()}; "
                    f"log={self.logpath}\n{self.stderr_tail() or '<empty>'}")
            if hasattr(exc, "add_note"):
                exc.add_note(note)
            else:
                exc.__notes__ = [*getattr(exc, "__notes__", []), note]

    def process_status(self):
        if self.proc is None:
            return "not started"
        code = self.proc.poll()
        return f"running pid={self.proc.pid}" if code is None else f"exit={code} pid={self.proc.pid}"

    def stderr_tail(self):
        try:
            with self.logpath.open("rb") as log:
                log.seek(0, os.SEEK_END)
                log.seek(max(0, log.tell() - self.STDERR_TAIL_BYTES))
                return log.read(self.STDERR_TAIL_BYTES).decode("utf-8", errors="replace")
        except OSError as exc:
            return f"<log unavailable: {exc}>"

    def failure(self, command, exc):
        status = self.process_status()
        # Stop/reap first so an exit message already in flight reaches the log.
        # Preserve the status at failure separately from the cleanup signal.
        self.close(check=False)
        cleanup = f"; cleanup={self.cleanup_errors!r}" if self.cleanup_errors else ""
        return RuntimeError(
            f"qtest command={command!r}: {type(exc).__name__}: {exc}; "
            f"startup_stage={self.startup_stage!r}; "
            f"process={status}; after_cleanup={self.process_status()}{cleanup}\n"
            f"argv: {json.dumps(self.args)}\n"
            f"argv JSON: {self.argvpath}\n"
            f"stderr/stdout tail (at most {self.STDERR_TAIL_BYTES} bytes), log={self.logpath}:\n"
            f"{self.stderr_tail() or '<empty>'}")

    def close(self, check=True):
        # Cleanup is idempotent and each resource is independent: an exception
        # closing one socket cannot skip process termination or log retention.
        if self.closed:
            return
        self.closed = True
        self.ready = False
        # Match QEMU's libqtest: stop/reap before closing either transport.
        # Closing qtest first gives QEMU 10.1 two CHR_EVENT_CLOSED callbacks
        # (socket EOF, then chardev finalization), the latter with no log timer.
        if self.proc is not None:
            try:
                if self.proc.poll() is None:
                    self.proc.terminate()
                self.proc.wait(timeout=self.TERMINATE_TIMEOUT)
            except subprocess.TimeoutExpired:
                self.cleanup_errors.append(
                    f"terminate timed out after {self.TERMINATE_TIMEOUT}s; sending SIGKILL")
                try:
                    self.proc.kill()
                    self.proc.wait(timeout=self.TERMINATE_TIMEOUT)
                except Exception as exc:
                    self.cleanup_errors.append(f"kill/reap: {exc}")
            except Exception as exc:
                self.cleanup_errors.append(f"terminate/reap: {exc}")
                try:
                    if self.proc.poll() is None:
                        self.proc.kill()
                    self.proc.wait(timeout=self.TERMINATE_TIMEOUT)
                except Exception as final:
                    self.cleanup_errors.append(f"fallback kill/reap: {final}")
            code = self.proc.poll()
            if code is None:
                self.cleanup_errors.append("QEMU remains running after cleanup")
            elif code != 0:
                self.cleanup_errors.append(f"unexpected QEMU exit={code}; expected=0")
        for attr in ("stream", "conn", "server", "qmp_conn", "qmp_server"):
            resource = getattr(self, attr)
            if resource is not None:
                try:
                    resource.close()
                except Exception as exc:
                    self.cleanup_errors.append(f"{attr}: {exc}")
                finally:
                    setattr(self, attr, None)
        if self.log is not None:
            try:
                self.log.close()
            except Exception as exc:
                self.cleanup_errors.append(f"log: {exc}")
            finally:
                self.log = None
        if self.dir is not None:
            try:
                self.dir.cleanup()
            except Exception as exc:
                self.cleanup_errors.append(f"socket directory: {exc}")
            finally:
                self.dir = None
        # GLib criticals need not make QEMU exit nonzero. Inspect the complete
        # retained log after reaping, not only its bounded diagnostic tail.
        try:
            with self.logpath.open("rb") as log:
                for line in log:
                    if b"GLib" in line and (b"CRITICAL" in line or
                            (b"assertion" in line and b"failed" in line)):
                        self.cleanup_errors.append(
                            "GLib critical in QEMU log: " + line[:1024].decode("utf-8", errors="replace").strip())
                        break
        except OSError as exc:
            self.cleanup_errors.append(f"read QEMU log after cleanup: {exc}")
        if check and self.cleanup_errors:
            raise self.failure("<shutdown>", RuntimeError("QEMU shutdown verification failed"))

    def command(self, command):
        try:
            if not self.ready:
                raise RuntimeError("qtest command attempted before QMP readiness")
            deadline = time.monotonic() + self.COMMAND_TIMEOUT
            self.conn.settimeout(self.COMMAND_TIMEOUT)
            self.conn.sendall((command + "\n").encode())
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("qtest reply deadline expired")
                self.conn.settimeout(remaining)
                raw = self.stream.readline(65537)
                if not raw:
                    raise EOFError("qtest socket closed before a reply")
                if len(raw) > 65536 or not raw.endswith(b"\n"):
                    raise ValueError("qtest reply is oversized or has no terminating newline")
                reply = raw.decode("utf-8").strip()
                if reply.startswith("IRQ "):
                    continue
                words = reply.split()
                if not words or words[0] != "OK":
                    suffix = " [truncated]" if len(reply) > 1024 else ""
                    raise ValueError(f"qtest protocol reply {reply[:1024]!r}{suffix}")
                return words[1:]
        except Exception as exc:
            raise self.failure(command, exc) from exc

    def read(self, address):
        command = f"readl {address:#x}"
        words = self.command(command)
        try:
            if len(words) != 1:
                raise ValueError(f"readl expected one value, got {words!r}")
            return int(words[0], 0)
        except ValueError as exc:
            raise self.failure(command, exc) from exc

    def write(self, address, value):
        self.command(f"writel {address:#x} {value:#x}")

    def step(self, ns=1_000_000):
        self.command(f"clock_step {ns}")


class Card:
    def __init__(self, q, base, emmc=False):
        self.q, self.base, self.emmc = q, base, emmc

    def r(self, reg):
        return self.q.read(self.base + reg)

    def w(self, reg, value):
        self.q.write(self.base + reg, value)

    def command(self, opcode, arg=0, response=1, blocks=0, blksz=512, check=True, write=False):
        self.w(INT, 0xffffffff)
        self.w(BLKNUM, blocks or 1)
        self.w(ARG, arg)
        raw = opcode | (response << 7)
        if blocks:
            raw |= (1 << (12 if blocks > 1 else 11)) | (blksz << 16)
            if write:
                raw |= 1 << 13
        if opcode == 12:
            raw |= 1 << 14
        self.w(CMD, raw)
        self.q.step()
        status = self.r(INT)
        if check:
            require(status & CMDOK and not status & CMDTO,
                    f"CMD{opcode}: expected CMDRDY, got {status:#x}")
        return status

    def setup(self):
        self.w(CFG, 1 | 4 | 8 | 16)
        self.q.step()
        require(not self.r(CFG) & 4, "host reset did not complete")
        self.w(CFG, 1 | 2 | 8 | 16 | (123 << 8))
        self.q.step()
        require(self.r(CFG) & (1 << 7), "clock failed to stabilize")
        self.command(0, response=0)
        if self.emmc:
            self.command(1, 0x40ff8000, response=3)
        else:
            self.command(8, 0x1aa)
            require(self.r(RESP) == 0x1aa, "CMD8 echo")
            self.command(55)
            self.command(41, 0x40ff8000, response=3)
        require(self.r(RESP) & (1 << 31), "card OCR not ready")
        self.command(2, response=2)
        require(any(self.r(RESP + 4 * i) for i in range(4)), "empty CID")
        self.command(3, 0x10000 if self.emmc else 0)
        self.rca = 0x10000 if self.emmc else self.r(RESP) & 0xffff0000
        require(self.rca, "empty RCA")
        self.command(9, self.rca, response=2)
        self.command(7, self.rca, response=7)
        self.command(13, self.rca)
        require((self.r(RESP) >> 9) & 15 == 4, "card not in TRAN state")

    def drain(self, maximum):
        data = bytearray()
        for _ in range(maximum + 10):
            available = self.r(FIFO) & 255
            require(available <= 128, "FIFO exceeds physical 128-byte capacity")
            if not available:
                if self.r(INT) & (XFER | DATTO | DATCRC):
                    break
                self.q.step(1_000)
                continue
            for _ in range(min(available // 4, (maximum - len(data)) // 4)):
                data += struct.pack("<I", self.r(RX))
            if len(data) >= maximum:
                break
        return bytes(data)

    def read_blocks(self, start, count):
        self.command(17 if count == 1 else 18, start, blocks=count)
        require(not self.r(RESP) & 0xffffe000, "read command returned an R1 error")
        result = self.drain(count * 512)
        require(self.r(INT) & XFER, "transfer did not finish")
        require(not self.r(INT) & (DATCRC | DATTO), "unexpected data error")
        if count > 1:
            require(self.r(STS) & 1, "CMD18 must retain busy until explicit CMD12")
            self.command(12, response=7)
            require(not self.r(RESP) & 0xffffe000, "normal STOP returned an R1 error")
            require(not self.r(STS) & 1 and self.r(PS) & (1 << 16), "CMD12 failed to release card")
        return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--qemu", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    records = []
    suite_complete = False
    suite_error = None

    def run(name, fn):
        print("START:", name, flush=True)
        start = time.monotonic()
        try:
            fn()
        except Exception as exc:
            records.append({"name": name, "status": "FAIL", "error": str(exc)})
            raise
        else:
            records.append({"name": name, "status": "PASS", "seconds": round(time.monotonic() - start, 3)})
            print("PASS:", name, flush=True)

    # Sparse images are temporary. Diagnostics are written directly to --out,
    # so a failure before any named test still leaves logs and an explicit error.
    try:
        binary = args.qemu.resolve(strict=True)
        if not os.access(binary, os.X_OK):
            raise RuntimeError("QEMU binary is not executable")
        with tempfile.TemporaryDirectory(prefix="pd10-media-") as temp:
            root = Path(temp)
            media.create_media(root)
            with QTest(binary, root, log_root=args.out) as q:
                def basic():
                    q.write(0x01601000, 0xa57a1234)
                    require(q.read(0x01601000) == 0xa57a1234, "RAM base mapping")
                    q.write(SYSIRQ + 4, 1 << (57 - 32))
                    require(q.read(SYSIRQ + 4) == 1 << (57 - 32), "SYSIRQ polarity register")
                    require(q.read(UART + 5 * 4) & 0x60 == 0x60, "UART THRE/TEMT")
                run("RAM/SYSIRQ/UART register access", basic)
                for base, is_emmc in ((EMMC, True), (SD, False)):
                    card = Card(q, base, is_emmc)
                    prefix = "eMMC" if is_emmc else "SDHC"
                    run(prefix + " initialization", card.setup)
                    def read_check(card=card):
                        require(card.read_blocks(0, 1) == media.pattern(0), "LBA0 payload mismatch")
                        require(card.read_blocks(7936, 16) == b"".join(media.pattern(x) for x in range(7936, 7952)),
                                "USER-only LBA7936 multiblock payload mismatch")
                        require(card.read_blocks(7000, 1) == bytes(512), "unwritten USER sector should be zero")
                    run(prefix + " CMD17/CMD18/explicit CMD12 + USER offset", read_check)
                    if is_emmc:
                        def ext():
                            card.command(8, blocks=1)
                            data = card.drain(512)
                            require(len(data) == 512, "short EXT_CSD")
                            require(data[192] == 5, "EXT_CSD revision")
                            require(int.from_bytes(data[212:216], "little") == 7634944, "USER geometry")
                            require(data[226] == 8 and data[168] == 1, "boot/RPMB geometry")
                        run("eMMC EXT_CSD profile", ext)
                    def w1c(card=card):
                        card.command(17, 0, blocks=1)
                        card.drain(512)
                        require(card.r(INT) & (CMDOK | XFER) == CMDOK | XFER, "missing independent statuses")
                        card.w(INT, CMDOK)
                        require(card.r(INT) & XFER and not card.r(INT) & CMDOK, "W1C cleared unrelated status")
                        card.w(INT, XFER)
                        require(not card.r(INT) & XFER, "W1C failed")
                    run(prefix + " W1C status isolation", w1c)
                    def rejected(card=card, is_emmc=is_emmc):
                        sectors = 7634944 if is_emmc else 67108864 // 512
                        card.command(17, sectors, blocks=1)
                        require(card.r(RESP) & (1 << 31), "out-of-range command was accepted")
                        require(not card.r(INT) & XFER, "out-of-range transfer falsely completed")
                        card.command(24, 0, blocks=1, write=True)
                        require(card.r(RESP) & (1 << 26), "read-only backend accepted a write")
                        require(not card.r(INT) & XFER, "read-only write falsely completed")
                        card.w(CFG, card.r(CFG) & ~(1 << 3))
                        card.command(17, 0, blocks=1)
                        card.w(0x98, 1)  # BASIC DMA start: explicitly unsupported.
                        require(card.r(INT) & DATTO and not card.r(INT) & XFER,
                                "unsupported DMA reported success")
                        require(not card.r(0x9c) & 1, "absent DMA engine reports ACTIVE")
                    run(prefix + " bounds/write-protection/unsupported DMA", rejected)
                def timer():
                    # GPT2 free-running counter at13MHz, GPT1 compare + IRQ ACK.
                    q.write(GPT + 0x24, 0)
                    q.write(GPT + 0x20, 0x33)
                    q.step(1_000_000)
                    count = q.read(GPT + 0x28)
                    require(12990 <= count <= 13010, f"GPT2 elapsed ticks: {count}")
                    q.write(GPT + 0x10, 2)
                    q.write(GPT + 0x14, 0)
                    q.write(GPT + 0x1c, 13000)
                    q.write(GPT, 1)
                    q.write(GPT + 0x10, 1)
                    q.step(2_000_000)
                    require(q.read(GPT + 4) & 1, "GPT1 compare did not set pending")
                    q.write(GPT + 8, 1)
                    require(not q.read(GPT + 4) & 1, "GPT IRQ ACK failed")
                run("GPT free-running clocksource and compare/ACK", timer)
            for fault in ("cmd-timeout", "read-crc", "short-read", "cmd12-busy", "clock-timeout"):
                with QTest(binary, root, fault=fault, log_root=args.out) as q:
                    card = Card(q, SD)
                    def inject(fault=fault):
                        if fault == "clock-timeout":
                            card.w(CFG, 1 | 2 | 8 | (123 << 8))
                            q.step(1_000_000_000)
                            require(not card.r(CFG) & (1 << 7), "clock fault ignored")
                            return
                        card.setup()
                        status = card.command(18 if fault == "cmd12-busy" else 17, 7936,
                                              blocks=2 if fault == "cmd12-busy" else 1, check=False)
                        if fault == "cmd-timeout":
                            require(status & CMDTO and not status & CMDOK, "command timeout fault ignored")
                            require(not status & XFER, "timeout falsely reports transfer success")
                            return
                        require(status & CMDOK, "data fault broke command response")
                        data = card.drain(1024 if fault == "cmd12-busy" else 512)
                        if fault == "read-crc":
                            require(len(data) == 512 and card.r(INT) & DATCRC, "late CRC fault missing")
                        elif fault == "short-read":
                            require(0 < len(data) < 512 and card.r(INT) & XFER, "short transfer fault missing")
                        else:
                            require(len(data) == 1024, "multiblock before stop failed")
                            card.command(12, response=7)
                            q.step(2_000_000_000)
                            require(card.r(STS) & 1 and not card.r(PS) & (1 << 16), "stuck CMD12 busy fault missing")
                            card.command(0, response=0)
                            require(not card.r(STS) & 1, "CMD0 did not reset stuck busy")
                    run("injected " + fault, inject)
            with QTest(binary, root, fault="sd-stop-range", log_root=args.out) as q:
                card = Card(q, SD)
                def stop_range():
                    card.setup()
                    # The profile does not make an invalid requested extent legal.
                    card.command(18, 67108864 // 512 - 1, blocks=2)
                    require(card.r(RESP) & (1 << 31), "invalid CMD18 extent was accepted")
                    require(not card.r(INT) & XFER, "invalid extent falsely transferred data")
                    card.command(18, 7936, blocks=8)
                    require(card.r(RESP) == 0x900, "CMD18 did not preserve its TRAN response")
                    data = card.drain(4096)
                    require(data == b"".join(media.pattern(x) for x in range(7936, 7944)),
                            "STOP-range profile changed or truncated valid data")
                    require(card.r(INT) & XFER and not card.r(INT) & (DATCRC | DATTO),
                            "STOP-range profile introduced a data error")
                    require(card.r(STS) & 1, "CMD18 did not await explicit STOP")
                    card.command(12, response=7)
                    require(card.r(RESP) == 0x80000b00, "recorded STOP-only OUT_OF_RANGE missing")
                    require(not card.r(STS) & 1 and card.r(PS) & (1 << 16),
                            "STOP-range profile did not release normal busy")
                    card.command(13, card.rca)
                    require(card.r(RESP) == 0x900, "STOP status leaked into subsequent CMD13")
                    require(card.read_blocks(7936, 8) == data, "STOP-range profile was not one-shot")
                run("SD valid CMD18 / isolated STOP OUT_OF_RANGE / one-shot status", stop_range)
            with QTest(binary, root, cards=False, log_root=args.out) as q:
                card = Card(q, SD)
                def no_card():
                    card.w(CFG, 1 | 2 | 8 | (123 << 8))
                    q.step()
                    require(card.r(CFG) & (1 << 7), "absent-card host clock was not ready")
                    require(card.r(PS) & 2, "card detect claims a missing backend is present")
                    require(card.command(17, blocks=1, check=False) & CMDTO,
                            "absent card reported success")
                run("no backend means no card", no_card)
            suite_complete = True
    except BaseException as exc:
        suite_error = f"{type(exc).__name__}: {exc}"
        if getattr(exc, "__notes__", None):
            suite_error += "\n" + "\n".join(exc.__notes__)
        print("ERROR:", suite_error, flush=True)
        raise
    finally:
        (args.out / "qtest-results.json").write_text(json.dumps({
            "scope": "QEMU model contract; not physical hardware validation",
            "tests": records, "suite_complete": suite_complete,
            "error": suite_error,
            "all_passed": suite_complete and suite_error is None and
                          all(t["status"] == "PASS" for t in records)
        }, indent=2) + "\n")
    print(f"PASS: {len(records)} compiled-QEMU contract tests")


if __name__ == "__main__":
    main()
