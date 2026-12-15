#!/usr/bin/env python3
"""Check real media sources against Docker COPY, without requiring an ARM toolchain."""
import re
import shlex
import shutil
import tempfile
from pathlib import Path

p = Path(__file__).resolve().parents[1]
docker = (p / 'Dockerfile').read_text()
include = re.compile(r'^\s*#\s*include\s*"([^"\n]+)"', re.M)

def check(copy_line):
    words = shlex.split(copy_line)
    assert words[0] == 'COPY' and words[-1] == '/tmp/pd10-media-preflight/', words
    with tempfile.TemporaryDirectory(prefix='pd10-media-copy-') as td:
        stage = Path(td)
        for pattern in words[1:-1]:
            matches = sorted(p.glob(pattern))
            assert matches, ('COPY source missing', pattern)
            for source in matches:
                assert source.is_file(), source
                dest = stage / source.name
                assert not dest.exists(), ('COPY collision', source.name)
                shutil.copyfile(source, dest)
                assert dest.read_bytes() == source.read_bytes()
        assert (stage / 'build-media.sh').is_file(), 'missing build-media.sh'
        visited = set()
        def visit(f):
            f = f.resolve()
            assert f.is_relative_to(stage.resolve()), ('include outside stage', f)
            assert f.is_file(), ('missing local include', f.name)
            if f in visited:
                return
            visited.add(f)
            for header in include.findall(f.read_text()):
                visit(f.parent / header)
        visit(stage / 'pd10-media.c')
        assert (stage / 'pd10-audio-diagnostics.h') in visited, 'diagnostic header not exercised'
        return sorted(f.name for f in visited)

lines = [line for line in docker.splitlines() if line.startswith('COPY ') and line.endswith('/tmp/pd10-media-preflight/')]
assert len(lines) == 1, lines
print('PASS: Docker COPY local C/header closure:', ', '.join(check(lines[0])))
old = 'COPY build-media.sh media/pd10-media.c media/pd10-pcm-resample.h media/pd10-photo.h /tmp/pd10-media-preflight/'
try:
    check(old)
except AssertionError as error:
    assert 'pd10-audio-diagnostics.h' in str(error), error
    print('PASS: old Docker COPY reproduces missing pd10-audio-diagnostics.h')
else:
    raise AssertionError('Old broken COPY unexpectedly passed')
# Verify source cache inputs and wrapper/image revision agreement.
wrapper_path = p.parent / 'wrapper.sh.in'
if wrapper_path.is_file():
    wrapper = wrapper_path.read_text()
    for kind, filename in [('media', 'Dockerfile'), ('wlan', 'Dockerfile.wlan')]:
        label = 'org.tabletos.pd10.' + kind + '-revision'
        match = re.search(r'LABEL ' + re.escape(label) + r'="(\d+)"', (p / filename).read_text())
        assert match and f'{label} {match[1]};' in wrapper, (filename, label)
    print('PASS: media/WLAN image revision agrees with wrapper')
else:
    print('SKIP: wrapper source not included in standalone payload')
