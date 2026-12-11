#!/usr/bin/env python3
"""Exercise the C STP/HCI service using byte-stream UART and record HCI peers.

No kernel Bluetooth device or physical radio is emulated as a successful
hardware result. These are host transport regression tests of exact bytes.
"""
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import tempfile
import time
import unittest

P = Path(__file__).resolve().parent


def crc(data):
    value = 0
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0xa001 if value & 1 else 0)
    return value


def frame(payload=b'', task=0, seq=0, ack=2, bad_crc=False, nak=False):
    h = bytes([0x80 | seq << 3 | ack,
               task << 4 | len(payload) >> 8 | (0x80 if nak else 0),
               len(payload) & 255])
    result = h + bytes([sum(h) & 255])
    if payload:
        result += payload + struct.pack('<H', crc(payload) ^ int(bad_crc))
    return result


def fw_message(payload, task=6, seq=5, ack=3):
    # stp_core.c MTKSTP_FW_MSG: checksum byte and trailing bytes are ignored;
    # sequence and ACK fields do not belong to the ordinary reliable stream.
    return bytes([0x80 | seq << 3 | ack, task << 4 | len(payload) >> 8,
                  len(payload) & 255, 0x00]) + payload + b'\x12\x34'


class Runtime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.root = Path(cls.temp.name)
        cls.exe = cls.root / 'stp-test'
        harness = cls.root / 'harness.c'
        harness.write_text('''#define main wmt_program_main
#include "pd10-wmt.c"
#undef main
int main(int argc, char **argv)
{
 if(argc!=4)return 2;
 struct link l={.fd=atoi(argv[1]),.full=true,.txseq=3,.rxnext=2,.ack=1};
 int hci=atoi(argv[2]);
 signal(SIGTERM,stop_service);signal(SIGINT,stop_service);signal(SIGPIPE,SIG_IGN);
 atexit(remove_ready);publish_ready(argv[3],0x8a11,"hci-pending");
 bool pending=service_loop(&l,&hci,argv[3],0x8a11);
 if(hci>=0)close(hci);close(l.fd);
 return pending?3:0;
}
''')
        subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wno-misleading-indentation', '-I'+str(P),
                        str(harness), '-o', str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.dir = tempfile.TemporaryDirectory(dir=self.root)
        self.ready = Path(self.dir.name) / 'ready'
        self.uart, device_uart = socket.socketpair()
        self.hci, kernel_hci = socket.socketpair(type=socket.SOCK_SEQPACKET)
        self.uart.settimeout(4)
        self.hci.settimeout(4)
        self.proc = subprocess.Popen([str(self.exe), str(device_uart.fileno()),
                                      str(kernel_hci.fileno()), str(self.ready)],
                                     pass_fds=(device_uart.fileno(), kernel_hci.fileno()),
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                     text=True)
        device_uart.close()
        kernel_hci.close()
        end = time.monotonic() + 4
        while not self.ready.exists():
            self.assertIsNone(self.proc.poll())
            self.assertLess(time.monotonic(), end)
            time.sleep(.005)
        self.assertIn('WMT_READY v1 pid=', self.ready.read_text())
        self.hci.send(bytes([0xff, 0, 7, 0]))
        while 'bluetooth=hci7' not in self.ready.read_text():
            self.assertIsNone(self.proc.poll())
            self.assertLess(time.monotonic(), end)
            time.sleep(.005)

    def tearDown(self):
        if self.proc.poll() is None:
            self.proc.send_signal(signal.SIGTERM)
            try:
                self.proc.communicate(timeout=4)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.communicate()
                self.fail('service failed to stop')
        else:
            self.proc.communicate()
        self.uart.close()
        self.hci.close()
        self.assertFalse(self.ready.exists(), 'stale ready marker after process exit')
        self.dir.cleanup()

    def read_exact(self, n):
        result = b''
        while len(result) < n:
            data = self.uart.recv(n-len(result))
            self.assertTrue(data, 'unexpected UART EOF')
            result += data
        return result

    def rx_frame(self):
        sync = self.read_exact(1)
        while sync == b'\x7f':
            sync = self.read_exact(1)
        h = sync + self.read_exact(3)
        self.assertEqual(h[0] & 0xc0, 0x80)
        self.assertEqual(h[3], sum(h[:3]) & 255)
        n = (h[1] & 15) << 8 | h[2]
        p = self.read_exact(n) if n else b''
        if n:
            self.assertEqual(self.read_exact(2), struct.pack('<H', crc(p)))
        return (h[0] >> 3 & 7, h[0] & 7, h[1] >> 4 & 7, p)

    def ack_for(self, seq):
        self.assertEqual(self.rx_frame(), (0, seq, 0, b''))

    def stop_ok(self):
        self.proc.send_signal(signal.SIGTERM)
        out, err = self.proc.communicate(timeout=4)
        self.assertEqual(self.proc.returncode, 0, (out, err))

    def test_fragmented_hci_bidirectional_and_sequence_wrap(self):
        rxseq = 2
        ack = 1
        for i in range(12):
            seq = (3+i) & 7
            cmd = bytes([1, 1, 0x10, 0])
            self.hci.send(cmd)
            self.assertEqual(self.rx_frame(), (seq, ack, 0, cmd))
            evt = bytes([4, 14, 4, 1, 1, 0x10, 0])
            for part in (evt[:2], evt[2:]):
                wire = frame(part, seq=rxseq, ack=seq)
                for byte in wire:
                    self.uart.send(bytes([byte]))
                self.ack_for(rxseq)
                ack = rxseq
                rxseq = (rxseq+1) & 7
            self.assertEqual(self.hci.recv(4096), evt)
        self.stop_ok()

    def test_duplicate_and_out_of_order_do_not_duplicate_hci(self):
        evt = bytes([4, 0x0e, 4, 1, 3, 0x0c, 0])
        self.uart.sendall(frame(evt, seq=3))  # missing expected seq2
        self.ack_for(1)
        self.uart.sendall(frame(evt, seq=2))
        self.ack_for(2)
        self.assertEqual(self.hci.recv(4096), evt)
        self.uart.sendall(frame(evt, seq=2))
        self.ack_for(2)
        self.hci.settimeout(.05)
        with self.assertRaises(socket.timeout):
            self.hci.recv(4096)
        self.stop_ok()

    def test_hci_acl_sco_and_multiple_events_in_one_stp(self):
        acl = bytes([2, 1, 0x20, 6, 0]) + b'abcdef'
        sco = bytes([3, 1, 0, 2]) + b'xy'
        for i, record in enumerate((acl, sco)):
            self.hci.send(record)
            self.assertEqual(self.rx_frame(), (3+i, 1, 0, record))
            self.uart.sendall(frame(ack=3+i))
        evt = bytes([4, 0x0e, 4, 1, 3, 0x0c, 0])
        stream = acl + sco + evt + evt
        for seq, part in enumerate((stream[:4], stream[4:]), 2):
            self.uart.sendall(frame(part, seq=seq, ack=4))
            self.ack_for(seq)
        for record in (acl, sco, evt, evt):
            self.assertEqual(self.hci.recv(4096), record)
        self.stop_ok()

    def test_lost_ack_retries_identical_sequence_and_payload(self):
        cmd = bytes([1, 1, 0x10, 0])
        self.hci.send(cmd)
        self.assertEqual(self.rx_frame(), (3, 1, 0, cmd))
        # Valid unsolicited controller event carries the previous TX ACK.
        evt = bytes([4, 0x10, 1, 0])
        self.uart.sendall(frame(evt, seq=2, ack=2))
        self.ack_for(2)
        self.assertEqual(self.hci.recv(4096), evt)
        self.assertEqual(self.rx_frame(), (3, 2, 0, cmd))  # never a new command seq
        self.uart.sendall(frame(ack=3))
        self.hci.send(cmd)
        self.assertEqual(self.rx_frame(), (4, 2, 0, cmd))
        self.uart.sendall(frame(ack=4))
        time.sleep(.02)
        self.stop_ok()

    def test_nak_retries_without_issuing_new_hci_command(self):
        cmd = bytes([1, 3, 0x0c, 0])
        self.hci.send(cmd)
        self.assertEqual(self.rx_frame(), (3, 1, 0, cmd))
        self.uart.sendall(frame(ack=2, nak=True))
        self.assertEqual(self.rx_frame(), (3, 1, 0, cmd))
        self.uart.sendall(frame(ack=3))
        time.sleep(.02)
        self.stop_ok()

    def test_ack_loss_has_bounded_retries_and_fails_closed(self):
        cmd = bytes([1, 3, 0x0c, 0])
        self.hci.send(cmd)
        for _ in range(4):
            self.assertEqual(self.rx_frame(), (3, 1, 0, cmd))
        out, err = self.proc.communicate(timeout=4)
        self.assertNotEqual(self.proc.returncode, 0, out)
        self.assertIn('ACK retries exhausted', err)

    def test_crc_failure_closes_controller_and_service(self):
        self.uart.sendall(frame(bytes([4, 0x10, 1, 0]), seq=2, bad_crc=True))
        out, err = self.proc.communicate(timeout=4)
        self.assertNotEqual(self.proc.returncode, 0, out)
        self.assertIn('STP payload CRC', err)
        self.assertEqual(self.hci.recv(4096), b'')

    def test_unrelated_ack_aborts_instead_of_skipping_a_command(self):
        self.uart.sendall(frame(ack=6))
        out, err = self.proc.communicate(timeout=4)
        self.assertNotEqual(self.proc.returncode, 0, out)
        self.assertIn('ACK outside current window', err)

    def test_hci_endpoint_loss_does_not_stop_wmt(self):
        self.hci.close()
        self.uart.sendall(frame(b'event', task=4, seq=2))
        self.ack_for(2)
        self.assertIsNone(self.proc.poll())
        self.stop_ok()

    def test_wrong_direction_hci_does_not_stop_wmt(self):
        self.uart.sendall(frame(bytes([1, 3, 0x0c, 0]), seq=2))
        self.ack_for(2)
        self.assertEqual(self.hci.recv(4096), b'')
        self.uart.sendall(frame(b'event', task=4, seq=3))
        self.ack_for(3)
        self.stop_ok()

    def test_firmware_info_does_not_ack_pending_tx_or_change_rx_sequence(self):
        cmd = bytes([1, 3, 0x0c, 0])
        self.hci.send(cmd)
        self.assertEqual(self.rx_frame(), (3, 1, 0, cmd))
        self.hci.send(cmd)  # Must remain queued until the real ACK of TX3.
        for byte in fw_message(b'firmware log', seq=5, ack=3):
            self.uart.send(bytes([byte]))
        evt = bytes([4, 0x10, 1, 0])
        self.uart.sendall(frame(evt, seq=2, ack=2))
        self.ack_for(2)
        self.assertEqual(self.hci.recv(4096), evt)
        # INFO's ACK3 was ignored; timeout still retries the original TX3.
        self.assertEqual(self.rx_frame(), (3, 2, 0, cmd))
        self.uart.sendall(frame(ack=3))
        self.assertEqual(self.rx_frame(), (4, 2, 0, cmd))
        self.uart.sendall(frame(ack=4))
        time.sleep(.02)
        self.stop_ok()

    def test_firmware_assert_closes_controller_and_service(self):
        self.uart.sendall(fw_message(b'assert diagnostic', task=5))
        out, err = self.proc.communicate(timeout=4)
        self.assertNotEqual(self.proc.returncode, 0, out)
        self.assertIn('firmware assert/reset', err)
        self.assertEqual(self.hci.recv(4096), b'')


if __name__ == '__main__':
    unittest.main(verbosity=2)
