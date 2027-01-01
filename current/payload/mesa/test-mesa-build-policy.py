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
static int scenario, mode, starts, xr24_retries, first_candidate;

static int mesa_gl_init(int width, int height)
{
    assert(width == 1024 && height == 600);
    const char *env = getenv("SGX_SA_MODE");
    mode = env ? atoi(env) : 0;
    starts++;
    if (mode && !first_candidate)
        first_candidate = mode;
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
                            (scenario == 2 && (mode == 1 || mode == 2)) ||
                            (scenario == 4 && mode == 4);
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
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 7 && mode == 2 && first_candidate == 4);
    assert(strcmp(getenv("SGX_SA_MODE"), "2") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 3;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 13 && mode == 0);
    assert(g_mesa_gl.verify_ok && !g_mesa_gl.fragment_ok && !getenv("SGX_SA_MODE"));
    assert(setenv("SGX_SA_MODE", "2", 1) == 0);
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 14 && mode == 2);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 4;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 16 && mode == 4);
    assert(strcmp(getenv("SGX_SA_MODE"), "4") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 5;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 18 && xr24_retries == 1);
    return 0;
}
"""
    source = tmp / 'mesa-sa-startup.c'
    exe = tmp / 'mesa-sa-startup'
    source.write_text(mock + home[begin:end] + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def check_douta_program(cc, tmp, script):
    """Decode the production PDS program without a hardware dependency."""
    begin = script.index('new_sa_fn = (')
    end = script.index('old_sa_begin = ', begin)
    splice = {'s': 'upstream SA loader', 'old_sa_fn': 'upstream SA loader'}
    exec(compile(script[begin:end], 'build-mesa.sh', 'exec'), splice)
    functions = splice['s']
    mock = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALIGN_POT(v, n) (((v) + (n) - 1) & ~((n) - 1))
#define MOVS(r1, r2, a, b, dest) \
    (0x07000000u | (r1) << 18 | (r2) << 13 | (a) << 11 | (b) << 9 | (dest))
#define DOUTU_DS0 0x07000305u
#define HALT 0xaf000000u
struct sgx_ht { uint32_t nop_use; };
struct sgxws_ctx {
    struct sgx_ht *ht;
    struct { uint32_t hi, size, used; } pds_pix;
};

static const uint32_t *expected;
static unsigned count, first, uploads;
static uint32_t doutu(struct sgxws_ctx *c, uint32_t use, unsigned temps)
{
    assert(use == c->ht->nop_use && !temps);
    return 0x124;
}

static uint32_t sgxws_usse_upload(struct sgxws_ctx *c, bool vertex,
                                  const uint32_t *code, unsigned n,
                                  const uint8_t *reloc, unsigned nreloc)
{
    (void)c; (void)vertex; (void)code; (void)n; (void)reloc; (void)nreloc;
    return 0;
}

static void sgxws_code_free(struct sgxws_ctx *c, uint32_t use)
{
    (void)c; (void)use;
}

static unsigned pds_rows(unsigned rows) { return rows; }

static unsigned pick(unsigned word, unsigned select)
{
    unsigned bank = select >> 1;
    unsigned row = bank ? (word >> 13) & 31 : (word >> 18) & 63;
    assert(row < 24);
    return 4 * row + 2 * bank + (select & 1);
}

static uint32_t pds_put(struct sgxws_ctx *c, const uint32_t *p, unsigned rows,
                        unsigned words, uint32_t *out)
{
    assert(c->pds_pix.size && rows <= 24 && words == count + 2);
    assert(p[0] == 0x124 && p[1] == 4);
    for (unsigned i = 0; i < count; i++) {
        const uint32_t inst = p[4 * rows + i];
        assert((inst & 31) == 6);
        assert(p[pick(inst, (inst >> 11) & 3)] == expected[i]);
        assert(p[pick(inst, (inst >> 9) & 3)] == (first + i) * 256);
    }
    assert(p[4 * rows + count] == DOUTU_DS0);
    assert(p[4 * rows + count + 1] == HALT);
    *out = rows;
    uploads++;
    return 0x100;
}

static uint32_t pds_state(struct sgxws_ctx *c, uint32_t va, uint32_t rows)
{
    assert(c->pds_pix.size && rows > 0 && rows <= 24);
    return va;
}
"""
    exercises = r"""
int main(void)
{
    (void)sa_secondary_limm;
    struct sgx_ht ht = { .nop_use = 1 };
    struct sgxws_ctx ctx = { .ht = &ht, .pds_pix = { .size = 4096 } };
    uint32_t values[PD10_SA_DOUTA_MAX] = {0};
    for (unsigned i = 0; i < PD10_SA_DOUTA_MAX; i++)
        values[i] = 0x12345670u + i;
    expected = values;
    for (count = 1; count <= PD10_SA_DOUTA_MAX; count++) {
        first = 128 - count;
        assert(sa_secondary_douta(&ctx, values, count, first) == 0x100);
    }
    assert(uploads == PD10_SA_DOUTA_MAX);
    assert(sa_secondary_douta(&ctx, values, 0, 0) == 0);
    assert(sa_secondary_douta(&ctx, values, PD10_SA_DOUTA_MAX + 1, 0) == 0);
    assert(sa_secondary_douta(&ctx, values, 2, 127) == 0);
    ctx.pds_pix.used = 4092;
    assert(sa_secondary_douta(&ctx, values, 1, 0) == 0);
    ctx.pds_pix.used = 0;
    ctx.pds_pix.hi = 256;
    assert(sa_secondary_douta(&ctx, values, 1, 0) == 0);
    assert(uploads == PD10_SA_DOUTA_MAX);
    return 0;
}
"""
    source = tmp / 'mesa-pds-douta.c'
    exe = tmp / 'mesa-pds-douta'
    source.write_text(mock + '\nstatic uint32_t\n' + functions + exercises, encoding='utf-8')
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
        check_douta_program(cc, tmp, script)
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

    print('PASS: Stage 2 Mesa cross-build policy, smoke binary, SA mode selection, DOUTA packet encoding and eMMC-only packaging guard verified')


if __name__ == '__main__':
    main()
