#!/usr/bin/env python3
"""Run the Wi-Fi scenario logic against exact model C over pipes, NOT QEMU.

This explicit native adapter validates test packets/assertions in constrained
hosts. It is never a fallback for qtest-wifi.py and cannot satisfy its CI gate.
"""
import argparse
import importlib.util
import os
from pathlib import Path
import re
import select
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('wifi_scenarios', HERE / 'qtest-wifi.py')
wifi = importlib.util.module_from_spec(spec)
spec.loader.exec_module(wifi)


class Wire:
    def __init__(self, binary, fault='none', loopback=False):
        self.proc = subprocess.Popen([str(binary), fault, 'on' if loopback else 'off'],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)

    def __enter__(self):
        return self

    def __exit__(self, typ, exc, tb):
        try:
            if self.proc.poll() is None:
                self.proc.stdin.write(b'quit\n')
                self.proc.stdin.flush()
            self.proc.wait(timeout=5)
            if exc is None and self.proc.returncode:
                raise RuntimeError(f'native model exited {self.proc.returncode}')
        finally:
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait(timeout=5)
            self.proc.stdin.close()
            self.proc.stdout.close()

    def command(self, command):
        self.proc.stdin.write((command + '\n').encode())
        self.proc.stdin.flush()
        if not select.select([self.proc.stdout], [], [], 5)[0]:
            raise TimeoutError('native model did not reply: ' + command)
        line = self.proc.stdout.readline().decode().strip()
        if not line.startswith('OK'):
            raise RuntimeError(f'native command {command}: {line!r}; exit={self.proc.poll()}')
        return line

    def read(self, address):
        return int(self.command(f'readl {address:#x}').split()[1], 0)

    def write(self, address, value):
        self.command(f'writel {address:#x} {value:#x}')

    def step(self, ns=1000000):
        self.command(f'clock_step {ns}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    model = HERE.parent / 'overlay/hw/arm/pd10-msdc.c'
    with tempfile.TemporaryDirectory(prefix='pd10-wifi-wire-') as tmp:
        root = Path(tmp)
        for name in re.findall(r'^#include "([^"]+)"', model.read_text(), re.M):
            if name == 'pd10-mt6620.h':
                continue
            p = root / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text('#include "msdc-test-shim.h"\n')
        binary = root / 'wifi-wire-host'
        flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if args.sanitize else []
        subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra',
                        '-Werror', '-Wno-unused-parameter', *flags, '-I', str(root), '-I', str(HERE),
                        str(HERE / 'wifi-wire-host.c'), str(model.with_name('pd10-mt6620.c')),
                        '-o', str(binary)], check=True)
        with Wire(binary, loopback=True) as q:
            card = wifi.Wifi(q)
            card.setup()
            for name, run in [('enumeration/CIS', lambda: wifi.check_enumeration(card)),
                              ('partial abort/retry', lambda: wifi.check_partial(card)),
                              ('full firmware', card.firmware),
                              ('loopback/IRQ', lambda: wifi.check_loopback(card))]:
                run()
                print('PASS native C scenario:', name, flush=True)
        for fault in ('ownership-timeout', 'cmd53-crc', 'fw-crc', 'fw-drop-ack',
                      'fw-bad-ack', 'fw-bad-length', 'fw-no-ready', 'tx-no-credit', 'rx-truncated'):
            with Wire(binary, fault=fault) as q:
                card = wifi.Wifi(q)
                card.setup()
                wifi.check_fault(card, fault)
                print('PASS native C scenario:', fault, flush=True)
    print('PASS: 13 scenario groups against model C. QEMU build/qtest/ARM boot NOT performed.')


if __name__ == '__main__':
    main()
