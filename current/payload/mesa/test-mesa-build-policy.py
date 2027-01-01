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


def check_sa_mode_selection(cc, tmp):
    """Compile the real startup selector with simulated EGL and pixel checks."""
    home = (PAYLOAD / 'home' / 'mesa-gl.h').read_text(encoding='utf-8')
    begin = home.index('static __attribute__((unused)) int mesa_gl_start_verified(')
    end = home.index('static __attribute__((unused)) void mesa_gl_draw_line_px(', begin)
    mock = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    int scanout_rgb565, scanout_ok, verify_ok, fragment_ok;
} g_mesa_gl;
static int scenario, mode, starts, xr24_retries;

static int mesa_gl_init(int width, int height)
{
    assert(width == 1024 && height == 600);
    const char *env = getenv("SGX_SA_MODE");
    mode = env ? atoi(env) : 0;
    starts++;
    g_mesa_gl.scanout_rgb565 = scenario == 5 && !xr24_retries;
    g_mesa_gl.scanout_ok = !(scenario == 2 && mode == 1);
    return scenario == 1 || (scenario == 2 && mode == 3) ? -1 : 0;
}

static void mesa_gl_shutdown(void)
{
    memset(&g_mesa_gl, 0, sizeof(g_mesa_gl));
}

static int mesa_gl_reinit_xr24(void)
{
    xr24_retries++;
    mesa_gl_shutdown();
    return mesa_gl_init(1024, 600);
}

static int mesa_gl_verify_rendering(void)
{
    g_mesa_gl.verify_ok = !(scenario == 5 && !xr24_retries);
    g_mesa_gl.fragment_ok = scenario == 0 || scenario == 5 ||
                            (scenario == 2 && (mode == 1 || mode == 2));
    return g_mesa_gl.verify_ok;
}
"""
    exercises = r"""
int main(void)
{
    assert(unsetenv("SGX_SA_MODE") == 0);
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 1 && mode == 0);
    scenario = 1;
    assert(mesa_gl_start_verified(1024, 600) == -1 && starts == 2);
    scenario = 2;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 6 && mode == 2);
    assert(strcmp(getenv("SGX_SA_MODE"), "2") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 3;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 11 && mode == 0);
    assert(g_mesa_gl.verify_ok && !g_mesa_gl.fragment_ok && !getenv("SGX_SA_MODE"));
    assert(setenv("SGX_SA_MODE", "2", 1) == 0);
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 12 && mode == 2);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 5;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 14 && xr24_retries == 1);
    return 0;
}
"""
    source = tmp / 'mesa-sa-startup.c'
    exe = tmp / 'mesa-sa-startup'
    source.write_text(mock + home[begin:end] + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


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

    # 3. Verify Dockerfile.mesa layers cleanly on the WLAN-enabled media image without LLVM
    df = (PAYLOAD / 'Dockerfile.mesa').read_text(encoding='utf-8')
    assert df.splitlines()[0] == 'FROM localhost/tabletos-pd10-toolchain:bookworm-armhf-media-v3-wlan-v3'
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
        check_sa_mode_selection(cc, tmp)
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

    print('PASS: Stage 2 Mesa cross-build policy, smoke binary, SA mode selection and eMMC-only packaging guard verified')


if __name__ == '__main__':
    main()
