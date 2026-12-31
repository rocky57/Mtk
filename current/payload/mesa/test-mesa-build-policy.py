#!/usr/bin/env python3
"""Host regression tests for Stage 2 Mesa ARMv7 cross-build and eMMC-only packaging."""
from __future__ import annotations

import importlib.util
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent
PAYLOAD = P.parent
REPO = PAYLOAD.parent.parent


def load_prepare():
    spec = importlib.util.spec_from_file_location('pd10_prepare', PAYLOAD / 'prepare.py')
    mod = importlib.util.module_from_spec(spec)
    assert spec and spec.loader
    spec.loader.exec_module(mod)
    return mod


def main() -> None:
    # 1. Verify Meson cross file targets MT6575 Cortex-A9 ARMv7 hard-float
    cross = (P / 'cross-armhf.ini').read_text(encoding='utf-8')
    for want in ("c = 'arm-linux-gnueabihf-gcc'", "cpu_family = 'arm'", "'-mcpu=cortex-a9'", "'-mfloat-abi=hard'"):
        assert want in cross, f'missing {want} in cross-armhf.ini'

    # 2. Verify build-mesa.sh syntax and policy (no LLVM, no X11/Wayland, 24 MiB cap)
    script = (P / 'build-mesa.sh').read_text(encoding='utf-8')
    subprocess.run(['bash', '-n', str(P / 'build-mesa.sh')], check=True)
    for want in ('-Dllvm=disabled', '-Dvulkan-drivers=', '-Dplatforms=', '-Dglx=disabled',
                 '-Dgles2=enabled', '-Degl=enabled', '-Dgbm=enabled', '48 * 1024 * 1024',
                 '0x30008000u', 'PIPE_FORMAT_B5G6R5_UNORM', 'sgx_resource.c linear target RGB565'):
        assert want in script, f'missing {want} in build-mesa.sh'

    # 3. Verify Dockerfile.mesa layers cleanly on bookworm-armhf-media-v3 without LLVM
    df = (PAYLOAD / 'Dockerfile.mesa').read_text(encoding='utf-8')
    assert 'FROM localhost/tabletos-pd10-toolchain:bookworm-armhf-media-v3' in df
    assert 'llvm' not in df.lower()
    assert 'build-mesa.sh' in df
    wrapper = PAYLOAD.parent / 'wrapper.sh.in'
    if wrapper.is_file():
        import re
        m_df = re.search(r'org\.tabletos\.pd10\.mesa-revision="(\d+)"', df)
        m_wr = re.search(r'org\.tabletos\.pd10\.mesa-revision\s+(\d+)', wrapper.read_text(encoding='utf-8'))
        assert m_df and m_wr and m_df.group(1) == m_wr.group(1), (
            f'mesa-revision mismatch between Dockerfile.mesa ({m_df and m_df.group(1)}) '
            f'and wrapper.sh.in ({m_wr and m_wr.group(1)})'
        )

    # 4. Compile & self-check pd10-mesa-smoke.c with strict warnings
    cc = shlex.split(os.environ.get('CC', 'cc'))
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        exe = tmp / 'pd10-mesa-smoke'
        cmd = [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
               str(P / 'pd10-mesa-smoke.c'), '-o', str(exe)]
        if os.uname().sysname == 'Linux':
            cmd.append('-ldl')
        subprocess.run(cmd, check=True)
        r = subprocess.run([str(exe), '--self-check'], capture_output=True, text=True, check=True)
        assert 'MESA_SMOKE_SELF_CHECK=PASS' in r.stdout

        # 5. Verify prepare.py eMMC-only Mesa packaging & hard 6 MiB Recovery guard
        prep = load_prepare()
        w = tmp / 'work'
        for f in (PAYLOAD / 'fixture').iterdir():
            rel = ('patch-v30.11' if f.name == 'init'
                   else 'linux/drivers/clk/mediatek' if f.name == 'clk-mt6575-pd10.c'
                   else 'linux/drivers/input/touchscreen' if f.name == 'pd10-gt827.c'
                   else 'linux/drivers/i2c/busses' if f.name == 'i2c-mt6575-pd10.c'
                   else 'linux/arch/arm/boot/dts')
            dst = w / rel / f.name
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(f.read_bytes())
        orig_mods = '\n'.join(f'file /lib/pd10/{n}.ko {prep.old}/ramdisk/{n}.ko 0644 0 0' for n in prep.names)
        (w / 'rootfs.list').write_text(
            'dir /bin 0755 0 0\n'
            f'file /bin/nano-home {prep.old}/ramdisk/nano-home 0755 0 0\n'
            f'file /init {prep.old}/init 0755 0 0\n'
            + orig_mods + '\n',
            encoding='utf-8',
        )
        mroot = tmp / 'mesa-armhf'
        (mroot / 'lib').mkdir(parents=True)
        (mroot / 'lib' / 'ld-linux-armhf.so.3').write_bytes(b'\x7fELF')
        (mroot / 'lib' / 'libEGL.so.1').write_bytes(b'\x7fELF')
        (mroot / 'lib' / 'sgx_dri.so').write_bytes(b'\x7fELF')

        # Must NEVER allow mesa_stack=True with slim_sgx_recovery=True (6 MiB Recovery!)
        rejected = False
        try:
            prep.prepare(w, sgx_drm=True, slim_sgx_recovery=True, mesa_stack=True, mesa_root=str(mroot))
        except SystemExit:
            rejected = True
        assert rejected, 'prepare.py must refuse mesa_stack in slim 6 MiB Recovery mode'

        # Default (mesa_stack=False) must NOT emit /lib/pd10-mesa
        no_mesa = prep.prepare(w, sgx_drm=True, slim_sgx_recovery=True, mesa_stack=False, mesa_root=str(mroot))
        assert '/lib/pd10-mesa' not in no_mesa

        # eMMC SYSTEM (slim_sgx_recovery=False, mesa_stack=True) emits Mesa libs + ld-linux
        with_mesa = prep.prepare(w, sgx_drm=True, slim_sgx_recovery=False, mesa_stack=True, mesa_root=str(mroot))
        assert 'file /lib/ld-linux-armhf.so.3 ' in with_mesa
        assert 'file /lib/pd10-mesa/libEGL.so.1 ' in with_mesa
        assert 'file /lib/pd10-mesa/sgx_dri.so ' in with_mesa

    print('PASS: Stage 2 Mesa cross-build policy, smoke binary, and eMMC-only packaging guard verified')


if __name__ == '__main__':
    main()
