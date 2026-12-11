#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Execute pinned vendor TX functions; reproduce and reject the NULL copy.

The host boundary observes copied command bytes and HIF calls. It does not
claim an ARM build, successful firmware acknowledgement or radio connectivity.
"""
import hashlib
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from port import fn_span, port_tx_coalescing_buffer

HERE = Path(__file__).resolve().parent
VENDOR = (HERE / 'fixtures/tx-vendor.c').read_text()
SUPPORT = (HERE / 'fixtures/tx-harness.h').read_text()
CASES = r'''
static ADAPTER_T adapter;
static CMD_INFO_T command;
static MSDU_INFO_T msdu[CFG_TX_MAX_PKT_NUM];
static _Alignas(4) struct { UINT_8 before[16], data[4096], after[16]; } output;
static _Alignas(4) UINT_8 source[4096];

static void prepare(UINT_16 length, UINT_32 capacity)
{
    memset(&adapter, 0, sizeof adapter);
    memset(&command, 0, sizeof command);
    memset(&output, 0xa5, sizeof output);
    memset(msdu, 0xa5, sizeof msdu);
    memset(written_bytes, 0xff, sizeof written_bytes);
    for (size_t i = 0; i < sizeof source; i++) source[i] = (UINT_8)(i * 13 + 19);
    copy_calls = write_calls = 0;
    written_port = written_length = written_capacity = 0;
    adapter.pucCoalescingBufCached = output.data;
    adapter.u4CoalescingBufCachedSize = capacity;
    adapter.rTxCtrl.pucTxCached = (PUINT_8)msdu;
    adapter.rTxCtrl.u4TxCachedSize = sizeof msdu;
    nicTxInitialize(&adapter);
    assert(adapter.rTxCtrl.rFreeMsduInfoList.u4NumElem == CFG_TX_MAX_PKT_NUM);
    assert(adapter.rTxCtrl.rTxMgmtTxingQueue.u4NumElem == 0);
    command.pucInfoBuffer = source;
    command.u2InfoBufLen = length;
}

static void success_case(UINT_16 length, UINT_32 capacity, int require_padding_zero)
{
    UINT_8 original[sizeof source];
    const UINT_32 padded = ALIGN_4(length);
    prepare(length, capacity);
    memcpy(original, source, sizeof original);
    assert(nicTxInitCmd(&adapter, &command, TC0_INDEX) == WLAN_STATUS_SUCCESS);
    assert(adapter.rTxCtrl.pucTxCoalescingBufPtr == adapter.pucCoalescingBufCached);
    assert(copy_calls == 1 && write_calls == 1);
    assert(written_port == 0 && written_length == padded && written_capacity == capacity);
    assert(((P_INIT_HIF_TX_HEADER_T)written_bytes)->u2TxByteCount == padded);
    assert(written_bytes[2] == 0 && written_bytes[3] == 0);
    assert(!memcmp(written_bytes + 4, original + 4, length - 4));
    assert(!memcmp(output.data, written_bytes, padded));
    assert(!memcmp(source + 4, original + 4, sizeof source - 4));
    for (size_t i = length; require_padding_zero && i < padded; i++) assert(written_bytes[i] == 0);
    for (size_t i = padded; i < sizeof output.data; i++) assert(output.data[i] == 0xa5);
    for (size_t i = 0; i < sizeof output.before; i++) assert(output.before[i] == 0xa5);
    for (size_t i = 0; i < sizeof output.after; i++) assert(output.after[i] == 0xa5);
}

static void reject_case(int kind)
{
    P_ADAPTER_T adapter_arg = &adapter;
    P_CMD_INFO_T command_arg = &command;
    UINT_8 tc = TC0_INDEX;
    UINT_8 original_source[sizeof source], original_output[sizeof output];
    prepare(0x818, sizeof output.data);
    switch (kind) {
    case 0: adapter_arg = NULL; break;
    case 1: command_arg = NULL; break;
    case 2: tc = TC4_INDEX; break;
    case 3: adapter.rTxCtrl.pucTxCoalescingBufPtr = NULL; break;
    case 4: command.pucInfoBuffer = NULL; break;
    case 5: command.u2InfoBufLen = 0; break;
    case 6: command.u2InfoBufLen = sizeof(INIT_HIF_TX_HEADER_T) - 1; break;
    case 7: adapter.u4CoalescingBufCachedSize = 0; break;
    case 8: adapter.u4CoalescingBufCachedSize = command.u2InfoBufLen - 1; break;
    case 9: command.u2InfoBufLen = 10; adapter.u4CoalescingBufCachedSize = 10; break;
    case 10: command.u2InfoBufLen = 4096; break;
    case 11: command.u2InfoBufLen = 4093; break;
    case 12: command.u2InfoBufLen = 4094; break;
    case 13: command.u2InfoBufLen = 4095; break;
    case 14: command.u2InfoBufLen = 65535; break;
    default: abort();
    }
    memcpy(original_source, source, sizeof original_source);
    memcpy(original_output, &output, sizeof original_output);
    assert(nicTxInitCmd(adapter_arg, command_arg, tc) == WLAN_STATUS_FAILURE);
    assert(copy_calls == 0 && write_calls == 0);
    assert(!memcmp(source, original_source, sizeof original_source));
    assert(!memcmp(&output, original_output, sizeof original_output));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "firmware")) {
        /* 8-byte HIF/init header + 16-byte download header + 2048-byte chunk.
         * This is the 0x818 command length visible in the hardware Oops. */
        success_case(0x818, sizeof output.data, 0);
    } else if (!strcmp(argv[1], "boundaries")) {
        static const UINT_16 lengths[] = {8, 9, 10, 11, 12, 24, 0x818, 4092};
        for (size_t i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
            success_case(lengths[i], ALIGN_4(lengths[i]), 1);
            success_case(lengths[i], sizeof output.data, 1);
        }
    } else if (!strcmp(argv[1], "reject")) {
        for (int kind = 0; kind < 15; kind++) reject_case(kind);
    } else if (!strcmp(argv[1], "lengths")) {
        /* Every valid 12-bit length, including every DWORD-padding case. */
        for (UINT_16 length = 8; length <= 4092; length++)
            success_case(length, ALIGN_4(length), 1);
    } else {
        abort();
    }
    return 0;
}
'''


class TxBufferTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='pd10-tx-')
        cls.addClassCleanup(cls.temp.cleanup)
        cls.programs = {}
        for patched in (False, True):
            for aggregated in (0, 1):
                stem = f'{"patched" if patched else "vendor"}-agg{aggregated}'
                source = Path(cls.temp.name) / (stem + '.c')
                exe = Path(cls.temp.name) / stem
                source.write_text(SUPPORT + '\n' + (
                    port_tx_coalescing_buffer(VENDOR) if patched else VENDOR
                ) + '\n' + CASES)
                subprocess.run(shlex.split(os.environ.get('HOSTCC', 'cc')) + [
                    '-std=c11', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror',
                    '-DCFG_SDIO_TX_AGG=' + str(aggregated),
                    str(source), '-o', str(exe),
                ], check=True, capture_output=True, text=True)
                cls.programs[patched, aggregated] = exe

    def run_case(self, patched, aggregated, name, returncode=0):
        result = subprocess.run([str(self.programs[patched, aggregated]), name],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, returncode, result.stderr)
        return result

    def test_pinned_function_fixture(self):
        raw = []
        for name in ('nicTxInitialize', 'nicTxInitCmd'):
            a, _, e = fn_span(VENDOR, name)
            raw.append(VENDOR[a:e].strip() + '\n')
        self.assertEqual(hashlib.sha256('\n'.join(raw).encode()).hexdigest(),
                         '4d9d0bda345cab3ee17911f720fa9702fd46e3f40f286bf454931bc97f59b0a3')

    def test_reproduces_original_null_destination(self):
        result = self.run_case(False, 0, 'firmware', 97)
        self.assertIn('NULL destination before HIF', result.stderr)

    def test_original_aggregated_control(self):
        self.run_case(False, 1, 'firmware')

    def test_fixed_firmware_with_aggregation_off_and_on(self):
        for aggregated in (0, 1):
            with self.subTest(aggregated=aggregated):
                self.run_case(True, aggregated, 'firmware')

    def test_exact_capacity_and_padding(self):
        for aggregated in (0, 1):
            with self.subTest(aggregated=aggregated):
                self.run_case(True, aggregated, 'boundaries')

    def test_rejects_bad_buffers_before_header_copy_or_io(self):
        for aggregated in (0, 1):
            with self.subTest(aggregated=aggregated):
                self.run_case(True, aggregated, 'reject')

    def test_all_valid_lengths(self):
        for aggregated in (0, 1):
            with self.subTest(aggregated=aggregated):
                self.run_case(True, aggregated, 'lengths')


if __name__ == '__main__':
    unittest.main(verbosity=2)
