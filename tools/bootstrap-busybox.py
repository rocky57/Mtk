#!/usr/bin/env python3
"""Install the executable from an extracted Debian ARM busybox-static package.

The package also ships a text conf-hooks.d/busybox. Only the two canonical
binary locations are candidates; a basename search is deliberately not used.
No target binary is executed on the build host.
"""
import argparse
import hashlib
import os
from pathlib import Path
import stat
import struct
import tempfile


def validate_elf(data):
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('expected a complete ELF32 little-endian header')
    fields = struct.unpack_from('<HHIIIIIHHHHHH', data, 16)
    kind, machine, version, entry, phoff, _shoff, _flags, ehsize, phsize, phnum, *_ = fields
    if kind not in (2, 3) or machine != 40 or version != 1 or ehsize != 52:
        raise ValueError('expected an executable ELF32 ARM image')
    if phsize != 32 or not 1 <= phnum < 65535 or phoff < ehsize:
        raise ValueError('invalid program-header table')
    if phoff + phsize * phnum > len(data):
        raise ValueError('truncated program-header table')
    executable_entry = False
    loads = 0
    for i in range(phnum):
        ptype, offset, vaddr, _paddr, filesz, memsz, flags, _align = struct.unpack_from(
            '<IIIIIIII', data, phoff + i * phsize)
        if ptype == 3:
            raise ValueError('BusyBox must be static: PT_INTERP is present')
        if filesz and offset + filesz > len(data):
            raise ValueError('truncated program segment')
        if ptype == 2:
            if not filesz or filesz % 8:
                raise ValueError('invalid dynamic-section bounds')
            terminated = False
            for position in range(offset, offset + filesz, 8):
                tag, _value = struct.unpack_from('<iI', data, position)
                if tag == 0:
                    terminated = True
                    break
                if tag == 1:
                    raise ValueError('BusyBox must be static: DT_NEEDED is present')
            if not terminated:
                raise ValueError('unterminated dynamic section')
        if ptype == 1:
            loads += 1
            if memsz < filesz or vaddr + memsz > 1 << 32:
                raise ValueError('invalid LOAD segment bounds')
            if flags & 1 and filesz and vaddr <= (entry & ~1) < vaddr + filesz:
                executable_entry = True
    if not loads or not executable_entry:
        raise ValueError('no file-backed executable LOAD segment containing entry point')


def select_binary(root):
    root = Path(root).resolve(strict=True)
    candidates, errors, seen = [], [], set()
    for name in ('bin/busybox', 'usr/bin/busybox'):
        path = root / name
        if not path.exists():
            continue
        resolved = path.resolve(strict=True)
        if not resolved.is_relative_to(root):
            raise ValueError('BusyBox path escapes the extracted package: ' + name)
        if resolved in seen:
            continue
        seen.add(resolved)
        if not stat.S_ISREG(resolved.stat().st_mode):
            raise ValueError('BusyBox candidate is not a regular file: ' + name)
        data = resolved.read_bytes()
        try:
            validate_elf(data)
        except ValueError as exc:
            errors.append(name + ': ' + str(exc))
        else:
            candidates.append((path, data))
    if not candidates:
        raise ValueError('no valid static ARM BusyBox at bin/busybox or usr/bin/busybox' +
                         ('; ' + '; '.join(errors) if errors else ''))
    if any(data != candidates[0][1] for _, data in candidates[1:]):
        raise ValueError('ambiguous package: canonical BusyBox binaries differ')
    return candidates[0]


def install(root, destination):
    source, data = select_binary(root)
    destination = Path(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    temp = None
    try:
        with tempfile.NamedTemporaryFile(prefix='.busybox-', dir=destination.parent,
                                         delete=False) as stream:
            temp = Path(stream.name)
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
            os.fchmod(stream.fileno(), 0o755)
        os.replace(temp, destination)
        temp = None
    finally:
        if temp is not None:
            temp.unlink(missing_ok=True)
    print('PASS: selected %s -> %s; static ELF32 ARM; bytes=%d; sha256=%s' %
          (source, destination, len(data), hashlib.sha256(data).hexdigest()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('extracted_package', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    try:
        install(args.extracted_package, args.output)
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, 'BusyBox validation failed: %s\n' % exc)


if __name__ == '__main__':
    main()
