#!/usr/bin/env python3
"""Exercise the collector with synthetic ELF files; never access hardware/ADB."""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('stock_evidence', HERE / 'collect-stock-evidence.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def elf(needed=(), module=False, machine=40, flags=0x05000200):
    """Minimal constructed ELF, not a firmware binary or a playback profile."""
    ident = b'\x7fELF\x01\x01\x01' + b'\0' * 9
    if module:
        names = b'\0.shstrtab\0.modinfo\0'
        info = b'vermagic=3.0.13 preempt mod_unload ARMv7\0version=1.8@905891\0'
        shoff = (52 + len(names) + len(info) + 3) & ~3
        data = bytearray(shoff + 3 * 40)
        data[:16] = ident
        struct.pack_into('<HHIIIIIHHHHHH', data, 16, 1, machine, 1, 0, 0, shoff, flags, 52, 0, 0, 40, 3, 1)
        data[52:52 + len(names)] = names
        data[52 + len(names):52 + len(names) + len(info)] = info
        struct.pack_into('<IIIIIIIIII', data, shoff + 40, 1, 3, 0, 0, 52, len(names), 0, 0, 1, 0)
        struct.pack_into('<IIIIIIIIII', data, shoff + 80, 11, 1, 0, 0, 52 + len(names), len(info), 0, 0, 1, 0)
        return bytes(data)
    strings = bytearray(b'\0')
    offsets = []
    for name in needed:
        offsets.append(len(strings))
        strings += name.encode() + b'\0'
    dynamic_offset = 128
    dynamic_length = (len(needed) + 3) * 8
    string_offset = dynamic_offset + dynamic_length
    data = bytearray(string_offset + len(strings))
    data[:16] = ident
    struct.pack_into('<HHIIIIIHHHHHH', data, 16, 3, machine, 1, 0, 52, 0, flags, 52, 32, 2, 0, 0, 0)
    struct.pack_into('<IIIIIIII', data, 52, 1, 0, 0x1000, 0x1000, len(data), len(data), 5, 0x1000)
    struct.pack_into('<IIIIIIII', data, 84, 2, dynamic_offset, 0x1000 + dynamic_offset, 0, dynamic_length, dynamic_length, 6, 4)
    entries = [(5, 0x1000 + string_offset), (10, len(strings))] + [(1, n) for n in offsets] + [(0, 0)]
    for i, entry in enumerate(entries):
        struct.pack_into('<iI', data, dynamic_offset + i * 8, *entry)
    data[string_offset:] = strings
    return bytes(data)


def add(root, remote, data):
    file = root / remote.lstrip('/')
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(data)
    return file


def basic_stack(root):
    add(root, '/system/lib/egl/libEGL_mtk.so', elf(['libsrv_um.so', 'libc.so']))
    add(root, '/system/lib/egl/libGLESv2_mtk.so', elf(['libsrv_um.so']))
    add(root, '/system/lib/libsrv_um.so', elf(['libc.so']))
    add(root, '/system/lib/libc.so', elf())
    add(root, '/system/lib/modules/pvrsrvkm.ko', elf(module=True))
    add(root, '/system/lib/modules/mtklfb.ko', elf(module=True))


class EvidenceTests(unittest.TestCase):
    def test_arm_dynamic_dependencies_and_original_module(self):
        result = m.elf_metadata(elf(['libsrv_um.so', 'libc.so']))
        self.assertEqual(result['needed'], ['libc.so', 'libsrv_um.so'])
        self.assertTrue(result['bionic_evidence'])
        self.assertEqual(result['eabi_version'], 5)
        self.assertEqual(result['float_abi_flag'], 'soft')
        module = m.elf_metadata(elf(module=True))
        self.assertEqual(module['module']['vermagic'], '3.0.13 preempt mod_unload ARMv7')
        self.assertEqual(module['module']['version'], '1.8@905891')

    def test_reject_foreign_truncated_offsets_and_unsafe_needed(self):
        bad_offset = bytearray(elf())
        struct.pack_into('<I', bad_offset, 28, len(bad_offset) + 1)
        no_terminator = bytearray(elf())
        struct.pack_into('<iI', no_terminator, 144, 99, 0)
        for data in (b'not an ELF', elf(machine=62), elf()[:80], bytes(bad_offset),
                     bytes(no_terminator), elf(['../../private.so']), elf(['libc.so\nsecret'])):
            with self.subTest(data=data[:16]), self.assertRaises(m.EvidenceError):
                m.elf_metadata(data)

    def test_complete_real_files_dependency_closure_hashes_and_privacy(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            root = base / 'rom'
            basic_stack(root)
            before = {str(f): f.read_bytes() for f in root.rglob('*') if f.is_file()}
            out = m.create_output(base / 'private-evidence')
            report = m.collect(m.DirectorySource(root), out)
            self.assertTrue(all(report['candidate_components'].values()))
            self.assertEqual(len(report['files']), 6)
            self.assertEqual(report['missing_dependencies'], [])
            self.assertFalse(report['gpu_3d_verified'])
            self.assertFalse(report['linux_5_19_abi_verified'])
            self.assertEqual(report['source_properties']['board_match'], 'UNVERIFIED_IMAGE_VARIANT')
            self.assertEqual(before, {str(f): f.read_bytes() for f in root.rglob('*') if f.is_file()})
            for line in (out / 'SHA256SUMS').read_text().splitlines():
                digest, filename = line.split('  ', 1)
                self.assertEqual(digest, hashlib.sha256((out / filename).read_bytes()).hexdigest())
                self.assertEqual((out / filename).stat().st_mode & 0o777, 0o600)
            self.assertEqual(out.stat().st_mode & 0o777, 0o700)
            self.assertEqual(json.loads((out / 'manifest.json').read_text())['state'], 'COLLECTED_FOR_PORTING')

    def test_system_directory_and_ambiguous_dependencies_are_explicit(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            root = base / 'rom'
            basic_stack(root)
            # A different vendor Services library must not be silently selected.
            add(root, '/vendor/lib/libsrv_um.so', elf(['libc.so'], flags=0x05000400))
            out = m.create_output(base / 'first')
            report = m.collect(m.DirectorySource(root), out)
            self.assertEqual(report['ambiguous_dependencies'], ['libsrv_um.so'])
            self.assertEqual(len(report['dependency_candidates']['libsrv_um.so']), 2)
            second = m.create_output(base / 'second')
            report = m.collect(m.DirectorySource(root / 'system'), second)
            self.assertEqual(report['ambiguous_dependencies'], [])
            self.assertTrue(all(report['candidate_components'].values()))

    def test_missing_and_symlink_dependencies_do_not_escape_source(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            root = base / 'rom'
            basic_stack(root)
            (root / 'system/lib/libsrv_um.so').unlink()
            secret = base / 'private.txt'
            secret.write_text('private-user-data')
            (root / 'system/lib/libsrv_um.so').symlink_to(secret)
            out = m.create_output(base / 'capture')
            report = m.collect(m.DirectorySource(root), out)
            self.assertIn('libsrv_um.so', report['missing_dependencies'])
            self.assertFalse((out / 'files/system/lib/libsrv_um.so').exists())
            self.assertFalse(any(b'private-user-data' in f.read_bytes() for f in out.rglob('*') if f.is_file()))
            self.assertFalse(m.allowed_path('/system/lib/../../data/secret.so'))
            self.assertFalse(m.allowed_path('/data/libEGL_mtk.so'))

    def test_output_rejects_git_checkout_and_existing_capture(self):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            (base / '.git').write_text('gitdir: elsewhere')
            with self.assertRaises(m.EvidenceError):
                m.create_output(base / 'capture')
            (base / '.git').unlink()
            output = m.create_output(base / 'capture')
            (output / 'keep').write_text('do not overwrite')
            with self.assertRaises(FileExistsError):
                m.create_output(output)
            self.assertEqual((output / 'keep').read_text(), 'do not overwrite')

    def test_adb_uses_raw_pull_not_binary_shell_and_no_writes(self):
        calls = []
        payload = elf(['libc.so'])

        def fake_run(instance, args, timeout=30):
            calls.append(args)
            if args == ['get-state']:
                return b'device\n'
            if args[:1] == ['shell']:
                command = args[1]
                if command == 'getprop ro.product.board':
                    return b'yecon75_tb_ics\r\n'
                if command.startswith('getprop '):
                    return b'arm\n'
                if command.startswith('wc -c < '):
                    return f'{len(payload)}\n'.encode()
                return b'/system/lib/egl/libEGL_mtk.so\r\n/data/secret.so\n'
            if args[0] == 'pull':
                Path(args[2]).write_bytes(payload)
                return b''
            raise AssertionError('unexpected ADB operation')

        with patch.object(m.shutil, 'which', return_value='/fixture/adb'), patch.object(m.AdbSource, 'run', fake_run):
            source = m.AdbSource()
            self.assertEqual(source.inventory(), {'/system/lib/egl/libEGL_mtk.so'})
            self.assertEqual(source.read('/system/lib/egl/libEGL_mtk.so'), payload)
        self.assertEqual([x[0] for x in calls if x[0] != 'shell'], ['get-state', 'pull'])
        self.assertFalse(any('cat /system/lib' in ' '.join(x) for x in calls))
        self.assertNotIn('serial', source.properties)

    def test_audio_metadata_sanitization_and_actual_profile_gate(self):
        module = m.profile_module()
        a = {key: 0 for key in module.AFE | module.ABB}
        a.update(AFE_DAC_CON0=3, AFE_DL1_BASE=0x10000000,
                 AFE_DL1_CUR=0x10000040, AFE_DL1_END=0x10001fff,
                 Audio_on=1, Speech_on=0, Record_on=0, BGS_on=0,
                 TTY_on=0, VT_on=0, AFE_CONN3=0x570, AUDIO_LDO0=0x1030)
        flinger = ('Output thread 0x1234:\n Standby: no\n Sample rate: 44100 Hz private-user-title\n'
                   ' Format: 1 (PCM16)\n Channel count: 2\n Client: private-client-name\n')

        class FakeSource:
            def __init__(self, active):
                self.sample = 0
                self.active = active

            def shell(self, command):
                if command == 'dumpsys media.audio_flinger':
                    return flinger
                if command != 'cat /proc/audio':
                    raise AssertionError(command)
                self.sample += 1
                values = dict(a, AFE_DL1_CUR=0x10000040 + self.sample * 64,
                              Audio_on=int(self.active and self.sample > 1))
                return '\n'.join(f'{key} = 0x{value:x}' for key, value in values.items())

        with tempfile.TemporaryDirectory() as temporary, patch('builtins.input', return_value=''), patch.object(m.time, 'sleep'):
            base = Path(temporary)
            active = m.create_output(base / 'active')
            with contextlib.redirect_stdout(io.StringIO()):
                result = m.collect_audio(FakeSource(True), active)
            self.assertEqual(result['state'], 'LIVE_PROFILE_VALIDATED')
            self.assertFalse(result['new_kernel_playback_verified'])
            self.assertTrue((active / 'audio-profile/pd10-audio-profile.h').is_file())
            self.assertFalse(any(b'private-' in f.read_bytes() for f in active.rglob('*') if f.is_file()))
            idle = m.create_output(base / 'idle')
            result = m.collect_audio(FakeSource(False), idle)
            self.assertEqual(result['state'], 'NO_VALID_ACTIVE_PROFILE')
            self.assertFalse((idle / 'audio-profile').exists())


if __name__ == '__main__':
    unittest.main(verbosity=2)
