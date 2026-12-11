#!/usr/bin/env python3
"""Create the CI v29.2 wrapper with a reviewed bootstrap overlay.

Historical snapshots and cached toolchains are not modified. Repack regenerates
the source manifest and embedded-payload digest after applying this overlay.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True
TOOLS = Path(__file__).resolve().parent
TOOLCHAIN = 'localhost/tabletos-pd10-toolchain:bookworm-armhf-v1'
OLD_TOOLS = '''apt-get update -qq
apt-get install -y --no-install-recommends ca-certificates git gcc g++ make bc bison flex libssl-dev libelf-dev python3 xz-utils gzip cpio rsync file binutils gcc-arm-linux-gnueabihf libc6-dev-armhf-cross dpkg-dev
'''
NEW_TOOLS = '''# CI already restored or built the original Bookworm compiler image.
for tool in git gcc g++ make bc bison flex python3 xz gzip cpio rsync file dpkg-deb arm-linux-gnueabihf-gcc arm-linux-gnueabihf-readelf; do
 command -v "$tool" >/dev/null || { echo "Missing cached toolchain command: $tool; run tools/ci-images.sh old first" >&2; exit 1; }
done
echo 'CACHE HIT: using prepared Bookworm ARM compiler; installing only target BusyBox below'
'''
OLD_BUSYBOX = '''(cd deps; apt-get download busybox-static:armhf; dpkg-deb -x busybox-static_*_armhf.deb busybox)
BB=$(find deps/busybox -type f -name busybox -print -quit)
[ -n "$BB" ]; cp "$BB" ramdisk/busybox
arm-linux-gnueabihf-readelf -h ramdisk/busybox | grep -Eq 'Machine:.*ARM'
if arm-linux-gnueabihf-readelf -l ramdisk/busybox | grep -q INTERP; then echo 'BusyBox must be static' >&2; exit 1; fi
'''
NEW_BUSYBOX = '''(cd deps; apt-get download busybox-static:armhf)
shopt -s nullglob
busybox_packages=(deps/busybox-static_*_armhf.deb)
[[ ${#busybox_packages[@]} == 1 ]] || { echo 'Expected exactly one busybox-static ARMHF package' >&2; exit 1; }
busybox_package=${busybox_packages[0]}
[[ $(dpkg-deb -f "$busybox_package" Package) == busybox-static && $(dpkg-deb -f "$busybox_package" Architecture) == armhf ]] || { echo 'Unexpected BusyBox package identity' >&2; exit 1; }
dpkg-deb -x "$busybox_package" deps/busybox
python3 /work/pd10-bootstrap-busybox.py deps/busybox ramdisk/busybox
arm-linux-gnueabihf-readelf -h ramdisk/busybox > deps/busybox-elf-header.txt
arm-linux-gnueabihf-readelf -l ramdisk/busybox > deps/busybox-elf-segments.txt
'''


def replace_once(text, old, new, description):
    if text.count(old) != 1:
        raise ValueError('unexpected v29.2 source; cannot apply ' + description)
    return text.replace(old, new, 1)


def prepare(snapshot, assets, output):
    snapshot, assets, output = Path(snapshot), Path(assets), Path(output)
    if output.exists():
        raise FileExistsError('Refusing to overwrite: ' + str(output))
    info = json.loads((snapshot / 'snapshot.json').read_text())
    if info.get('script') != 'Build-PD10-v29.2-Manjaro.sh':
        raise ValueError('CI overlay applies only to the original v29.2 bootstrap')
    builder = (snapshot / 'payload/build-container.sh').read_text()
    builder = replace_once(builder, OLD_TOOLS, NEW_TOOLS, 'cached toolchain reuse')
    builder = replace_once(builder, OLD_BUSYBOX, NEW_BUSYBOX, 'canonical BusyBox selection')
    wrapper = (snapshot / 'wrapper.sh.in').read_text()
    wrapper = replace_once(wrapper, 'podman run --rm --volume',
                           'podman run --pull=never --rm --volume', 'no image pull')
    wrapper = replace_once(wrapper, 'docker.io/library/debian:bookworm-slim bash /work/build-container.sh',
                           TOOLCHAIN + ' bash /work/build-container.sh', 'cached image selection')
    helper = (TOOLS / 'bootstrap-busybox.py').read_bytes()
    spec = importlib.util.spec_from_file_location('mtk_ci_repack', TOOLS / 'repack.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(prefix='pd10-bootstrap-overlay-') as directory:
        staged = Path(directory) / 'snapshot'
        shutil.copytree(snapshot, staged, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
        (staged / 'payload/build-container.sh').write_text(builder)
        (staged / 'wrapper.sh.in').write_text(wrapper)
        helper_path = staged / 'payload/pd10-bootstrap-busybox.py'
        helper_path.write_bytes(helper)
        helper_path.chmod(0o644)
        manifest = staged / 'payload/SHA256SUMS-source'
        body = manifest.read_text()
        if 'pd10-bootstrap-busybox.py' in body:
            raise ValueError('unexpected helper in historical source manifest')
        manifest.write_text(body.rstrip('\n') + '\n' + hashlib.sha256(helper).hexdigest() +
                            '  ./pd10-bootstrap-busybox.py\n')
        module.repack(staged, assets, output, public=True)
    print('PASS: CI-only bootstrap overlay; original history and cache keys unchanged')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshot', type=Path)
    parser.add_argument('--assets', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    try:
        prepare(args.snapshot, args.assets, args.output)
    except (OSError, ValueError) as exc:
        parser.exit(1, 'Bootstrap overlay failed: %s\n' % exc)


if __name__ == '__main__':
    main()
