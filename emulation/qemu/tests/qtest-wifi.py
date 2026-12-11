#!/usr/bin/env python3
"""Real-QEMU tests of MSDC3 + MT6620 SDIO/HIF; no RF or AP emulation."""
import argparse
import binascii
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('pd10_qtest', HERE / 'qtest-pd10.py')
qt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(qt)
require = qt.require
WIFI = 0xc1240000
R5_ERRORS = 0xcb00
READY = 1 << 21
FW_SIZE = 159280
FW_BASE = 0x10008000


class Wifi(qt.Card):
    def __init__(self, q):
        super().__init__(q, WIFI)

    def setup(self):
        self.w(qt.CFG, 1 | 2 | 8 | (123 << 8))
        self.q.step()
        require(self.r(qt.CFG) & 128, 'SDIO host clock')
        require(not self.r(qt.PS) & 2, 'missing SDIO function')
        self.command(0, response=0)
        self.command(5, response=3)
        require(self.r(qt.RESP) == 0x90ff8000, 'R4 IO-only/one-function/OCR')
        self.command(5, 0x00ff8000, response=3)
        self.command(3)
        require(self.r(qt.RESP) == 0x10000, 'SDIO RCA')
        self.command(7, 0x10000, response=7)

    def direct(self, addr, value=None, fn=0, raw=False, check=True):
        arg = (fn << 28) | (addr << 9) | ((1 << 27) if raw else 0)
        if value is not None:
            arg |= (1 << 31) | value
        self.command(52, arg)
        r5 = self.r(qt.RESP)
        if check:
            require(not r5 & R5_ERRORS, f'CMD52 R5={r5:#x} addr={addr:#x} fn={fn}')
        return r5

    def enable(self):
        self.direct(2, 2)
        require(self.direct(3) == 2, 'function readiness')
        self.direct(0x110, 0)
        self.direct(0x111, 1)
        require(self.direct(0x110) == 0 and self.direct(0x111) == 1, '256-byte FBR block size')

    def start53(self, addr, length, write=False, inc=False, check=True):
        block = 256 if length > 512 else length
        blocks = length // 256 if length > 512 else 1
        require(length > 0 and (length <= 512 or length % 256 == 0), 'bad test transfer geometry')
        arg = (1 << 28) | (addr << 9) | ((1 << 31) if write else 0) | ((1 << 26) if inc else 0)
        arg |= ((1 << 27) | blocks) if length > 512 else (length & 511)
        self.w(qt.INT, 0xffffffff)
        self.w(qt.ARG, arg)
        self.w(qt.BLKNUM, blocks)
        raw = 53 | (1 << 7) | ((1 << 12) if blocks > 1 else (1 << 11)) | (block << 16)
        self.w(qt.CMD, raw | ((1 << 13) if write else 0))
        self.q.step()
        require(self.r(qt.INT) & qt.CMDOK, 'CMD53 command did not complete')
        r5 = self.r(qt.RESP)
        if check:
            require(not r5 & R5_ERRORS, f'CMD53 R5={r5:#x} addr={addr:#x} length={length}')
        return r5

    def write_data(self, data, check=True):
        sent = 0
        for _ in range(len(data) * 2 + 20):
            available = 128 - ((self.r(qt.FIFO) >> 16) & 255)
            n = min(available, len(data) - sent)
            while n:
                width = 4 if n >= 4 else 1
                self.q.command(f'write{"l" if width == 4 else "b"} {self.base + qt.TX:#x} '
                               f'{int.from_bytes(data[sent:sent + width], "little"):#x}')
                sent += width
                n -= width
            self.q.step(1000)
            if sent == len(data):
                break
        require(sent == len(data), 'PIO write bounded completion')
        if check:
            require(self.r(qt.INT) & qt.XFER, 'CMD53 missing transfer completion')
            require(not self.r(qt.INT) & (qt.DATTO | qt.DATCRC), 'CMD53 data error')
            require(not self.r(qt.STS) & 1, 'CMD53 incorrectly needs CMD12')

    def write_port(self, data, check=True):
        self.start53(0x28, len(data), write=True)
        self.write_data(data, check=check)

    def read_port(self, length):
        self.start53(0x30, length)
        data = self.drain(length)
        require(len(data) == length and self.r(qt.INT) & qt.XFER, 'short RX transfer')
        require(not self.r(qt.INT) & (qt.DATTO | qt.DATCRC), 'RX transfer error')
        return data

    def read_reg(self, addr):
        self.start53(addr, 4, inc=True)
        data = self.drain(4)
        require(len(data) == 4, 'short HIF register')
        return int.from_bytes(data, 'little')

    def write_reg(self, addr, value):
        self.start53(addr, 4, write=True, inc=True)
        self.write_data(struct.pack('<I', value))

    def own(self):
        self.write_reg(4, 0x200)
        require(self.read_reg(4) & 0x100, 'driver ownership not granted')

    def firmware(self, ready=True):
        self.own()
        for seq, off in enumerate(range(0, FW_SIZE, 2048), 1):
            self.write_port(fw_packet(off, seq))
            require(self.read_reg(0x48) & 0xffff == 8, 'missing firmware ACK')
            require(self.read_port(8) == bytes([8, 0, 1, seq, 0, 0, 0, 0]), 'firmware ACK bytes/sequence/status')
            require(not self.read_reg(0) & READY, 'premature firmware READY')
            if seq % 8 == 0:
                require(self.read_reg(0x20) & 255 == 8, 'firmware credit returns')
        self.write_port(struct.pack('<H2xBB2xII', 16, 2, seq + 1, 0, 0))
        require(bool(self.read_reg(0) & READY) == ready, 'firmware READY state mismatch')


