"""Pin previous PD10 state identifiers from verified main packaging jobs."""
import hashlib
import io
import os
import re
import subprocess
import json
import zipfile
from pathlib import Path

API = 'repos/rocky57/Mtk/actions/'
LIMIT = 32 * 1024 * 1024


def extract(blob):
    with zipfile.ZipFile(io.BytesIO(blob)) as archive:
        for item in archive.infolist():
            if not re.fullmatch(r'build/\d+_Incremental ARM build and verified SYSTEM packaging\.txt', item.filename):
                continue
            if item.file_size > LIMIT:
                continue
            data = archive.read(item)
            # Ignore self-tests with synthetic images. Use the final packaged pair.
            if b'PASS: verified image pair:' not in data:
                continue
            matches = re.findall(
                rb'PASS: full immutable SYSTEM verified: ([0-9]+)/134217728 bytes; 1 MiB scratch; 401604608 bytes ext4 state; full raw image 536870912 bytes\r?\n'
                rb'[^\r\n]*PASS: BOOTIMG \+ SYSTEM \+ state match exact archive id ([a-f0-9]{64})\r?$',
                data, re.M)
            if matches and 1048576 <= int(matches[-1][0]) <= 134217728:
                return matches[-1][1].decode()


def api(path):
    return subprocess.run(['gh','api',API+path], check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, timeout=18).stdout


def image_id(blob, expected):
    if expected != 'sha256:' + hashlib.sha256(blob).hexdigest():
        raise ValueError('artifact digest mismatch')
    with zipfile.ZipFile(io.BytesIO(blob)) as archive:
        marker = archive.getinfo('system-id.txt')
        cpio = archive.getinfo('system-rootfs.cpio')
        if marker.file_size != 65 or not 1048576 <= cpio.file_size <= 268435456:
            raise ValueError('unexpected image metadata size')
        value = archive.read(marker)
        if not re.fullmatch(rb'[a-f0-9]{64}\n', value):
            raise ValueError('invalid system ID')
        with archive.open(cpio) as stream:
            actual = hashlib.file_digest(stream, 'sha256').hexdigest()
        if actual != value[:64].decode():
            raise ValueError('system ID does not match rootfs')
        return actual


def artifact_id(run):
    records = json.loads(api('runs/%d/artifacts' % run['id']))['artifacts']
    for item in records:
        if item['expired'] or item['name'] != 'PD10-v32.6-EXPERIMENTAL-%d' % run['run_number']:
            continue
        if item['size_in_bytes'] > 160 * 1024 * 1024 or not item.get('digest'):
            continue
        return image_id(api('artifacts/%d/zip' % item['id']), item['digest'])


def main():
    if os.environ.get('GITHUB_REPOSITORY') != 'rocky57/Mtk':
        raise SystemExit('Unexpected repository')
    runs = json.loads(api('workflows/build-pd10.yml/runs?branch=main&event=push&status=success&per_page=30'))
    ids = set()
    for run in runs['workflow_runs']:
        if (run['head_branch'],run['event'],run['conclusion'],run['head_repository']['full_name']) != ('main','push','success','rocky57/Mtk'):
            continue
        try:
            value = extract(api('runs/%d/logs' % run['id']))
        except (subprocess.SubprocessError, zipfile.BadZipFile):
            value = None
        if not value:
            try:
                value = artifact_id(run)
            except (subprocess.SubprocessError, zipfile.BadZipFile, KeyError, ValueError) as err:
                print('Skipping build', run['run_number'], type(err).__name__, flush=True)
                continue
        if value:
            ids.add(value)
            print('Verified prior state',run['run_number'],value[:32])
    if not ids:
        raise SystemExit('No verified state IDs found. Refusing to build migration image.')
    Path('current/payload/emmc/prior-state.ids').write_text(''.join(i+'\n' for i in sorted(ids)))


if __name__ == '__main__':
    main()
