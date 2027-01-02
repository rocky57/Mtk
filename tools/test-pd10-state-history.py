"""Offline checks for the GitHub Actions packaging log parser."""
import io
import runpy
import zipfile
from pathlib import Path

extract = runpy.run_path(str(Path(__file__).with_name('pd10-state-history.py')))['extract']
def parse(n, identifier, step='Incremental ARM build and verified SYSTEM packaging'):
    data = io.BytesIO()
    with zipfile.ZipFile(data,'w') as archive:
        archive.writestr('build/12_'+step+'.txt',
            f'2027-01-02T00:01:02Z PASS: full immutable SYSTEM verified: {n}/134217728 bytes; 1 MiB scratch; 401604608 bytes ext4 state; full raw image 536870912 bytes\r\n'
            f'2027-01-02T00:01:02Z PASS: BOOTIMG + SYSTEM + state match exact archive id {identifier}\r\n'
            'PASS: verified image pair: /work/out\n')
    return extract(data.getvalue())

assert parse(19047756,'a'*64) == 'a'*64
assert not parse(4096,'b'*64)
assert not parse(19047756,'x'*64)
assert not parse(19047756,'c'*64,'Tests')
print('PASS: production log, synthetic image, malformed ID and wrong job step')

import hashlib
image_id = runpy.run_path(str(Path(__file__).with_name('pd10-state-history.py')))['image_id']
root = b'A' * 1048576
digest = hashlib.sha256(root).hexdigest()
for marker in [digest, '0' * 64]:
    data = io.BytesIO()
    with zipfile.ZipFile(data,'w') as archive:
        archive.writestr('system-id.txt',marker+'\n')
        archive.writestr('system-rootfs.cpio',root)
    blob = data.getvalue()
    tag = 'sha256:' + hashlib.sha256(blob).hexdigest()
    for expected in [tag,'sha256:wrong']:
        try:
            result = image_id(blob,expected)
        except ValueError:
            assert marker != digest or expected != tag
        else:
            assert expected == tag and marker == digest and result == digest
print('PASS: archive digest and rootfs ID verified, tampered inputs rejected')