def fw_packet(off=0, seq=1):
    payload = bytes((off // 2048 + j * 7) & 255 for j in range(min(2048, FW_SIZE - off)))
    packet = struct.pack('<H2xBB2xIIII', 24 + len(payload), 1, seq, FW_BASE + off,
                         len(payload), binascii.crc32(payload), 0x80000001) + payload
    return packet.ljust((len(packet) + 255) & ~255, b'\0')


def check_enumeration(card):
    require(card.direct(0, fn=2, check=False) & (1 << 9), 'invalid function was accepted')
    require(card.start53(0, 4, inc=True, check=False) & R5_ERRORS, 'disabled function accepted data')
    card.enable()
    require(card.read_reg(0) & 0xffff == 0x6620, 'MT6620 chip identity')
    for base in (0, 0x100):
        ptr = sum(card.direct(base + 9 + i) << (8 * i) for i in range(3))
        require(ptr > 0, 'CIS pointer absent')
        found = False
        for _ in range(16):
            tag = card.direct(ptr)
            if tag == 255:
                break
            require(tag != 0, 'unexpected null tuple in fixture')
            size = card.direct(ptr + 1)
            require(size <= 64, 'CIS tuple bound')
            value = bytes(card.direct(ptr + 2 + i) for i in range(size))
            if tag == 0x20:
                require(value == bytes.fromhex('7a030a02'), 'CIS vendor/device mismatch')
                found = True
            ptr += size + 2
        require(found, 'no MANFID tuple')
    require(card.command(17, blocks=1, check=False) & qt.CMDTO, 'SDIO claimed memory read success')


def check_partial(card):
    card.own()
    packet = fw_packet()
    card.start53(0x28, len(packet), write=True)
    card.w(qt.TX, int.from_bytes(packet[:4], 'little'))
    card.q.step()
    require(not card.r(qt.INT) & qt.XFER, 'partial write completed')
    card.w(qt.CFG, card.r(qt.CFG) | 4)
    card.q.step()
    require(card.read_reg(4) & 0x100, 'controller reset destroyed card ownership')
    card.start53(0x28, len(packet), write=True)
    card.w(qt.TX, int.from_bytes(packet[:4], 'little'))
    card.direct(6, 1)
    require(not card.r(qt.STS) & 1, 'CMD52 function abort left host data busy')
    require(card.read_reg(4) & 0x100, 'function abort destroyed firmware ownership')
    card.write_port(packet)
    require(card.read_port(8) == bytes.fromhex('0800010100000000'), 'retry after partial PIO did not commit once')
    card.direct(6, 8)
    card.command(5, 0x00ff8000, response=3)
    card.command(3)
    card.command(7, 0x10000, response=7)
    card.enable()
    require(not card.read_reg(0) & READY, 'card reset retained firmware-ready')


def check_loopback(card):
    card.read_reg(0x20)
    card.direct(4, 3)
    card.write_reg(0x14, 2)
    card.write_reg(4, 1)
    card.w(0x30, (1 << 19) | (1 << 20))
    card.w(qt.INTEN, 1 << 7)
    for logical in (16, 93, 512, 600, 2048, 4092):
        packet = struct.pack('<H2xBB2x', logical, 0xfe, 0x72) + b'PD10LAB\0'
        packet += bytes((i * 13 + 19) & 255 for i in range(logical - 16))
        wire = (logical + (255 if logical > 512 else 3)) & ~(255 if logical > 512 else 3)
        card.write_port(packet.ljust(wire, b'\0'))
        require(card.direct(5) & 2, 'CCCR function IRQ pending missing')
        require(card.r(qt.INT) & (1 << 7), 'host SDIO interrupt missing')
        card.w(qt.INT, 1 << 7)
        require(card.r(qt.INT) & (1 << 7), 'pending level IRQ lost by W1C')
        require(card.read_reg(0x48) & 0xffff == logical, 'RX reported wire padding as payload')
        require(card.read_port(wire) == packet.ljust(wire, b'\0'), 'TX/RX payload mismatch')
        card.read_reg(0x10)
        card.w(qt.INT, 0xffffffff)
        require(not card.r(qt.INT) & (1 << 7), 'drained RX IRQ remained asserted')
        require(card.read_reg(0x20) & 255 == 1, 'runtime TX credit not released')


def check_fault(card, fault):
    card.enable()
    if fault == 'cmd53-crc':
        require(card.start53(0, 4, inc=True, check=False) & (1 << 15), 'missing R5 CRC')
        require(not card.r(qt.INT) & qt.XFER, 'R5 error falsely completed data')
        return
    if fault == 'ownership-timeout':
        card.write_reg(4, 0x200)
        require(not card.read_reg(4) & 0x100, 'ownership fault ignored')
        require(not card.read_reg(0) & READY, 'ownership failure caused READY')
        return
    card.own()
    if fault == 'tx-no-credit':
        require(card.start53(0x28, len(fw_packet()), write=True, check=False) & R5_ERRORS,
                'TX without credits accepted')
        require(not card.r(qt.INT) & qt.XFER, 'no-credit reported completion')
        return
    if fault == 'fw-no-ready':
        card.firmware(ready=False)
        return
    card.write_port(fw_packet())
    require(not card.read_reg(0) & READY, 'early READY with fault')
    if fault == 'fw-drop-ack':
        require(card.read_reg(0x48) == 0, 'dropped ACK still exposed')
        return
    require(card.read_reg(0x48) & 0xffff == 8, 'fault does not expose expected pending ACK')
    if fault == 'rx-truncated':
        require(card.start53(0x30, 8, check=False) & R5_ERRORS, 'RX underrun accepted')
        require(not card.r(qt.INT) & qt.XFER, 'RX underrun falsely completed')
        return
    ack = card.read_port(8)
    if fault == 'fw-crc':
        require(ack[4] == 2, 'firmware CRC rejection absent')
    elif fault == 'fw-bad-ack':
        require(ack[3] != 1, 'wrong sequence ACK absent')
    elif fault == 'fw-bad-length':
        require(int.from_bytes(ack[:2], 'little') != 8, 'bad declared ACK length absent')
    else:
        raise AssertionError('unhandled fault scenario')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    binary = args.qemu.resolve(strict=True)
    args.out.mkdir(parents=True, exist_ok=True)
    records, error, complete = [], None, False

    def run(name, check):
        item = {'name': name, 'status': 'FAIL'}
        records.append(item)
        check()
        item['status'] = 'PASS'
        print('PASS:', name, flush=True)

    try:
        with tempfile.TemporaryDirectory(prefix='pd10-wifi-qt-') as tmp:
            root = Path(tmp)
            with qt.QTest(binary, root, cards=False, log_root=args.out,
                          wifi_loopback=True, label='wifi-normal') as q:
                card = Wifi(q)
                card.setup()
                run('SDIO enumeration, CIS, function gates and unsupported memory commands',
                    lambda: check_enumeration(card))
                run('partial PIO abort, exactly-once retry, controller/card reset distinction',
                    lambda: check_partial(card))
                run('78 CRC-checked chunks, exact ACKs, TX credits and gated firmware READY',
                    card.firmware)
                run('laboratory loopback, byte/block padding, payload, RX and SDIO IRQ',
                    lambda: check_loopback(card))
            faults = ('ownership-timeout', 'cmd53-crc', 'fw-crc', 'fw-drop-ack',
                      'fw-bad-ack', 'fw-bad-length', 'fw-no-ready', 'tx-no-credit', 'rx-truncated')
            for fault in faults:
                with qt.QTest(binary, root, cards=False, log_root=args.out,
                              wifi_fault=fault, label='wifi-' + fault) as q:
                    card = Wifi(q)
                    card.setup()
                    run('injected ' + fault, lambda: check_fault(card, fault))
            complete = True
    except BaseException as exc:
        error = f'{type(exc).__name__}: {exc}'
        if getattr(exc, '__notes__', None):
            error += '\n' + '\n'.join(exc.__notes__)
        raise
    finally:
        (args.out / 'wifi-qtest-results.json').write_text(json.dumps({
            'scope': 'actual QEMU MSDC/MT6620 SDIO/HIF; synthetic firmware and lab echo; no RF/AP',
            'physical_validation': False, 'tests': records, 'suite_complete': complete,
            'error': error, 'all_passed': complete and error is None and
            bool(records) and all(t['status'] == 'PASS' for t in records)
        }, indent=2) + '\n')
    print(f'PASS: {len(records)} actual QEMU Wi-Fi transport contract scenarios; not RF')


if __name__ == '__main__':
    main()
