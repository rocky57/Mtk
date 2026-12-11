#!/usr/bin/env python3
"""BusyBox selection and the real public CI staging path; no target build.

ELF fixtures are small parsable ARM images, never executed. The wrapper build
uses a command-recording fake Podman which only writes a checksum fixture.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / 'tools'
SNAPSHOT = ROOT / 'history/Build-PD10-v29.2-Manjaro'
TOOLCHAIN = 'localhost/tabletos-pd10-toolchain:bookworm-armhf-v1'


def arm_elf(kind=2, interp=False, dynamic=None, thumb=False):
    """ELF32 with a file-backed executable LOAD; code is not run by tests."""
    data = bytearray(256)
    ident = b'\x7fELF' + bytes([1, 1, 1, 0]) + bytes(8)
    phnum = 1 + int(interp) + int(dynamic is not None)
    struct.pack_into('<16sHHIIIIIHHHHHH', data, 0, ident, kind, 40, 1,
                     0x10080 | int(thumb), 52, 0, 0x5000400, 52, 32,
                     phnum, 0, 0, 0)
    struct.pack_into('<IIIIIIII', data, 52, 1, 0, 0x10000, 0x10000,
                     len(data), len(data), 5, 0x1000)
    data[128:132] = b'\x1e\xff\x2f\xe1'
    index = 1
    if interp:
        value = b'/lib/ld-linux-armhf.so.3\0'
        struct.pack_into('<IIIIIIII', data, 52 + 32 * index, 3, 160, 0x100a0,
                         0x100a0, len(value), len(value), 4, 1)
        data[160:160 + len(value)] = value
        index += 1
    if dynamic is not None:
        struct.pack_into('<IIIIIIII', data, 52 + 32 * index, 2, 208, 0x100d0,
                         0x100d0, len(dynamic), len(dynamic), 6, 4)
        data[208:208 + len(dynamic)] = dynamic
    return bytes(data)


def patched(data, fmt, offset, value):
    result = bytearray(data)
    struct.pack_into(fmt, result, offset, value)
    return bytes(result)


def run(argv, **kwargs):
    return subprocess.run(argv, capture_output=True, text=True, **kwargs)


def tree_digest(directory):
    return {p.relative_to(directory).as_posix():
            (hashlib.sha256(p.read_bytes()).hexdigest(), stat.S_IMODE(p.stat().st_mode))
            for p in directory.rglob('*') if p.is_file() and
            '__pycache__' not in p.parts and p.suffix != '.pyc'}


class BusyBox(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='pd10-busybox-test-')
        self.root = Path(self.temp.name)
        self.package = self.root / 'package'
        self.package.mkdir()
        self.output = self.root / 'ramdisk/busybox'

    def tearDown(self):
        self.temp.cleanup()

    def candidate(self, data, name='bin/busybox'):
        path = self.package / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        path.chmod(0o644)
        return path

    def install(self):
        return run([sys.executable, str(TOOLS / 'bootstrap-busybox.py'),
                    str(self.package), str(self.output)])

    def assert_installed(self, data):
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.output.read_bytes(), data)
        self.assertEqual(stat.S_IMODE(self.output.stat().st_mode), 0o755)
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])

    def assert_rejected_atomically(self):
        self.output.parent.mkdir(exist_ok=True)
        self.output.write_bytes(b'previous verified executable')
        self.output.chmod(0o700)
        before = self.output.stat()
        result = self.install()
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.output.read_bytes(), b'previous verified executable')
        after = self.output.stat()
        self.assertEqual((after.st_ino, after.st_mtime_ns, after.st_mode),
                         (before.st_ino, before.st_mtime_ns, before.st_mode))
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])

    def test_text_hook_created_first_cannot_replace_the_binary(self):
        # Debian ships both basenames. Creating usr/share first reproduces
        # the layout which made the old unconstrained find pick the hook.
        hook = self.candidate(b'BUSYBOX=y\n', 'usr/share/initramfs-tools/conf-hooks.d/busybox')
        binary = arm_elf()
        self.candidate(binary)
        old = run(['find', str(self.package), '-type', 'f', '-name', 'busybox', '-print', '-quit'])
        self.assertEqual(old.returncode, 0, old.stderr)
        # Directory iteration order is not portable; regardless of that
        # order the production selector must ignore the textual candidate.
        self.assertIn(Path(old.stdout.strip()), (hook, self.package / 'bin/busybox'))
        self.output.parent.mkdir()
        self.output.write_bytes(b'old output')
        self.assert_installed(binary)

    def test_usr_bin_and_static_pie(self):
        binary = arm_elf(kind=3, dynamic=struct.pack('<iI', 0, 0), thumb=True)
        self.candidate(binary, 'usr/bin/busybox')
        self.assert_installed(binary)

    def test_usrmerge_alias_is_not_an_ambiguous_second_binary(self):
        binary = arm_elf()
        self.candidate(binary, 'usr/bin/busybox')
        (self.package / 'bin').symlink_to('usr/bin', target_is_directory=True)
        self.assert_installed(binary)

    def test_text_hook_without_a_canonical_binary_fails(self):
        self.candidate(b'BUSYBOX=y\n', 'usr/share/initramfs-tools/conf-hooks.d/busybox')
        self.assert_rejected_atomically()

    def test_corrupt_or_dynamic_elf_cannot_partially_replace_output(self):
        good = arm_elf()
        failures = {
            'empty': b'',
            'text': b'#!/bin/sh\necho not an ELF\n',
            'truncated-header': good[:40],
            'truncated-phdr': good[:70],
            'ELF64': patched(good, '<B', 4, 2),
            'big-endian': patched(good, '<B', 5, 2),
            'wrong-machine': patched(good, '<H', 18, 3),
            'relocatable': patched(good, '<H', 16, 1),
            'PT_INTERP': arm_elf(interp=True),
            'DT_NEEDED-no-interpreter': arm_elf(kind=3, dynamic=struct.pack('<iIiI', 1, 0, 0, 0)),
            'dynamic-incomplete-entry': arm_elf(kind=3, dynamic=b'\0' * 7),
            'dynamic-no-null': arm_elf(kind=3, dynamic=struct.pack('<iI', 5, 0)),
            'phoff-overflow': patched(good, '<I', 28, 0xfffffff0),
            'wrong-phentsize': patched(good, '<H', 42, 31),
            'zero-phnum': patched(good, '<H', 44, 0),
            'segment-outside-file': patched(good, '<I', 68, 257),
            'memsz-less-than-filesz': patched(good, '<I', 72, 255),
            'address-wrap': patched(good, '<I', 60, 0xffffff80),
            'no-load': patched(good, '<I', 52, 4),
            'non-executable-load': patched(good, '<I', 76, 4),
            'entry-outside-file-backed-load': patched(good, '<I', 24, 0x10100),
        }
        for name, image in failures.items():
            with self.subTest(case=name):
                self.candidate(image)
                self.assert_rejected_atomically()

    def test_differing_canonical_binaries_are_rejected(self):
        self.candidate(arm_elf())
        self.candidate(arm_elf(thumb=True), 'usr/bin/busybox')
        self.assert_rejected_atomically()

    def test_candidate_cannot_escape_the_package(self):
        outside = self.root / 'outside'
        outside.write_bytes(arm_elf())
        (self.package / 'bin').mkdir()
        (self.package / 'bin/busybox').symlink_to(outside)
        self.assert_rejected_atomically()

    def test_failed_replace_removes_the_fully_written_temporary_file(self):
        # A directory cannot be atomically replaced by a file. This exercises
        # failure AFTER temporary-file write/fsync, unlike invalid ELF input.
        self.candidate(arm_elf())
        self.output.mkdir(parents=True)
        preserved = self.output / 'sentinel'
        preserved.write_bytes(b'preserve this destination')
        result = self.install()
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(preserved.read_bytes(), b'preserve this destination')
        self.assertEqual(list(self.output.parent.iterdir()), [self.output])


FAKE_COMMAND = r'''#!/usr/bin/env python3
import hashlib, json, os, pathlib, sys
args=sys.argv[1:]
name=pathlib.Path(sys.argv[0]).name
with open(os.environ['PD10_TEST_COMMAND_LOG'],'a') as log:
    log.write(json.dumps([name,*args])+'\n')
if name=='id':
    if args==['-u']:
        print('1000')
        sys.exit(0)
    sys.exit(95)
if name!='podman' or not args or args[0]!='run':
    sys.exit(96)
status=int(os.environ.get('PD10_TEST_PODMAN_STATUS','0'))
if status:
    print('FAKE Podman controlled failure; no target build',file=sys.stderr)
    sys.exit(status)
mount=args[args.index('--volume')+1]
suffix=':/work:rw'
if not mount.endswith(suffix):
    sys.exit(97)
work=pathlib.Path(mount[:-len(suffix)])
if not (work/'pd10-bootstrap-busybox.py').is_file():
    sys.exit(98)
out=work/'out';out.mkdir()
payload=b'checksum fixture only; not an ARM build or image\n'
(out/'fixture.txt').write_bytes(payload)
(out/'SHA256SUMS').write_text(hashlib.sha256(payload).hexdigest()+'  fixture.txt\n')
print('FAKE Podman successful checksum fixture; no ARM build performed')
'''


class PublicBootstrap(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix='pd10-bootstrap-public-test-')
        cls.root = Path(cls.temp.name)
        cls.before = tree_digest(SNAPSHOT)
        # Exercise the entry point used by GitHub Actions, not only the new
        # preparer in isolation. Every source/asset is from the public repo.
        env = dict(os.environ, MTK_CI_ROOT=str(cls.root / 'ci'))
        staged = run(['bash', str(TOOLS / 'ci-prepare.sh')], env=env)
        if staged.returncode:
            raise AssertionError((staged.stdout + staged.stderr)[-6000:])
        cls.wrapper = cls.root / 'ci/scripts/Build-PD10-v29.2-Manjaro.sh'
        if not cls.wrapper.is_file():
            raise AssertionError('ci-prepare did not stage the bootstrap wrapper')

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.case = tempfile.TemporaryDirectory(dir=self.root)
        self.path = Path(self.case.name)
        self.commands = self.path / 'commands.jsonl'
        fake = self.path / 'fake-bin'
        fake.mkdir()
        for name in ('id', 'podman'):
            command = fake / name
            command.write_text(FAKE_COMMAND.replace('#!/usr/bin/env python3',
                                                  '#!' + sys.executable, 1))
            command.chmod(0o755)
        self.env = dict(os.environ,
                        MTK_CI_ROOT=str(self.root / 'ci'),
                        TABLETOS_BUILD_DIR=str(self.path / 'seed build'),
                        PD10_TEST_COMMAND_LOG=str(self.commands),
                        PD10_TEST_PODMAN_STATUS='0', JOBS='2',
                        PATH=str(fake) + os.pathsep + os.environ.get('PATH', '/usr/bin:/bin'))

    def tearDown(self):
        self.case.cleanup()

    def work(self):
        directories = list(Path(self.env['TABLETOS_BUILD_DIR']).glob('TabletOS-Nano-PD10-v29.2-*'))
        self.assertEqual(len(directories), 1)
        return directories[0]

    def test_ci_prepare_public_extraction_and_source_manifest(self):
        result = run(['bash', str(self.wrapper), '--extract-only'], env=self.env)
        self.assertEqual(result.returncode, 0, (result.stdout + result.stderr)[-5000:])
        work = self.work()
        verified = run(['sha256sum', '-c', 'SHA256SUMS-source'], cwd=work)
        self.assertEqual(verified.returncode, 0, verified.stderr)
        helper = work / 'pd10-bootstrap-busybox.py'
        self.assertEqual(helper.read_bytes(), (TOOLS / 'bootstrap-busybox.py').read_bytes())
        self.assertIn('./pd10-bootstrap-busybox.py', (work / 'SHA256SUMS-source').read_text())
        original = SNAPSHOT / 'payload'
        for source in original.rglob('*'):
            if (source.is_file() and '__pycache__' not in source.parts and source.suffix != '.pyc'
                    and source.name not in ('build-container.sh', 'SHA256SUMS-source')):
                self.assertEqual((work / source.relative_to(original)).read_bytes(), source.read_bytes())
        builder = (work / 'build-container.sh').read_text()
        self.assertNotIn('find deps/busybox -type f -name busybox', builder)
        self.assertIn('python3 /work/pd10-bootstrap-busybox.py deps/busybox ramdisk/busybox', builder)
        syntax = run(['bash', '-n', str(work / 'build-container.sh')])
        self.assertEqual(syntax.returncode, 0, syntax.stderr)
        self.assertEqual(tree_digest(SNAPSHOT), self.before, 'historical source was modified')
        self.assertFalse(self.commands.exists(), 'extract-only invoked host/container commands')

    def test_generated_wrapper_uses_cached_image_without_pulling(self):
        result = run(['bash', str(self.wrapper)], env=self.env)
        self.assertEqual(result.returncode, 0, (result.stdout + result.stderr)[-5000:])
        calls = [json.loads(line) for line in self.commands.read_text().splitlines()]
        podman = [call for call in calls if call[0] == 'podman']
        self.assertEqual(len(podman), 1, calls)
        args = podman[0][1:]
        self.assertEqual(args[0], 'run')
        self.assertIn('--pull=never', args)
        self.assertIn('JOBS=2', args)
        self.assertEqual(args[-3:], [TOOLCHAIN, 'bash', '/work/build-container.sh'])
        self.assertNotIn('docker.io/library/debian:bookworm-slim', args)
        self.assertIn('FAKE Podman successful checksum fixture', (self.work() / 'build.log').read_text())
        self.assertEqual(run(['sha256sum', '-c', 'SHA256SUMS'], cwd=self.work() / 'out').returncode, 0)

    def test_container_error_is_returned_and_not_reported_as_success(self):
        result = run(['bash', str(self.wrapper)],
                     env=dict(self.env, PD10_TEST_PODMAN_STATUS='73'))
        self.assertEqual(result.returncode, 73, (result.stdout + result.stderr)[-5000:])
        self.assertIn('FAKE Podman controlled failure', (self.work() / 'build.log').read_text())
        self.assertNotIn('Build output:', result.stdout)
        self.assertFalse((self.work() / 'out/SHA256SUMS').exists())

    def test_prepare_refuses_source_drift_and_existing_output(self):
        changed = self.path / 'changed-snapshot'
        shutil.copytree(SNAPSHOT, changed)
        script = changed / 'payload/build-container.sh'
        script.write_text(script.read_text().replace('BB=$(find deps/busybox', 'OTHER=$(find deps/busybox'))
        output = self.path / 'overlay.sh'
        args = [sys.executable, str(TOOLS / 'prepare-bootstrap.py'), str(changed),
                '--assets', str(ROOT / 'build-assets'), '--output', str(output)]
        result = run(args)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(output.exists())
        output.write_bytes(b'previous wrapper\n')
        args[2] = str(SNAPSHOT)
        result = run(args)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(output.read_bytes(), b'previous wrapper\n')
        self.assertEqual(tree_digest(SNAPSHOT), self.before)


if __name__ == '__main__':
    unittest.main(verbosity=2)
