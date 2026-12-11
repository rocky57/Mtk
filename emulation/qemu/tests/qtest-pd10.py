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
    def __init__(self, binary, root, fault="none", cards=True):
        self.dir = tempfile.TemporaryDirectory(prefix="pd10-qt-")
        self.path = Path(self.dir.name)
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.server.bind(str(self.path / "qtest.sock"))
        self.server.listen(1)
        self.server.settimeout(15)
        self.logpath = root / (fault + ("" if cards else "-empty") + ".log")
        self.log = self.logpath.open("wb")
        args = [str(binary), "-machine", "mt6575-pd10", "-accel", "qtest",
                "-display", "none", "-monitor", "none", "-serial", "null", "-nodefaults",
                "-qtest", f"unix:{self.path / 'qtest.sock'}", "-qtest-log", "/dev/null",
                "-d", "guest_errors,unimp", "-global", "pd10-msdc.fault=" + fault]
        if cards:
            for ident, name in (("emmc", "emmc-user.raw"), ("sd", "sd.raw")):
                args += ["-drive", f"if=none,id={ident},file={root / name},format=raw,readonly=on"]
        self.proc = subprocess.Popen(args, stdout=self.log, stderr=subprocess.STDOUT)
        try:
            self.conn, _ = self.server.accept()
            self.conn.settimeout(5)
            self.stream = self.conn.makefile("rwb", buffering=0)
        except BaseException:
            self.proc.terminate()
            self.proc.wait(timeout=10)
            self.log.close()
            self.server.close()
            self.dir.cleanup()
            raise RuntimeError("qtest startup failed: " + self.logpath.read_text(errors="replace"))

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.stream.close()
        self.conn.close()
        self.server.close()
        self.proc.terminate()
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=10)
        self.log.close()
        self.dir.cleanup()

    def command(self, command):
        self.stream.write((command + "\n").encode())
        while True:
            reply = self.stream.readline().decode().strip()
            if reply.startswith("IRQ "):
                continue
            if not reply.startswith("OK"):
                raise RuntimeError(f"qtest {command!r}: {reply!r}; see {self.logpath}")
            return reply.split()[1:]

    def read(self, address):
        return int(self.command(f"readl {address:#x}")[0], 0)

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
        result = self.drain(count * 512)
        require(self.r(INT) & XFER, "transfer did not finish")
        require(not self.r(INT) & (DATCRC | DATTO), "unexpected data error")
        if count > 1:
            require(self.r(STS) & 1, "CMD18 must retain busy until explicit CMD12")
            self.command(12, response=7)
            require(not self.r(STS) & 1 and self.r(PS) & (1 << 16), "CMD12 failed to release card")
        return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--qemu", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()
    binary = args.qemu.resolve(strict=True)
    if not os.access(binary, os.X_OK):
        raise SystemExit("QEMU binary is not executable")
    args.out.mkdir(parents=True, exist_ok=True)
    records = []

    def run(name, fn):
        start = time.monotonic()
        try:
            fn()
        except Exception as exc:
            records.append({"name": name, "status": "FAIL", "error": str(exc)})
            raise
        else:
            records.append({"name": name, "status": "PASS", "seconds": round(time.monotonic() - start, 3)})
            print("PASS:", name, flush=True)

    # Sparse images are temporary and not included in CI artifact uploads.
    with tempfile.TemporaryDirectory(prefix="pd10-media-") as temp:
        root = Path(temp)
        media.create_media(root)
        suite_complete = False
        try:
            with QTest(binary, root) as q:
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
                with QTest(binary, root, fault=fault) as q:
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
            with QTest(binary, root, cards=False) as q:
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
        finally:
            for log in root.glob("*.log"):
                (args.out / log.name).write_bytes(log.read_bytes())
            (args.out / "qtest-results.json").write_text(json.dumps({
                "scope": "QEMU model contract; not physical hardware validation",
                "tests": records, "suite_complete": suite_complete,
                "all_passed": suite_complete and all(t["status"] == "PASS" for t in records)
            }, indent=2) + "\n")
    print(f"PASS: {len(records)} compiled-QEMU contract tests")


if __name__ == "__main__":
    main()
