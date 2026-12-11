#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run pinned vendor TX/FW/RX functions against the actual MT6620 model.

This compiles fifteen unmodified upstream function fixtures and seven HAL
macros, applying the production port's targeted changes. Native SDIO port
bodies come directly from Port.sdio's constant body replacements, then call
model CMD53. It does not execute the full wlan module, ARM kernel or RF.
"""
import argparse
import ast
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
FIXTURES = HERE / 'fixtures'
PORT = REPO / 'current/payload/network/mt6620/port.py'
MODEL = HERE.parent / 'overlay/hw/arm'
spec = importlib.util.spec_from_file_location('pd10_vendor_port', PORT)
port = importlib.util.module_from_spec(spec)
spec.loader.exec_module(port)
RAW = (FIXTURES / 'wifi-vendor.c').read_text()
SANITIZE = False


def native_sdio_bodies(source):
    """Use exactly the two C bodies emitted by the current production port.

    There is no second test implementation of padding/capacity decisions.
    Restrict extraction to the named constant replacements inside Port.sdio.
    """
    tree = ast.parse(PORT.read_text())
    cls = next(node for node in tree.body if isinstance(node, ast.ClassDef) and node.name == 'Port')
    method = next(node for node in cls.body if isinstance(node, ast.FunctionDef) and node.name == 'sdio')
    found = {}
    for node in ast.walk(method):
        if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
                and node.func.id == 'body' and len(node.args) == 3
                and isinstance(node.args[1], ast.Constant)
                and node.args[1].value in ('kalDevPortRead', 'kalDevPortWrite')):
            name, code = node.args[1].value, ast.literal_eval(node.args[2])
            if name in found or not isinstance(code, str):
                raise ValueError('Ambiguous production SDIO replacement: ' + name)
            found[name] = code
    if set(found) != {'kalDevPortRead', 'kalDevPortWrite'}:
        raise ValueError('Production SDIO transfer bodies missing')
    for name, code in found.items():
        source = port.body(source, name, code)
    return source


class VendorModelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='pd10-wifi-vendor-')
        cls.addClassCleanup(cls.temp.cleanup)
        cls.programs = {}
        if not (MODEL / 'pd10-mt6620.c').is_file():
            raise RuntimeError('Actual MT6620 model source missing')
        for variant in ('original-tx', 'old-ack', 'fixed'):
            for aggregated in (0, 1):
                source = native_sdio_bodies(RAW)
                if variant != 'original-tx':
                    source = port.port_tx_coalescing_buffer(source)
                if variant == 'fixed':
                    source = port.port_fw_download_status(source)
                    source = port.port_rx_wait_response(source)
                file = Path(cls.temp.name) / f'{variant}-{aggregated}.c'
                file.write_text('#include "wifi-vendor-harness.h"\n' + source
                                + '\n#include "wifi-vendor-cases.c"\n')
                exe = file.with_suffix('')
                cmd = shlex.split(os.environ.get('HOSTCC', 'cc')) + [
                    '-std=gnu11', '-O1', '-g', '-fno-strict-aliasing',
                    '-Wall', '-Wextra', '-Werror',
                    f'-DCFG_SDIO_TX_AGG={aggregated}',
                    '-I' + str(FIXTURES), '-I' + str(MODEL),
                    str(file), str(MODEL / 'pd10-mt6620.c'), '-o', str(exe),
                ]
                if SANITIZE:
                    cmd[1:1] = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
                result = subprocess.run(cmd, capture_output=True, text=True)
                if result.returncode:
                    raise RuntimeError('Vendor/model compile failed:\n' + result.stdout + result.stderr)
                cls.programs[variant, aggregated] = exe

    def run_case(self, name, variant='fixed', aggregated=0, exit_code=0):
        env = os.environ.copy()
        if SANITIZE:
            env['ASAN_OPTIONS'] = 'detect_leaks=0:abort_on_error=1'
            env['UBSAN_OPTIONS'] = 'halt_on_error=1'
        result = subprocess.run([str(self.programs[variant, aggregated]), name],
                                env=env, capture_output=True, text=True, timeout=20)
        self.assertEqual(result.returncode, exit_code, result.stdout + result.stderr)
        return result

    def test_pinned_function_and_macro_provenance(self):
        manifest = json.loads((FIXTURES / 'wifi-vendor-provenance.json').read_text())
        self.assertEqual(manifest['revision'], port.REV)
        self.assertEqual(len(manifest['functions']), 15)
        for name, info in manifest['functions'].items():
            a, _, e = port.fn_span(RAW, name)
            part = RAW[a:e].strip() + '\n'
            self.assertEqual(hashlib.sha256(part.encode()).hexdigest(), info['sha256'], name)
        data = (FIXTURES / 'wifi-vendor-hif-tx.h').read_bytes()
        self.assertEqual(hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest(),
                         '914b4d46e4fc561e2621e70715f71b927beb1e41')
        lines = (FIXTURES / 'wifi-vendor-hal.h').read_text().splitlines(keepends=True)
        for name, info in manifest['macros'].items():
            i = next(i for i, line in enumerate(lines) if re.match(r'#define\s+' + re.escape(name) + r'\(', line))
            part = lines[i]
            while part.rstrip().endswith('\\'):
                i += 1
                part += lines[i]
            self.assertEqual(hashlib.sha256(part.encode()).hexdigest(), info['sha256'], name)

    def test_disabled_logging_preserves_references_without_side_effects(self):
        # Compile the actual harness macro, independently of the model. This
        # rejects a logging-only unused variable under -Werror and verifies
        # that keeping its operand reference cannot evaluate logging effects.
        lines = (FIXTURES / 'wifi-vendor-harness.h').read_text().splitlines(keepends=True)
        i = next(i for i, line in enumerate(lines) if line.startswith('#define DBGLOG('))
        macro = lines[i]
        while macro.rstrip().endswith('\\'):
            i += 1
            macro += lines[i]
        source = Path(self.temp.name) / 'disabled-logging.c'
        binary = source.with_suffix('')
        source.write_text('#include <stdio.h>\n' + macro + r'''
int main(void)
{
    unsigned int logging_only = 0, effects = 0;
    logging_only = 17;
    if (1)
        DBGLOG(RX, TRACE, ("counter=%u side=%u\n", logging_only, ++effects));
    else
        return 2;
    return effects ? 1 : 0;
}
''')
        command = shlex.split(os.environ.get('HOSTCC', 'cc')) + [
            '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
            str(source), '-o', str(binary),
        ]
        built = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout, '')
        self.assertEqual(result.stderr, '')

    def test_original_null_buffer_failure_before_io(self):
        result = self.run_case('original-null', 'original-tx', exit_code=97)
        self.assertIn('NULL destination before SDIO', result.stderr)

    def test_actual_vendor_download_and_start(self):
        for aggregated in (0, 1):
            with self.subTest(aggregation=aggregated):
                self.run_case('firmware', aggregated=aggregated)

    def test_original_ack_length_bug_reproduced(self):
        self.run_case('ack-header-old', 'old-ack')

    def test_actual_runtime_command_bytes_ports_and_credits(self):
        self.run_case('runtime-commands')

    def test_actual_runtime_receive_ports_and_padding(self):
        self.run_case('runtime-rx')

    def test_ack_length_fix_rejects_mismatches(self):
        self.run_case('ack-header-fixed')
        self.run_case('ack-valid')

    def test_truncated_and_oversized_ack_rejected(self):
        self.run_case('ack-truncated')

    def test_event_sequence_and_error_status_rejected(self):
        self.run_case('ack-fields')

    def test_firmware_faults_fail_actual_consumer(self):
        self.run_case('download-faults')

    def test_read_failure_and_removed_card(self):
        self.run_case('bus-error')

    def test_receive_failure_previously_reported_success(self):
        self.run_case('rx-read-error-old', 'old-ack')
        self.run_case('rx-read-error-fixed')

    def test_actual_credit_timeout_is_bounded(self):
        self.run_case('credit-timeout')

    def test_allocation_failure_stops_transfer(self):
        self.run_case('allocation-failure')

    def test_native_sdio_capacity_guards_before_io(self):
        self.run_case('sdio-bounds')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sanitize', action='store_true')
    args, unittest_args = parser.parse_known_args()
    SANITIZE = args.sanitize
    unittest.main(argv=[sys.argv[0]] + unittest_args, verbosity=2)
