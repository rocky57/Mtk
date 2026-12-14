#!/usr/bin/env python3
"""Collect actual PD10 SGX binaries and optional live audio evidence privately.

Use --from-dir for an already extracted Android rootfs/system directory. Without
it, use one authorized stock PD10 over ADB. No binaries are executed, no register
writes/root/remount occur, and nothing is imported into a build automatically.
Only Python's standard library is needed; ADB is optional for the live route.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time

MAX_FILE = 32 * 1024 * 1024
MAX_TOTAL = 256 * 1024 * 1024
MAX_FILES = 128
LIB_DIRS = (
    '/system/lib', '/system/lib/egl', '/system/lib/hw',
    '/vendor/lib', '/vendor/lib/egl', '/vendor/lib/hw',
    '/system/vendor/lib', '/system/vendor/lib/egl', '/system/vendor/lib/hw',
)
MODULE_DIRS = ('/system/lib/modules', '/system/modules', '/vendor/lib/modules')
PROGRAMS = ('/system/bin/pvrsrvinit', '/system/bin/pvrsrvctl', '/vendor/bin/pvrsrvinit')
SEEDS = {
    'libEGL_mtk.so', 'libGLESv1_CM_mtk.so', 'libGLESv2_mtk.so',
    'libIMGegl.so', 'libsrv_um.so', 'libusc.so', 'libglslcompiler.so',
    'libpvrANDROID_WSEGL.so', 'libpvr2d.so', 'libPVRScopeServices.so',
    'pvrsrvkm.ko', 'mtklfb.ko', 'mt6575_m4u.ko',
    'libaudio.primary.default.so', 'audio.primary.default.so', 'audio.primary.mt6575.so',
}
LIB_NAME = re.compile(r'[A-Za-z0-9_][A-Za-z0-9_.+-]{0,126}\.so(?:\.[0-9]+)*\Z')
MODULE_NAME = re.compile(r'[A-Za-z0-9_][A-Za-z0-9_.+-]{0,126}\.ko\Z')


class EvidenceError(Exception):
    pass


def allowed_path(path):
    p = PurePosixPath(path)
    if str(p) != path or '..' in p.parts:
        return False
    return (path in PROGRAMS or
            (str(p.parent) in LIB_DIRS and LIB_NAME.fullmatch(p.name) is not None) or
            (str(p.parent) in MODULE_DIRS and MODULE_NAME.fullmatch(p.name) is not None))


def seed_path(path):
    name = PurePosixPath(path).name
    return (name in SEEDS or path in PROGRAMS or
            ('sgx531' in name.lower() and name.startswith(('libEGL_', 'libGLES'))))


def bounded_slice(data, start, size):
    if start < 0 or size < 0 or start > len(data) or size > len(data) - start:
        raise EvidenceError('ELF offset/size outside the file')
    return data[start:start + size]


def cstring(data, offset):
    if offset < 0 or offset >= len(data):
        raise EvidenceError('ELF string offset outside table')
    end = data.find(b'\0', offset)
    if end < 0 or end - offset > 4096:
        raise EvidenceError('ELF unterminated/oversized string')
    try:
        value = data[offset:end].decode('ascii')
    except UnicodeError as exc:
        raise EvidenceError('ELF non-ASCII metadata') from exc
    if any(ord(c) < 32 or ord(c) > 126 for c in value):
        raise EvidenceError('ELF control byte in metadata')
    return value


def elf_metadata(data):
    """Parse bounded ELF32 ARM structures; never use ldd or execute a loader."""
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise EvidenceError('not an ELF32 little-endian file')
    (kind, machine, version, _entry, phoff, shoff, flags, ehsize,
     phsize, phnum, shsize, shnum, shnames) = struct.unpack_from('<HHIIIIIHHHHHH', data, 16)
    if machine != 40 or version != 1 or kind not in (1, 2, 3) or ehsize != 52:
        raise EvidenceError('not a supported ARM ELF executable/shared object/module')
    if phnum > 1024 or shnum > 8192 or (phnum and phsize != 32) or (shnum and shsize != 40):
        raise EvidenceError('invalid/unsupported ELF table dimensions')
    if phnum == 0xffff or shnames == 0xffff or (shoff and not shnum):
        raise EvidenceError('extended ELF indices are not supported')
    bounded_slice(data, phoff, phnum * phsize)
    bounded_slice(data, shoff, shnum * shsize)
    headers = [struct.unpack_from('<IIIIIIII', data, phoff + i * phsize) for i in range(phnum)]
    for h in headers:
        bounded_slice(data, h[1], h[4])
    needed, soname, interpreter = [], None, None
    dynamic = [h for h in headers if h[0] == 2]
    if len(dynamic) > 1:
        raise EvidenceError('multiple ELF dynamic tables')
    if dynamic:
        h = dynamic[0]
        if h[4] % 8 or h[4] > 1024 * 1024:
            raise EvidenceError('invalid ELF dynamic table length')
        entries = []
        terminated = False
        for at in range(h[1], h[1] + h[4], 8):
            tag, value = struct.unpack_from('<iI', data, at)
            if tag == 0:
                terminated = True
                break
            entries.append((tag, value))
        if not terminated:
            raise EvidenceError('unterminated ELF dynamic table')
        strings = [value for tag, value in entries if tag == 5]
        sizes = [value for tag, value in entries if tag == 10]
        refs = [(tag, value) for tag, value in entries if tag in (1, 14)]
        if refs:
            if len(strings) != 1 or len(sizes) != 1 or not 0 < sizes[0] <= 1024 * 1024:
                raise EvidenceError('missing/ambiguous ELF dynamic string table')
            address, length = strings[0], sizes[0]
            mappings = [h[1] + address - h[2] for h in headers if h[0] == 1 and
                        h[2] <= address and address - h[2] <= h[4] and
                        length <= h[4] - (address - h[2])]
            if len(mappings) != 1:
                raise EvidenceError('ELF dynamic string table not file-backed uniquely')
            table = bounded_slice(data, mappings[0], length)
            for tag, offset in refs:
                value = cstring(table, offset)
                if not LIB_NAME.fullmatch(value):
                    raise EvidenceError('unsafe/non-library ELF dependency name')
                if tag == 1:
                    needed.append(value)
                elif soname is not None and soname != value:
                    raise EvidenceError('conflicting ELF SONAME')
                else:
                    soname = value
    for h in headers:
        if h[0] == 3:
            if interpreter is not None:
                raise EvidenceError('multiple ELF interpreters')
            interpreter = cstring(bounded_slice(data, h[1], h[4]), 0)
    modinfo = {}
    if shnum:
        if shnames >= shnum:
            raise EvidenceError('ELF section names index outside table')
        sections = [struct.unpack_from('<IIIIIIIIII', data, shoff + i * shsize) for i in range(shnum)]
        s = sections[shnames]
        names = bounded_slice(data, s[4], s[5]) if shnames else b'\0'
        for s in sections:
            if s[1] != 8:  # SHT_NOBITS has no file contents.
                bounded_slice(data, s[4], s[5])
            name = cstring(names, s[0]) if s[0] else ''
            if name == '.modinfo':
                for item in bounded_slice(data, s[4], s[5]).split(b'\0'):
                    if item.startswith((b'vermagic=', b'version=', b'srcversion=')) and len(item) <= 512:
                        key, value = item.decode('ascii', errors='replace').split('=', 1)
                        if all(32 <= ord(c) < 127 for c in value):
                            modinfo[key] = value
    hints = []
    for match in re.finditer(rb'[\x20-\x7e]{8,180}', data):
        value = match.group()
        if any(marker in value for marker in (b'905891', b'PowerVR', b'SGX531', b'DDK')):
            hints.append(value.decode('ascii'))
            if len(hints) == 8:
                break
    return {
        'class': 32, 'endian': 'little', 'machine': 'ARM', 'type': kind,
        'eabi_version': (flags >> 24) & 255, 'flags_hex': f'0x{flags:08x}',
        'float_abi_flag': 'hard' if flags & 0x400 else 'soft' if flags & 0x200 else 'unspecified',
        'needed': sorted(set(needed)), 'soname': soname, 'interpreter': interpreter,
        'bionic_evidence': 'libc.so' in needed or interpreter == '/system/bin/linker',
        'module': modinfo, 'version_strings_not_abi_proof': hints,
    }


def read_regular(path):
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | getattr(os, 'O_NOFOLLOW', 0))
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode) or not 0 < st.st_size <= MAX_FILE:
            raise EvidenceError('not a bounded nonempty regular file')
        with os.fdopen(fd, 'rb', closefd=False) as handle:
            data = handle.read(MAX_FILE + 1)
        if len(data) != st.st_size or len(data) > MAX_FILE:
            raise EvidenceError('file changed size during collection')
        return data
    finally:
        os.close(fd)


class DirectorySource:
    kind = 'extracted-directory'

    def __init__(self, root):
        self.root = Path(root).expanduser().resolve(strict=True)
        if not self.root.is_dir():
            raise EvidenceError('--from-dir must be an extracted Android rootfs or system directory')
        self.system_only = not (self.root / 'system').is_dir() and (self.root / 'lib').is_dir()
        self.properties = {'board_match': 'UNVERIFIED_IMAGE_VARIANT'}

    def local(self, remote):
        if not allowed_path(remote):
            raise EvidenceError('path outside the capture allowlist')
        if self.system_only:
            if not remote.startswith('/system/'):
                return None
            relative = remote[len('/system/'):]
        else:
            relative = remote.lstrip('/')
        target = self.root / relative
        for item in (target, *target.parents):
            if item == self.root:
                break
            if item.is_symlink():
                return None
        return target

    def inventory(self):
        paths = set()
        for directory in LIB_DIRS + MODULE_DIRS:
            probe = self.local(directory + ('/probe.so' if directory in LIB_DIRS else '/probe.ko'))
            if probe is None or not probe.parent.is_dir():
                continue
            for file in probe.parent.iterdir():
                remote = directory + '/' + file.name
                if allowed_path(remote) and not file.is_symlink() and file.is_file():
                    paths.add(remote)
        for remote in PROGRAMS:
            file = self.local(remote)
            if file is not None and file.is_file() and not file.is_symlink():
                paths.add(remote)
        if len(paths) > 8192:
            raise EvidenceError('Android library inventory exceeds the limit')
        return paths

    def read(self, remote):
        file = self.local(remote)
        if file is None:
            raise EvidenceError('symlinks are excluded from collection')
        return read_regular(file)


class AdbSource:
    kind = 'live-stock-adb'

    def __init__(self, serial=None):
        adb = shutil.which('adb')
        if not adb:
            raise EvidenceError('ADB not installed; use --from-dir or install android-tools')
        self.command = [adb] + (['-s', serial] if serial else [])
        if self.run(['get-state']).strip() != b'device':
            raise EvidenceError('select one authorized stock PD10 with --serial')
        board = self.shell('getprop ro.product.board').strip()
        if board != 'yecon75_tb_ics':
            raise EvidenceError('live capture requires stock ro.product.board=yecon75_tb_ics')
        self.properties = {'board_hint': board, 'board_match': 'REPORTED_STOCK_BOARD_NOT_BINARY_IDENTITY'}
        for key in ('ro.board.platform', 'ro.product.cpu.abi', 'ro.build.version.release'):
            value = self.shell('getprop ' + key).strip()
            if re.fullmatch(r'[A-Za-z0-9_. -]{0,80}', value):
                self.properties[key] = value

    def run(self, args, timeout=30):
        try:
            result = subprocess.run(self.command + args, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, timeout=timeout, check=False)
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise EvidenceError('ADB command unavailable or timed out') from exc
        if result.returncode or len(result.stdout) > 1024 * 1024:
            raise EvidenceError('ADB read failed (check one authorized device and file access)')
        return result.stdout

    def shell(self, command):
        return self.run(['shell', command]).decode('utf-8', errors='replace').replace('\r\n', '\n')

    def inventory(self):
        # All paths and shell fragments here are fixed constants. Skip symbolic
        # links at every path component; do not follow a library into /data.
        lines = []
        for directory in LIB_DIRS + MODULE_DIRS:
            parts = PurePosixPath(directory).parts[1:]
            parents = ['/' + '/'.join(parts[:i]) for i in range(1, len(parts) + 1)]
            checks = ' && '.join('[ ! -L ' + p + ' ]' for p in parents)
            pattern = '*.so*' if directory in LIB_DIRS else '*.ko'
            lines.append(f'if {checks}; then for f in {directory}/{pattern}; do '
                         '[ -f "$f" ] && [ ! -L "$f" ] && printf "%s\\n" "$f"; done; fi')
        for file in PROGRAMS:
            parts = PurePosixPath(file).parts[1:]
            checks = ' && '.join('[ ! -L /' + '/'.join(parts[:i]) + ' ]' for i in range(1, len(parts) + 1))
            lines.append(f'if {checks} && [ -f {file} ]; then printf "%s\\n" {file}; fi')
        lines.append('true')
        output = self.shell('\n'.join(lines))
        paths = {line for line in output.splitlines() if allowed_path(line)}
        if len(paths) > 8192:
            raise EvidenceError('Android library inventory exceeds the limit')
        return paths

    def read(self, remote):
        if not allowed_path(remote):
            raise EvidenceError('path outside the capture allowlist')
        size = self.shell('wc -c < ' + remote).strip()
        if not size.isdecimal() or not 0 < int(size) <= MAX_FILE:
            raise EvidenceError('remote file empty or over size limit')
        with tempfile.TemporaryDirectory(prefix='pd10-adb-') as directory:
            local = Path(directory) / 'blob'
            self.run(['pull', remote, str(local)], timeout=60)
            data = read_regular(local)
        if len(data) != int(size):
            raise EvidenceError('remote file changed size during collection')
        return data


def private_file(path, data):
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'wb') as handle:
        handle.write(data)


def create_output(path):
    path = Path(path).expanduser().absolute()
    for parent in (path, *path.parents):
        if (parent / '.git').exists():
            raise EvidenceError('private stock capture must be outside a Git checkout')
        if parent.is_symlink():
            raise EvidenceError('output path may not contain symbolic links')
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    path.mkdir(mode=0o700)  # Refuse reuse or overwrite of a previous capture.
    if stat.S_IMODE(path.stat().st_mode) != 0o700:
        raise EvidenceError('output filesystem cannot enforce private permissions; use Termux home')
    return path


def profile_module():
    file = Path(__file__).resolve().parents[1] / 'native' / 'audio-profile.py'
    spec = importlib.util.spec_from_file_location('pd10_verified_audio', file)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def clean_flinger(text):
    """Retain stream format only; never save package/client/track information."""
    result = []
    in_output = False
    for line in text.splitlines():
        if re.match(r'^\s*(?:Output|Playback|Record|Input)\s+thread\b', line, re.I):
            in_output = bool(re.match(r'^\s*(?:Output|Playback)\s+thread\b', line, re.I))
            if in_output:
                result.append('Output thread (stream metadata only):')
        elif in_output:
            match = re.match(r'^\s*standby\s*[:=]\s*(yes|no|true|false|1|0)\b', line, re.I)
            if match:
                result.append('Standby: ' + match[1].lower())
                continue
            for pattern, label in ((r'mSampleRate|sample\s*rate', 'Sample rate'),
                                   (r'mFormat|format', 'Format'),
                                   (r'mChannelCount|channel\s*count', 'Channel count')):
                match = re.match(r'^\s*(?:' + pattern + r')\s*[:=]\s*(0x[0-9a-f]+|[0-9]+)\b', line, re.I)
                if match and len(match[1]) <= 10:
                    result.append(label + ': ' + str(int(match[1], 16 if match[1].lower().startswith('0x') else 10)))
                    break
    return '\n'.join(result) + '\n'


def collect_audio(source, output):
    module = profile_module()
    fields = set(module.AFE) | set(module.ABB) | {
        'AFE_DAC_CON0', 'AFE_DL1_BASE', 'AFE_DL1_CUR', 'AFE_DL1_END',
        'Audio_on', 'Speech_on', 'Record_on', 'BGS_on', 'VT_on', 'TTY_on',
    }
    audio = output / 'audio'
    audio.mkdir(mode=0o700)

    def snapshot(name):
        raw = source.shell('cat /proc/audio')
        values = module.parse(raw)
        text = ''.join(f'{key} = 0x{values[key]:x}\n' for key in sorted(fields & values.keys()))
        private_file(audio / name, text.encode())
        return text

    input('Zatrzymaj muzykę w stock Androidzie i naciśnij Enter (próbka idle): ')
    snapshot('audio-idle.txt')
    input('Włącz utwór na wbudowanym głośniku PD10, przy małej głośności. '
          'Naciśnij Enter dopiero, gdy słyszysz dźwięk: ')
    before = clean_flinger(source.shell('dumpsys media.audio_flinger'))
    samples = []
    for number in range(1, 6):
        samples.append(snapshot(f'audio-playing-{number}.txt'))
        if number != 5:
            time.sleep(0.35)
    after = clean_flinger(source.shell('dumpsys media.audio_flinger'))
    private_file(audio / 'audio-flinger-before.txt', before.encode())
    private_file(audio / 'audio-flinger.txt', after.encode())
    try:
        if module.sample_rate(before) != module.sample_rate(after):
            raise ValueError('AudioFlinger format changed during capture')
        rate, registers = module.validate(samples, after)
        module.emit(rate, registers, output / 'audio-profile')
        (output / 'audio-profile').chmod(0o700)
        for file in (output / 'audio-profile').iterdir():
            file.chmod(0o600)
        return {'state': 'LIVE_PROFILE_VALIDATED', 'rate_hz': rate,
                'speaker_reported_by_operator': True, 'new_kernel_playback_verified': False}
    except ValueError as exc:
        return {'state': 'NO_VALID_ACTIVE_PROFILE', 'reason': str(exc),
                'speaker_reported_by_operator': True, 'new_kernel_playback_verified': False}


def collect(source, output, audio=False):
    paths = source.inventory()
    by_name = {}
    for path in sorted(paths):
        by_name.setdefault(PurePosixPath(path).name, []).append(path)
    pending = sorted(path for path in paths if seed_path(path))
    processed, files, errors = set(), [], []
    total = 0
    while pending:
        remote = pending.pop(0)
        if remote in processed:
            continue
        processed.add(remote)
        if len(processed) > MAX_FILES:
            errors.append({'path': remote, 'reason': 'capture file-count limit reached'})
            break
        try:
            data = source.read(remote)
            metadata = elf_metadata(data)
            expected = 1 if remote.endswith('.ko') else (2, 3) if remote in PROGRAMS else 3
            if metadata['type'] not in (expected if isinstance(expected, tuple) else (expected,)):
                raise EvidenceError('ELF type does not match library/program/module role')
            if total + len(data) > MAX_TOTAL:
                raise EvidenceError('capture byte limit reached')
            local = 'files' + remote
            private_file(output / local, data)
            total += len(data)
            files.append({'source_path': remote, 'path': local, 'size': len(data),
                          'sha256': hashlib.sha256(data).hexdigest(), 'elf': metadata})
            for name in metadata['needed']:
                pending.extend(path for path in by_name.get(name, []) if path not in processed)
        except (OSError, EvidenceError) as exc:
            errors.append({'path': remote, 'reason': str(exc)})
    found = {PurePosixPath(item['source_path']).name for item in files}
    requirements = {
        'original_kernel_services': 'pvrsrvkm.ko' in found,
        'original_display_module': 'mtklfb.ko' in found,
        'vendor_egl': any(name == 'libEGL_mtk.so' or
                          (name.startswith('libEGL_') and 'sgx531' in name.lower()) for name in found),
        'vendor_gles2': any(name == 'libGLESv2_mtk.so' or
                            (name.startswith('libGLESv2_') and 'sgx531' in name.lower()) for name in found),
    }
    dependencies, ambiguous = {}, []
    for item in files:
        for name in item['elf']['needed']:
            matches = [f for f in files if PurePosixPath(f['source_path']).name == name]
            dependencies[name] = [f['source_path'] for f in matches]
            if len({f['sha256'] for f in matches}) > 1 and name not in ambiguous:
                ambiguous.append(name)
    report = {
        'schema': 1, 'source_type': source.kind, 'source_properties': source.properties,
        'bytes_collected': total, 'files': files, 'errors': errors,
        'candidate_components': requirements, 'dependency_candidates': dependencies,
        'missing_dependencies': sorted(name for name, candidates in dependencies.items() if not candidates),
        'ambiguous_dependencies': sorted(ambiguous),
        'gpu_3d_verified': False, 'linux_5_19_abi_verified': False,
        'state': 'COLLECTED_FOR_PORTING' if files else 'NO_ELF_CANDIDATES_COLLECTED',
        'audio': {'state': 'NOT_REQUESTED'},
    }
    if audio:
        try:
            report['audio'] = collect_audio(source, output)
        except (OSError, ValueError, EvidenceError, EOFError) as exc:
            report['audio'] = {'state': 'CAPTURE_INCOMPLETE', 'reason': str(exc)}
    private_file(output / 'manifest.json', (json.dumps(report, indent=2, ensure_ascii=False) + '\n').encode())
    note = (
        'Private original Android binary evidence; keep outside the public repository.\n'
        'ELF and dependency checks do not qualify the Linux 5.19 kernel/userspace ABI.\n'
        'Original modules may target Linux 3.0; Android libc.so implies Bionic, not glibc.\n'
        'No module/library was loaded; no SGX rendering test was run.\n'
        'Extracted ROM files do not establish an exact match to the physical PD10.\n'
        'Any audio-profile directory contains only existing-validator-approved live samples;\n'
        'it is not copied into a build automatically and does not prove new-kernel sound.\n'
    )
    private_file(output / 'README.txt', note.encode())
    sums = []
    for file in sorted(output.rglob('*')):
        if file.is_file():
            file.chmod(0o600)
            sums.append(f'{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.relative_to(output).as_posix()}\n')
    private_file(output / 'SHA256SUMS', ''.join(sums).encode())
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--from-dir', type=Path, help='extracted Android rootfs or system (read-only input)')
    parser.add_argument('--serial', help='authorized ADB device; serial is never written to the report')
    parser.add_argument('--audio', action='store_true', help='optional interactive live speaker capture')
    parser.add_argument('--output', type=Path, help='new private destination outside a Git checkout')
    args = parser.parse_args(argv)
    if args.from_dir and (args.serial or args.audio):
        parser.error('--audio/--serial require live ADB; extracted images are static evidence only')
    os.umask(0o077)
    try:
        source = DirectorySource(args.from_dir) if args.from_dir else AdbSource(args.serial)
        output = args.output or (Path.home() / '.local/share/pd10-stock' /
                                (time.strftime('%Y%m%d-%H%M%S', time.gmtime()) + '-' + os.urandom(4).hex()))
        if isinstance(source, DirectorySource) and source.root in output.expanduser().absolute().parents:
            raise EvidenceError('output must be outside the read-only source tree')
        output = create_output(output)
        report = collect(source, output, args.audio)
    except (OSError, EvidenceError) as exc:
        print(f'COLLECTION FAILED: {exc}', file=sys.stderr)
        return 1
    print(f'Collected {len(report["files"])} actual ARM ELF files, {report["bytes_collected"]} bytes: {output}')
    print('GPU_3D=UNVERIFIED; original kernel/userspace ABI remains to be ported and tested.')
    print(f'Audio: {report["audio"]["state"]}. Manifest and SHA256SUMS are in the private destination.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
