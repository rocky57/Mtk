#!/usr/bin/env python3
"""A 2D PASS, DRM node or EGL files must never turn into a 3D PASS."""
import os
from pathlib import Path
import subprocess
import tempfile

script = Path(__file__).with_name('pd10-driver-status.sh')
subprocess.run(['sh', '-n', str(script)], check=True)
with tempfile.TemporaryDirectory() as td:
    root = Path(td)

    def run():
        result = subprocess.run(['sh', str(script)], check=True,
                                env={**os.environ, 'PD10_STATUS_ROOT': td},
                                capture_output=True, text=True)
        rows = dict(row.split('=', 1) for row in result.stdout.splitlines())
        assert rows['GPU_3D_TEST'] == 'NOT_RUN'
        assert 'PASS' not in rows['GPU_3D']
        return rows

    def char(path):
        dest = root / path.lstrip('/')
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.symlink_to('/dev/null')

    assert run()['GPU_3D'] == 'UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE'
    char('/dev/fb0')
    char('/dev/pd10-g2d')
    char('/dev/dri/renderD128')
    home = root / 'run/pd10/home.txt'
    home.parent.mkdir(parents=True)
    home.write_text('HOME G2D capabilities copy=PASS blend=PASS\n')
    rows = run()
    assert rows['G2D_2D'] == 'READBACK_VERIFIED_COPY_BLEND'
    assert rows['GPU_3D'] == 'UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE'
    assert rows['DRM_RENDER_NODES'] == '1'
    # Registering a module and device still provides no userspace ABI.
    (root / 'sys/module/pvrsrvkm').mkdir(parents=True)
    char('/dev/pvrsrvkm')
    assert run()['GPU_3D'] == 'UNAVAILABLE_MISSING_EGL_GLES'
    for lib in ['libEGL.so.1', 'libGLESv2.so.2']:
        dest = root / 'usr/lib' / lib
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text('not a valid ELF; presence must not imply ABI or rendering')
    assert run()['GPU_3D'] == 'UNVERIFIED_KERNEL_USERSPACE_ABI_AND_RENDERING'
    home.write_text('old unrelated text G2D copy=PASS\n')
    assert run()['G2D_2D'] == 'DEVICE_PRESENT_UNTESTED'
    # Merely copying a stale log cannot certify a nonexistent G2D device.
    (root / 'dev/pd10-g2d').unlink()
    home.write_text('HOME G2D capabilities copy=PASS blend=PASS\n')
    assert run()['G2D_2D'] == 'DEVICE_ABSENT'
    print('PASS: passive graphics inventory separates G2D, driver presence, ABI and rendering')
