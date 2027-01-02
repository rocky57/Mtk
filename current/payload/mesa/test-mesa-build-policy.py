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


def check_backend_bo_lifetime(cc, tmp):
    """Use a finite fake DRM heap to exercise the production BO lifecycle."""
    backend = (P / 'sgx_pd10_backend.c').read_text(encoding='utf-8')
    begin = backend.index('struct pd10_drm_prime_handle {')
    end = backend.index('static int pd10_bo_export(', begin)
    mock = r"""
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "pd10-sgx-uapi.h"

struct sgxws_kif { int unused; };
struct sgxws_bo_impl { const struct sgxws_kif *kif; uint32_t size; };
struct sgxws_bo { uint32_t va; uint32_t *map; struct sgxws_bo_impl *impl; };
struct sgxws_dev { uint32_t heap_base[5]; };
enum sgx_heap { SGX_HEAP_GENERAL, SGX_HEAP_PDSPIXEL, SGX_HEAP_PDSVERTEX,
                SGX_HEAP_PIXSHADER, SGX_HEAP_VTXSHADER };
static unsigned handles, live, maps, last_handle, imported;
static bool alive[128];
static bool fail_offset, fail_map;
static int mock_ioctl(int fd, unsigned long op, void *arg);
static void *mock_mmap(void *p, size_t size, int prot, int flags, int fd, off_t offset)
{
    assert(!p && size && prot == (PROT_READ | PROT_WRITE) && flags == MAP_SHARED);
    assert(fd == 10 && offset > 0);
    if (fail_map) { errno = ENOMEM; return MAP_FAILED; }
    maps++;
    return calloc(1, size);
}
static int mock_munmap(void *p, size_t size)
{
    assert(p && size && maps);
    maps--;
    free(p);
    return 0;
}
#define ioctl mock_ioctl
#define mmap mock_mmap
#define munmap mock_munmap
"""
    exercise = r"""
static int mock_ioctl(int fd, unsigned long op, void *arg)
{
    assert(fd == 10);
    switch (op) {
    case DRM_IOCTL_PD10_SGX_BO_CREATE: {
        struct drm_pd10_sgx_bo_create *req = arg;
        if (live == 3) { errno = ENOSPC; return -1; }
        req->handle = ++handles;
        req->actual_size = (req->size + 4095u) & ~4095u;
        req->gpu_va = 0x00401000;
        assert(handles < sizeof alive / sizeof alive[0]);
        alive[handles] = true;
        live++;
        last_handle = req->handle;
        return 0;
    }
    case DRM_IOCTL_PD10_SGX_BO_MMAP: {
        struct drm_pd10_sgx_bo_mmap *req = arg;
        assert(alive[req->handle]);
        if (fail_offset) { errno = EIO; return -1; }
        req->offset = 4096u * req->handle;
        return 0;
    }
    case DRM_IOCTL_PD10_SGX_BO_INFO: {
        struct drm_pd10_sgx_bo_info *req = arg;
        assert(alive[req->handle]);
        req->size = 4096;
        req->gpu_va = 0x02000000;
        return 0;
    }
    case PD10_DRM_IOCTL_PRIME_FD_TO_HANDLE:
        assert(alive[imported]);
        ((struct pd10_drm_prime_handle *)arg)->handle = imported;
        return 0;
    case PD10_DRM_IOCTL_GEM_CLOSE: {
        const struct pd10_drm_gem_close *req = arg;
        assert(alive[req->handle] && !req->pad);
        alive[req->handle] = false;
        live--;
        return 0;
    }
    case DRM_IOCTL_PD10_SGX_GET_PARAM:
        ((struct drm_pd10_sgx_param *)arg)->mm_alloc_pages = live;
        return 0;
    default: abort();
    }
}
int main(void)
{
    struct pd10_kif_dev *kd = calloc(1, sizeof(*kd));
    assert(kd && !pthread_mutex_init(&kd->bo_lock, NULL));
    kd->fd = 10;
    struct sgxws_bo bo = {0}, alias = {0}, pool = {0};
    for (unsigned i = 0; i < 50; i++) {
        assert(!pd10_bo_alloc(&kd->base, &bo, SGX_HEAP_GENERAL, 0, 4097, 8192));
        assert(!(bo.va & 8191) && pd10_get_bo(&bo)->size >= 4097);
        alias = bo; /* descriptor moved, allocation ownership follows impl */
        pd10_bo_free(&kd->base, &alias);
        assert(!alias.impl && !maps && !live);
    }
    fail_offset = true;
    assert(pd10_bo_alloc(&kd->base, &bo, SGX_HEAP_GENERAL, 0, 4096, 4096) == -EIO);
    assert(!maps && !live);
    fail_offset = false;
    fail_map = true;
    assert(pd10_bo_alloc(&kd->base, &bo, SGX_HEAP_PDSPIXEL, 0, 4096, 4096) == -ENOMEM);
    assert(!maps && !live);
    fail_map = false;
    assert(!pd10_bo_alloc(&kd->base, &bo, SGX_HEAP_GENERAL, 0, 4096, 4096));
    imported = last_handle;
    assert(pd10_bo_import(&kd->base, &alias, 12, 4097) == -EINVAL);
    assert(!pd10_bo_import(&kd->base, &alias, 12, 4096));
    assert(alias.impl == bo.impl && live == 1 && maps == 1);
    pd10_bo_free(&kd->base, &bo);
    assert(live == 1 && maps == 1);
    pd10_bo_free(&kd->base, &alias);
    assert(!live && !maps);
    assert(!pd10_bo_alloc(&kd->base, &pool, SGX_HEAP_PDSPIXEL, 0, 4096, 4096));
    pd10_bo_free(&kd->base, &pool);
    assert(live == 1 && maps == 1); /* shared pool lives until device teardown */
    assert(!pd10_bo_alloc(&kd->base, &bo, SGX_HEAP_GENERAL, 0, 4096, 4096));
    struct drm_pd10_sgx_bo_create scratch;
    assert(!pd10_create_bo(kd, &scratch, 4096, &kd->ta_scratch_cpu));
    kd->ta_scratch_handle = scratch.handle;
    kd->ta_scratch_size = scratch.actual_size;
    pd10_dev_destroy(&kd->base);
    assert(!live && !maps);
    return 0;
}
"""
    source = tmp / 'mesa-pd10-bo.c'
    exe = tmp / 'mesa-pd10-bo'
    source.write_text(mock + backend[begin:end] + exercise, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I', str(PAYLOAD / 'module'), str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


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
enum { MESA_GL_PROBE_SA9 = 1, MESA_GL_PROBE_PRIMARY_PA = 2 };
static int scenario, mode, starts, xr24_retries, sa9_calls;

static int mesa_gl_init(int width, int height)
{
    assert(width == 1024 && height == 600);
    const char *env = getenv("SGX_SA_MODE");
    mode = env ? atoi(env) : 0;
    starts++;
    g_mesa_gl.scanout_rgb565 = scenario == 5 && !xr24_retries;
    g_mesa_gl.scanout_ok = 1;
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
                            ((scenario == 4 || scenario == 7) && mode == 3) ||
                            (scenario == 6 && mode == 5) || ((scenario == 8 || scenario == 9) && mode == 6) ||
                            ((scenario == 10 || scenario == 11) && mode == 7);
    return g_mesa_gl.verify_ok;
}

static int mesa_gl_probe_uniform(const char *label)
{
    assert(atoi(label) == mode && (mode == 6 || mode == 7 || !g_mesa_gl.fragment_ok));
    return (scenario == 8 && mode == 6) || (scenario == 10 && mode == 7);
}

static int mesa_gl_probe_sa9(void)
{
    assert(mode == 0 && !g_mesa_gl.scanout_rgb565);
    assert(!g_mesa_gl.fragment_ok);
    sa9_calls++;
    return (scenario == 6 || scenario == 7 ? MESA_GL_PROBE_SA9 : 0) |
           (scenario == 8 || scenario == 9 ? MESA_GL_PROBE_PRIMARY_PA : 0);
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
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 6 && mode == 0 && sa9_calls == 1);
    scenario = 3;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 10 && mode == 0 && sa9_calls == 2);
    assert(g_mesa_gl.verify_ok && !g_mesa_gl.fragment_ok && !getenv("SGX_SA_MODE"));
    assert(setenv("SGX_SA_MODE", "2", 1) == 0);
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 11 && mode == 2 && sa9_calls == 2);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 4;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 14 && mode == 3 && sa9_calls == 3);
    assert(strcmp(getenv("SGX_SA_MODE"), "3") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 5;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 16 && xr24_retries == 1 && sa9_calls == 3);
    scenario = 6;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 19 && mode == 5 && sa9_calls == 4);
    assert(strcmp(getenv("SGX_SA_MODE"), "5") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 7;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 23 && mode == 3 && sa9_calls == 5);
    assert(strcmp(getenv("SGX_SA_MODE"), "3") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 8;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 26 && mode == 6 && sa9_calls == 6);
    assert(strcmp(getenv("SGX_SA_MODE"), "6") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 9;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 31 && mode == 0 && sa9_calls == 7);
    assert(!getenv("SGX_SA_MODE"));
    scenario = 10;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 33 && mode == 7 && sa9_calls == 8);
    assert(strcmp(getenv("SGX_SA_MODE"), "7") == 0);
    assert(unsetenv("SGX_SA_MODE") == 0);
    scenario = 11;
    assert(mesa_gl_start_verified(1024, 600) == 0 && starts == 37 && mode == 0 && sa9_calls == 9);
    assert(!getenv("SGX_SA_MODE"));
    return 0;
}
"""
    source = tmp / 'mesa-sa-startup.c'
    exe = tmp / 'mesa-sa-startup'
    source.write_text(mock + home[begin:end] + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def check_sa9_readback(cc, tmp):
    """Reject matching pixels produced without a clean submission."""
    home = (PAYLOAD / 'home' / 'mesa-gl.h').read_text(encoding='utf-8')
    begin = home.index('enum { MESA_GL_PROBE_SA9')
    end = home.index('\n}', home.index('static int mesa_gl_probe_sa9(void)', begin)) + 2
    mock = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int scenario, draws;
static const char cases[] = "0123456789abcdefghijklmnopqrstuvwxyzAB";
static const char order[] = "012345786jklmnopqrsBtuvwxyzAfghifghifghi9abcde";
static unsigned error_free(void) { return 0; }
static void finish(void)
{
    const char *replies[] = {
        "0 1 00008000 00000000", NULL, "-5 0 0000c400 0e904000",
        "0 0 00008000 00000000", "0 1 00008001 00000000", "0 1 00008000 0e904000",
        "0 1 00008000 00000000"
    };
    const char *reply = scenario == 7 || scenario == 12 ?
        replies[draws == (scenario == 7 ? 6 : 20) ? 2 : 0] : replies[scenario < 6 ? scenario : 0];
    if (reply)
        assert(setenv("PD10_SA9_RESULT", reply, 1) == 0);
}
static void read_pixels(int x, int y, int w, int h, unsigned fmt, unsigned type, void *out)
{
    assert(((x == 8 && y == 23) || (x == 31 && y == 0)) && w == 1 && h == 1);
    assert(fmt == 0x1908 && type == 0x1401);
    const char *mode = getenv("PD10_SA9_PROBE");
    const unsigned pos = draws - 1;
    assert(mode && pos < sizeof(order) - 1 && mode[0] == order[pos]);
    const unsigned i = strchr(cases, mode[0]) - cases;
    const char *alloc = getenv("PD10_SA_ALLOC_PROBE"), *pool = getenv("PD10_TEMP_POOL_PROBE");
    assert(!alloc);
    if (pos >= 32 && pos < 40)
        assert(pool && !strcmp(pool, pos < 36 ? "12" : "16"));
    else
        assert(!pool);
    const uint32_t colors[] = {0xd03080u, 0xb06090u, 0x40b0e0u};
    uint32_t rgb = i >= 1 && i <= 8 ? 0x203040u + i * 0x0b0d11u : colors[i ? 2 - (i & 1u) : 0];
    if (i >= 15 && i < 19) {
        const unsigned v = i - 15;
        rgb = (v & 1u) && scenario != 9 ? 0x207080u + v * 0x041105u : 0xc04010u + v * 0x030907u;
    }
    if (i == 37) {
        rgb = 0x112233;
    } else if (i >= 21) {
        static const uint32_t values[2][4] = {
            {0x284058, 0x385371, 0x48668a, 0x5879a3},
            {0x963014, 0xa34535, 0xb05a56, 0xbd6f77}
        };
        unsigned row = i - 21, lane = row & 3;
        if (scenario == 11 && row == 15) lane = 2;
        rgb = values[(row >> 2) & 1][lane];
    }
    if (scenario == 10 && i == 20)
        rgb = colors[1];
    if (scenario == 6 && i == 7)
        rgb = 0x203040u + 5 * 0x0b0d11u; /* r5 returns preceding r2 */
    if (x == 31)
        rgb = 0x0a1122u + (scenario == 8 && i == 7 ? 5 : i) * 0x010101u;
    uint8_t *p = out;
    p[0] = rgb >> 16;
    p[1] = rgb >> 8;
    p[2] = rgb;
}
static struct {
    int scanout_rgb565, prog_rect, width, height;
    void (*glReadPixels)(int, int, int, int, unsigned, unsigned, void *);
    void (*glFinish)(void);
    unsigned (*glGetError)(void);
} g_mesa_gl = {0, 1, 32, 32, read_pixels, finish, error_free};
static void mesa_gl_begin_frame(uint32_t color)
{
    assert((unsigned)draws < sizeof(order) - 1);
    const unsigned i = strchr(cases, order[draws]) - cases;
    assert(color == 0xff0a1122u + i * 0x010101u && !getenv("PD10_SA9_RESULT"));
}
static void mesa_gl_draw_rect(int x, int y, int w, int h, uint32_t color)
{
    assert(!x && !y && w == 16 && h == 16 && color == 0xff00ff00u);
    draws++;
}
"""
    exercises = r"""
int main(void)
{
    for (scenario = 0; scenario < 13; scenario++) {
        draws = 0;
        assert(setenv("PD10_SA9_RESULT", "0 1 00008000 00000000", 1) == 0);
        const int sa = (scenario == 0 || (scenario >= 9 && scenario < 12)) ? MESA_GL_PROBE_SA9 : 0;
        const int pa = scenario == 0 || scenario == 6 || scenario == 8 || scenario == 9 || scenario >= 11 ? MESA_GL_PROBE_PRIMARY_PA : 0;
        assert(mesa_gl_probe_sa9() == (sa | pa));
        const int expected_draws = scenario == 7 ? 6 : scenario == 12 ? 20 :
                                   scenario == 0 || scenario == 6 || scenario >= 8 ? 46 : 1;
        assert(draws == expected_draws);
        assert(!getenv("PD10_SA9_RESULT") && !getenv("PD10_SA9_PROBE"));
        assert(!getenv("PD10_SA_ALLOC_PROBE") && !getenv("PD10_TEMP_POOL_PROBE"));
    }
    return 0;
}
"""
    source = tmp / 'mesa-sa9-readback.c'
    exe = tmp / 'mesa-sa9-readback'
    source.write_text(mock + home[begin:end] + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], capture_output=True, text=True, check=True)
    assert '[mesa-gl] temp-summary temps=16 pass=4 checked=4 total=4 confirmed=1' in result.stderr
    assert '[mesa-gl] sa9-summary alloc=1 limm=2/2 doutd=2/2 doutd-b25=2/2' in result.stderr
    assert '[mesa-gl] primary-pa-summary pass=2 checked=2 total=2 confirmed=1' in result.stderr
    assert '[mesa-gl] pa-matrix-summary iterator=0 pass=8 checked=8 total=8' in result.stderr
    assert '[mesa-gl] pa-matrix-summary iterator=1 pass=8 checked=8 total=8' in result.stderr
    assert '[mesa-gl] pa-matrix-summary iterator=1 pass=7 checked=8 total=8' in result.stderr
    assert '[mesa-gl] pa-matrix-summary iterator=1 pass=0 checked=0 total=8' in result.stderr
    assert '[mesa-gl] pa-iterator-control pass=1 checked=1 total=1' in result.stderr
    assert any('iterator=1 palette=1 pa=19' in line and 'match_pa=18' in line and
               line.endswith('FAIL') for line in result.stderr.splitlines())
    assert any('pair-5-1-read5 alloc=1 temps=16' in line and 'other_match=1' in line and
               line.endswith('FAIL') for line in result.stderr.splitlines())


def check_uniform_readback(cc, tmp):
    """Check two independent submissions and two colours queued in one submission."""
    home = (PAYLOAD / 'home' / 'mesa-gl.h').read_text(encoding='utf-8')
    begin = home.index('static int mesa_gl_probe_uniform(')
    end = home.index('\n}', begin) + 2
    mock = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned mesa_gl_uint_t;
typedef int mesa_gl_int_t;
static const char mesa_gl_iso_vertex[] = "test vertex";
static const char mesa_gl_iso_uniform[] = "test fragment";
static const unsigned rgb[][3] = {{47, 86, 221}, {201, 49, 118}, {101, 178, 62}, {152, 75, 43}};
static int scenario, frames, pending, total_draws, programs, deleted, bg;
static unsigned error_free(void) { return 0; }
static unsigned mesa_gl_build_prog(const char *v, const char *f)
{
    assert(v == mesa_gl_iso_vertex && f == mesa_gl_iso_uniform);
    programs++;
    return 17;
}
static void mesa_gl_begin_frame(uint32_t color)
{
    assert(getenv("PD10_UNIFORM_PROBE") && !getenv("PD10_UNIFORM_RESULT") && pending == 0);
    assert(color == 0xff0a1122u + (frames % 3) * 0x010101u);
    assert(!getenv("PD10_SA_ALLOC_PROBE"));
    bg = color & 0xffffffu;
}
static void state(unsigned cap) { assert(cap == 0x0be2); }
static void use(unsigned program) { assert(program == 17 || program == 0); }
static void del(unsigned program) { assert(program == 17); deleted++; }
static int location(unsigned program, const char *name)
{
    assert(program == 17);
    return strcmp(name, "uRect") == 0 ? 1 : 2;
}
static void uniform(int loc, float x, float y, float z, float w)
{
    assert(w == 1.0f);
    if (loc == 1) {
        assert(x == (float)pending - 1.0f && y == -1.0f && z == 1.0f);
    } else {
        assert(loc == 2 && (unsigned)(x * 255 + .5f) == rgb[total_draws % 4][0] &&
               (unsigned)(y * 255 + .5f) == rgb[total_draws % 4][1] &&
               (unsigned)(z * 255 + .5f) == rgb[total_draws % 4][2]);
    }
}
static void attr(unsigned index) { assert(index == 0); }
static void pointer(unsigned idx, int size, unsigned type, unsigned char norm, int stride, const void *ptr)
{
    assert(idx == 0 && size == 2 && type == 0x1406 && !norm && !stride && ptr);
}
static void draw(unsigned mode, int first, int n)
{
    assert(mode == 5 && first == 0 && n == 4);
    pending++;
    total_draws++;
}
static void finish(void)
{
    assert(pending == (frames % 3 == 2 ? 2 : 1));
    pending = 0;
    frames++;
    if (scenario != 2)
        assert(setenv("PD10_UNIFORM_RESULT", (scenario == 4 || scenario == 6) ? "0 1 00008000 00000000 1" :
                      "0 1 00008000 00000000 0", 1) == 0);
}
static void read_pixels(int x, int y, int w, int h, unsigned fmt, unsigned type, void *out)
{
    assert(w == 1 && h == 1 && fmt == 0x1908 && type == 0x1401);
    uint8_t *p = out;
    if (y == 48) {
        assert(x == 16);
        p[0] = bg >> 16; p[1] = bg >> 8; p[2] = bg;
        return;
    }
    assert(y == 16 && (x == 16 || x == 48));
    unsigned sample = (frames - 1) % 3 + (x == 48);
    if (scenario == 1 && sample == 3 && frames <= 3)
        sample = 2;
    p[0] = rgb[sample][0]; p[1] = rgb[sample][1] + 1; p[2] = rgb[sample][2];
}
static struct {
    int scanout_rgb565, width, height;
    void (*glReadPixels)(int, int, int, int, unsigned, unsigned, void *);
    void (*glFinish)(void);
    unsigned (*glGetError)(void);
    void (*glDisable)(unsigned), (*glEnable)(unsigned), (*glDeleteProgram)(unsigned), (*glUseProgram)(unsigned);
    int (*glGetUniformLocation)(unsigned, const char *);
    void (*glUniform4f)(int, float, float, float, float);
    void (*glEnableVertexAttribArray)(unsigned);
    void (*glVertexAttribPointer)(unsigned, int, unsigned, unsigned char, int, const void *);
    void (*glDrawArrays)(unsigned, int, int);
} g_mesa_gl = {0, 64, 64, read_pixels, finish, error_free, state, state, del, use,
               location, uniform, attr, pointer, draw};
"""
    exercises = r"""
int main(void)
{
    for (scenario = 0; scenario < 7; scenario++) {
        frames = total_draws = programs = deleted = 0;
        char label[] = {(char)(scenario >= 5 ? '7' : scenario >= 3 ? '6' : '0' + scenario), 0};
        assert(mesa_gl_probe_uniform(label) == (scenario == 0 || scenario == 4 || scenario == 6));
        assert(programs == 1 && deleted == 1);
        assert(frames == (scenario == 2 ? 1 : 3) && total_draws == (scenario == 2 ? 1 : 4));
        assert(!getenv("PD10_UNIFORM_PROBE") && !getenv("PD10_UNIFORM_RESULT") && !getenv("PD10_SA_ALLOC_PROBE"));
    }
    return 0;
}
"""
    source = tmp / 'mesa-uniform-readback.c'
    exe = tmp / 'mesa-uniform-readback'
    source.write_text(mock + home[begin:end] + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], capture_output=True, text=True, check=True)
    rows = [line for line in result.stderr.splitlines() if 'uniform-probe' in line]
    assert len(rows) == 25 and all(line.endswith('PASS') for line in rows[:7] + rows[13:17] + rows[21:])
    assert all('primary=0' in line and line.endswith('FAIL') for line in rows[9:13])
    assert all('primary=1' in line for line in rows[13:17] + rows[21:])
    assert all('primary=0' in line and line.endswith('FAIL') for line in rows[17:21])
    assert 'uniform-summary mode=7 alloc=1 pass=4 checked=4 total=4 confirmed=1' in result.stderr
    assert 'mode=1 alloc=1 pass=3 draw=2' in rows[7] and rows[7].endswith('FAIL')
    assert 'mode=2 alloc=1 pass=1 draw=1' in rows[8] and 'submitted=0' in rows[8] and rows[8].endswith('FAIL')
    assert 'uniform-summary mode=1 alloc=1 pass=3 checked=4 total=4 confirmed=0' in result.stderr
    assert 'uniform-summary mode=0 alloc=1 pass=4 checked=4 total=4 confirmed=1' in result.stderr


def check_sa_programs(cc, tmp, script):
    """Decode the production PDS program without a hardware dependency."""
    begin = script.index('limm_fn = """')
    end = script.index('old_sa_begin = ', begin)
    splice = {'s': 'static uint32_t\nupstream SA loader', 'old_sa_fn': 'upstream SA loader'}
    exec(compile(script[begin:end], 'build-mesa.sh', 'exec'), splice)
    functions = splice['s']
    mock = r"""
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ALIGN_POT(v, n) (((v) + (n) - 1) & ~((n) - 1))
#define MOVS(r1, r2, a, b, dest) \
    (0x07000000u | (r1) << 18 | (r2) << 13 | (a) << 11 | (b) << 9 | (dest))
#define DOUTD 3
#define DOUTU_DS0 0x07000305u
#define DOUTI_DS1 0x070418a2u
#define HALT 0xaf000000u
#define HT_ISPA_DEFAULT 0x01d00200u
#define HT_ISPB_DEFAULT 0x000000f0u
#define MARKER 0xff00ff00u
#define SCRATCH_VA 0x040d2040u
#define SGXWS_HT_SA_BASE 9
struct sgxws_ht_prog {
    unsigned pd10_const_words, pd10_const_pa, sa_base, psize;
    uint32_t doutu1;
};
struct sgxws_blend { int dummy; };
struct sgxws_ht {
    uint32_t nop_use;
    bool clear;
    unsigned n_tris, n_texs;
    struct ht_tri {
        int prog, tex;
        struct { uint32_t a, b; } isp;
        uint32_t argb[3];
    } tris[2];
};
struct sgxws_ctx {
    struct sgxws_ht *ht;
    struct { uint32_t hi, size, used; } pds_pix;
};

static const uint32_t *expected;
static unsigned count, first, uploads, probe_uploads;
static int probe_case = -1;
static unsigned pair_temps = 8, test_iters;
static const uint32_t color[] = {0xffd03080u, 0xffb06090u, 0xff40b0e0u};
static uint32_t ht_obj_ctl(unsigned pixel_words) { return 0x20030000u | pixel_words; }

static uint32_t limm_color(const uint32_t *ins)
{
    return (ins[0] & 0x1fffffu) | ((ins[1] >> 4 & 31u) << 21) |
           ((ins[1] >> 12 & 63u) << 26);
}
static const uint32_t *inline_values;
static const uint64_t inline_body[] = {0xf0000001000000ffull, 0x50841009a0000000ull};
static const struct sgxws_blend inline_blend = {0};
static unsigned inline_uploads;
static uint32_t sgxws_ht_upload_fs(struct sgxws_ctx *c, const uint64_t *code, unsigned n,
                                  unsigned color_pa, const struct sgxws_blend *blend,
                                  int plane_pa, uint32_t *doutu1)
{
    assert(c && n == 6 && color_pa == 3 && plane_pa == 2 && blend == &inline_blend);
    for (unsigned i = 0; i < 4; i++) {
        const uint32_t words[2] = {(uint32_t)code[i], (uint32_t)(code[i] >> 32)};
        assert(words[0] >> 21 == 4 + i && (words[1] & 15u) == 2);
        assert(limm_color(words) == inline_values[i]);
    }
    assert(!memcmp(code + 4, inline_body, sizeof(inline_body)));
    *doutu1 = 0x1000001;
    return ++inline_uploads * 0x100;
}

static uint32_t doutu(struct sgxws_ctx *c, uint32_t use, unsigned temps)
{
    if (probe_case >= 0) {
        assert((use == 0x200 && temps == (probe_case >= 15 && probe_case <= 18 ? pair_temps :
               probe_case >= 1 && probe_case <= 8 ? 6 : probe_case >= 19 ? 0 : 2)) ||
               (use == 0x300 && temps == (probe_case == 39 ? 0 : 3)) ||
               (probe_case >= 11 && use == c->ht->nop_use && !temps));
        return use;
    }
    assert(use == c->ht->nop_use && !temps);
    return 0x124;
}

static uint32_t sgxws_usse_upload(struct sgxws_ctx *c, bool vertex,
                                  const uint32_t *code, unsigned n,
                                  const uint8_t *reloc, unsigned nreloc)
{
    (void)c;
    assert(!vertex && !reloc && !nreloc);
    if ((probe_case >= 38) ||
        ((probe_case == 9 || probe_case == 10) && n == 2)) {
        const unsigned k = probe_case == 39 ? 2 : 0;
        assert(n == k / 2 + 2);
        if (k)
            assert(code[0] == 0 && code[1] == 0xfa440700u);
        assert(code[k] >> 21 == 9 && (code[k + 1] & 15u) == 2);
        assert(limm_color(code + k) == color[probe_case >= 38 ? 0 : 2 - (probe_case & 1)]);
        assert(code[k + 2] == 0 && code[k + 3] == 0xf8040140u);
        return 0x300;
    }
    probe_uploads++;
    if (probe_case <= 8) {
        static const unsigned regs[] = {0, 1, 2, 5};
        const unsigned r = probe_case ? regs[(probe_case - 1) / 2] : 0;
        const uint32_t want = probe_case ? 0xff203040u + probe_case * 0x0b0d11u : color[0];
        assert(n == 2 && limm_color(code) == want);
        assert(code[0] >> 21 == r && (code[1] & 15u) == 0);
        assert(code[2] == (r << 7 | r) && code[3] == 0x50841009u);
    } else if (probe_case >= 19) {
        unsigned pa = probe_case == 37 ? 0u : probe_case >= 21 ? 16u + (probe_case - 21) % 4 : 16u;
        assert(n == 1 && code[0] == (0xa0000000u | pa << 7 | pa) && code[1] == 0x50841009u);
    } else if (probe_case >= 15) {
        const unsigned v = probe_case - 15;
        const unsigned i1 = v & 2 ? 2 : 0, i5 = 2 - i1, read = v & 1 ? 5 : 1;
        assert(n == 3 && code[i1] >> 21 == 1 && code[i5] >> 21 == 5);
        assert((code[i1 + 1] & 15u) == 0 && (code[i5 + 1] & 15u) == 0);
        assert(limm_color(code + i1) == 0xffc04010u + v * 0x030907u);
        assert(limm_color(code + i5) == 0xff207080u + v * 0x041105u);
        assert(code[4] == (read << 7 | read) && code[5] == 0x50841009u);
    } else {
        assert(n == 1 && code[0] == 0xf0000489u && code[1] == 0x50841009u);
    }
    return 0x200;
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
    if (probe_case >= 0 && rows == 1) {
        assert((probe_case == 9 || probe_case == 10 || probe_case >= 38) && rows == 1 && words == 2 && p[4] == DOUTU_DS0 && p[5] == HALT);
        assert(p[0] == 0x300 && p[1] == 4);
        *out = rows;
        return 0x80;
    }
    if (probe_case >= 0) {
        *out = rows;
        if (rows == 2) {
            assert(probe_case >= 11 && probe_case <= 14 && words == 3);
            const uint32_t ctrl = probe_case >= 13 ? 0x02600903u : 0x00600903u;
            assert(p[0] == c->ht->nop_use && p[1] == 4);
            assert(p[4] == SCRATCH_VA && p[5] == ctrl);
            const uint32_t inst = p[8];
            assert((inst & 31) == 3);
            assert(p[pick(inst, (inst >> 11) & 3)] == SCRATCH_VA);
            assert(p[pick(inst, (inst >> 9) & 3)] == ctrl);
            assert(p[9] == DOUTU_DS0 && p[10] == HALT);
            return 0x80;
        }
        if (probe_case == 19 || probe_case == 20) {
            assert(rows == 3 && words == 3);
            assert(p[8] == color[2 - (probe_case & 1)] && p[9] == 16u * 256);
            assert(p[12] == MOVS(2, 0, 0, 1, 6) && p[13] == DOUTU_DS0 && p[14] == HALT);
            return 0xc0;
        }
        if (probe_case >= 21 && probe_case <= 37) {
            const unsigned v = probe_case == 37 ? 0 : probe_case - 21;
            const unsigned iter = probe_case == 37 || (v & 8);
            static const uint32_t values[2][4] = {
                {0xff284058, 0xff385371, 0xff48668a, 0xff5879a3},
                {0xff963014, 0xffa34535, 0xffb05a56, 0xffbd6f77}
            };
            assert(rows == 4 && words == 6 + iter);
            assert(p[0] == (0x200u | (iter << 19)) && p[1] == 4);
            assert(p[3] == (iter ? 0x0f40000fu : 0));
            for (unsigned j = 0; j < 4; j++) {
                const uint32_t inst = p[16 + j];
                assert((inst & 31) == 6);
                assert(p[pick(inst, (inst >> 11) & 3)] == values[(v >> 2) & 1][j]);
                assert(p[pick(inst, (inst >> 9) & 3)] == (16 + j) * 256);
            }
            assert(p[20] == DOUTU_DS0);
            if (iter) assert(p[21] == DOUTI_DS1);
            assert(p[21 + iter] == HALT);
            return 0xc0;
        }
        assert(rows == 3 && words == 2);
        assert(p[0] == 0x200 && p[1] == 4);
        assert(p[12] == DOUTU_DS0 && p[13] == HALT);
        return 0xc0;
    }
    assert(c->pds_pix.size && rows <= 24 && words == count + test_iters + 2);
    assert(p[0] == (0x124u | (test_iters ? 1u << 19 : 0)) && p[1] == 4);
    for (unsigned i = 0; i < count; i++) {
        const uint32_t inst = p[4 * rows + i];
        assert((inst & 31) == 6);
        assert(p[pick(inst, (inst >> 11) & 3)] == expected[i]);
        assert(p[pick(inst, (inst >> 9) & 3)] == (first + i) * 256);
    }
    assert(p[4 * rows + count] == DOUTU_DS0);
    for (unsigned i = 0; i < test_iters; i++) {
        assert(p[4 * i + 3] == i + 1);
        assert(p[4 * rows + count + i + 1] == (DOUTI_DS1 | i << 13));
    }
    assert(p[4 * rows + count + test_iters + 1] == HALT);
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
    struct sgxws_ht ht = { .nop_use = 1 };
    struct sgxws_ctx ctx = { .ht = &ht, .pds_pix = { .size = 4096 } };
    uint32_t uniforms[] = {0xaaaaaaaau, 0xbbbbbbbbu, 0x3f123456u, 0x40000000u, 0x7fabcdefu, 0xffc00001u};
    struct sgxws_ht_prog p = {.pd10_const_words = 4, .pd10_const_pa = 4, .sa_base = 7, .psize = 8};
    inline_values = uniforms + 2;
    assert(sgxws_ht_upload_fs_inline(&ctx, inline_body, 2, 3, &inline_blend, 2, &p, uniforms, 5) == 0);
    assert(sgxws_ht_upload_fs_inline(&ctx, inline_body, 2, 3, &inline_blend, 2, &p, uniforms, 6) == 0x100);
    assert(p.doutu1 == 0x1000001);
    uniforms[2] = 0x3f800000u;
    uniforms[5] = 0;
    assert(sgxws_ht_upload_fs_inline(&ctx, inline_body, 2, 3, &inline_blend, 2, &p, uniforms, 6) == 0x200);
    p.psize = 7;
    assert(sgxws_ht_upload_fs_inline(&ctx, inline_body, 2, 3, &inline_blend, 2, &p, uniforms, 6) == 0);
    assert(inline_uploads == 2);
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
    ctx.pds_pix.hi = 0;
    const uint32_t iters[] = {1, 2, 3};
    first = 16;
    count = 5;
    test_iters = 3;
    assert(pd10_primary_pds(&ctx, ht.nop_use, iters, test_iters, values, first, count) == 0x100);
    assert(pd10_primary_pds(&ctx, ht.nop_use, iters, test_iters, values, 31, count) == 0);
    assert(pd10_primary_pds(&ctx, ht.nop_use, NULL, test_iters, values, first, count) == 0);
    ctx.pds_pix.used = 4092;
    assert(pd10_primary_pds(&ctx, ht.nop_use, iters, test_iters, values, first, count) == 0);
    ctx.pds_pix.used = 0;
    test_iters = 0;
    ctx.pds_pix.hi = 256;

    uint32_t pds[3], source[4];
    assert(pd10_sa9_probe(&ctx, NULL, 0, SCRATCH_VA, source, pds) == 0);
    assert(pd10_sa9_probe(&ctx, "", 0, SCRATCH_VA, source, pds) == -EINVAL);
    assert(pd10_sa9_probe(&ctx, "C", 0, SCRATCH_VA, source, pds) == -EINVAL);
    assert(pd10_sa9_probe(&ctx, "1", 0, SCRATCH_VA, source, pds) == -EINVAL);
    ht.clear = true;
    ht.n_tris = 2;
    const struct ht_tri tri = {
        .prog = -1, .tex = -1, .isp = {HT_ISPA_DEFAULT, HT_ISPB_DEFAULT},
        .argb = {MARKER, MARKER, MARKER}
    };
    ht.tris[0] = ht.tris[1] = tri;
    assert(pd10_sa9_probe(&ctx, "1", 0, SCRATCH_VA, source, pds) == -ENOMEM);
    ctx.pds_pix.hi = 0;
    assert(pd10_sa9_probe(&ctx, "b", 0, SCRATCH_VA + 4, source, pds) == -EINVAL);
    assert(pd10_sa9_probe(&ctx, "b", 0, SCRATCH_VA, NULL, pds) == -EINVAL);
    for (probe_case = 0; probe_case < 38; probe_case++) {
        const char mode[] = {"0123456789abcdefghijklmnopqrstuvwxyzAB"[probe_case], 0};
        for (unsigned i = 0; i < 4; i++)
            source[i] = 0xdeadbeefu;
        assert(pd10_sa9_probe(&ctx, mode, 0x40, SCRATCH_VA, source, pds) == 1);
        assert(pds[0] == (probe_case >= 9 && probe_case < 15 ? 0x80 : 0x40));
        const uint32_t ctl = probe_case >= 21 ? 0x20070018u : probe_case >= 19 ? 0x20030011u :
                             probe_case >= 15 || probe_case == 7 || probe_case == 8 ? 0x20070008u : 0x20070004u;
        assert(pds[1] == ctl && pds[2] == 0xc0);
        if (probe_case >= 11 && probe_case < 15) {
            assert(source[0] == color[2 - (probe_case & 1)]);
            assert(!source[1] && !source[2] && !source[3]);
        } else {
            for (unsigned i = 0; i < 4; i++)
                assert(source[i] == 0xdeadbeefu);
        }
    }
    for (unsigned a = 2; a <= 4; a++) {
        const char alloc[] = {(char)('0' + a), 0};
        assert(setenv("PD10_SA_ALLOC_PROBE", alloc, 1) == 0);
        for (probe_case = 9; probe_case < 15; probe_case++) {
            const char mode[] = {"0123456789abcde"[probe_case], 0};
            assert(pd10_sa9_probe(&ctx, mode, 0x40, SCRATCH_VA, source, pds) == 1);
            assert(pds[0] == 0x80 && pds[1] == (0x20030004u | a << 18) && pds[2] == 0xc0);
            if (probe_case >= 11)
                assert(source[0] == color[2 - (probe_case & 1)] && !source[1] && !source[2] && !source[3]);
        }
        assert(pd10_probe_sa_ctl(0x20078006u, 3, 5) == 0x20078006u);
        assert(pd10_probe_sa_ctl(0x20078006u, 9, 8) == 0x20078006u);
        assert(pd10_probe_sa_ctl(0x20078006u, 9, 5) == (0x20038006u | a << 18));
    }
    assert(setenv("PD10_SA_ALLOC_PROBE", "5", 1) == 0);
    assert(pd10_probe_sa_ctl(0x20078006u, 9, 5) == 0x20078006u);
    assert(unsetenv("PD10_SA_ALLOC_PROBE") == 0);
    for (pair_temps = 12; pair_temps <= 16; pair_temps += 4) {
        assert(setenv("PD10_TEMP_POOL_PROBE", pair_temps == 12 ? "12" : "16", 1) == 0);
        for (probe_case = 15; probe_case < 19; probe_case++) {
            const char mode[] = {"fghi"[probe_case - 15], 0};
            assert(pd10_sa9_probe(&ctx, mode, 0x40, SCRATCH_VA, source, pds) == 1);
            assert(pds[0] == 0x40 && pds[1] == (0x20070000u | pair_temps) && pds[2] == 0xc0);
        }
    }
    assert(unsetenv("PD10_TEMP_POOL_PROBE") == 0);
    ht.tris[1].argb[0] = 0;
    assert(pd10_sa9_probe(&ctx, "1", 0, SCRATCH_VA, source, pds) == -EINVAL);
    assert(probe_uploads == 64);
    probe_case = 38;
    assert(sa_secondary_limm(&ctx, color, 1, 9, false) == 0x80);
    probe_case = 39;
    assert(sa_secondary_limm(&ctx, color, 1, 9, true) == 0x80);
    return 0;
}
"""
    source = tmp / 'mesa-pds-douta.c'
    exe = tmp / 'mesa-pds-douta'
    source.write_text(mock + '\n' + functions + exercises, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def check_ht_program_capacity(cc, tmp, script):
    """Check the production table growth helper with more than 16 live variants."""
    begin = script.index('prog_grow = """')
    end = script.index('ht_replace(', begin)
    splice = {}
    exec(compile(script[begin:end], 'build-mesa.sh', 'exec'), splice)
    fixture = r"""
#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

struct sgxws_ht {
    struct ht_program {
        uint32_t shader, primary;
    } *progs;
    unsigned n_progs, max_progs;
};
"""
    exercise = r"""
int main(void)
{
    struct sgxws_ht h = {0};
    for (unsigned i = 0; i < 300; i++) {
        if (h.n_progs == h.max_progs)
            assert(ht_grow_progs(&h));
        h.progs[h.n_progs++] = (struct ht_program){0x100u * i, 0x800000u + i * 64};
    }
    assert(h.max_progs == 512);
    for (unsigned i = 0; i < h.n_progs; i++) {
        assert(h.progs[i].shader == 0x100u * i);
        assert(h.progs[i].primary == 0x800000u + i * 64);
    }
    struct ht_program *allocated = h.progs;
    h.max_progs = INT_MAX;
    assert(!ht_grow_progs(&h) && h.progs == allocated && h.max_progs == INT_MAX);
    free(h.progs);
    return 0;
}
"""
    source = tmp / 'pd10-ht-program-table.c'
    exe = tmp / 'pd10-ht-program-table'
    source.write_text(fixture + splice['prog_grow'] + exercise, encoding='utf-8')
    subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


def check_kms_frame_gating(cc, tmp):
    home = (PAYLOAD / 'home' / 'mesa-gl.h').read_text(encoding='utf-8')
    backend = (P / 'sgx_pd10_backend.c').read_text(encoding='utf-8')
    start = home.index('static int mesa_gl_ui_submit_error(')
    stop = home.index('static __attribute__((unused)) uint32_t mesa_gl_hash_rgb565(', start)
    note = backend.index('static void pd10_ui_submit_result(')
    end_note = backend.index('static void pd10_log_ui_submit(', note)
    mock = r"""
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static void pd10_ui_submit_result(int rc);
static int finishes, swaps, locks, finish_rc, swap_submits;
static void finish_frame(void)
{
 finishes++;
 if (finish_rc) pd10_ui_submit_result(finish_rc);
}
static int swap_frame(void *dpy, void *surf)
{
 (void)dpy;
 (void)surf;
 swaps++;
 if (swap_submits) pd10_ui_submit_result(0);
 return 1;
}
static void *lock_front(void *surf) { locks++; return surf; }
static int get_fd(void *bo) { (void)bo; return 42; }
static unsigned get_stride(void *bo) { (void)bo; return 4096; }
static unsigned get_format(void *bo) { (void)bo; return 0x34325258; }
static void release(void *surf, void *bo) { (void)surf; (void)bo; }
static struct {
 int ready, scanout_ok;
 void *egl_dpy, *egl_surf, *gbm_surf, *gbm_prev_bo, *gbm_cur_bo;
 void *(*gbm_surface_lock_front_buffer)(void *);
 void (*gbm_surface_release_buffer)(void *,void *);
 int (*gbm_bo_get_fd)(void *);
 unsigned (*gbm_bo_get_stride)(void *), (*gbm_bo_get_format)(void *);
 void (*glFinish)(void);
 int (*glGetError)(void), (*eglGetError)(void), (*eglSwapBuffers)(void *,void *);
} g_mesa_gl = {
 .ready=1, .scanout_ok=1, .gbm_surf=(void *)1, .glFinish=finish_frame, .eglSwapBuffers=swap_frame,
 .gbm_surface_lock_front_buffer=lock_front, .gbm_surface_release_buffer=release,
 .gbm_bo_get_fd=get_fd, .gbm_bo_get_stride=get_stride, .gbm_bo_get_format=get_format,
};
"""
    exercises = r"""
static uint64_t fake_clock(void) { static uint64_t t; return ++t; }
int main(void)
{
 unsigned pitch=0, fmt=0;
 int err=0;

 assert(setenv("PD10_UI_FRAME_RESULT", "pending", 1) == 0);
 pd10_ui_submit_result(-EAGAIN);
 pd10_ui_submit_result(0); /* another draw cannot hide the first error */
 pd10_ui_submit_result(-EIO);
 assert(mesa_gl_swap_export_dmabuf(&pitch, &fmt, &err) == -1 && err == EAGAIN);
 assert(!swaps && !locks);

 assert(setenv("PD10_UI_FRAME_RESULT", "pending", 1) == 0);
 finish_rc=-ETIMEDOUT;
 assert(mesa_gl_swap_export_dmabuf(&pitch, &fmt, &err) == -1 && err == ETIMEDOUT);
 assert(!swaps && !locks);
 finish_rc=0;

 assert(setenv("PD10_UI_FRAME_RESULT", "pending", 1) == 0);
 assert(mesa_gl_swap_export_dmabuf(&pitch, &fmt, &err) == -1 && err == ENODATA);
 assert(swaps==1 && !locks);

 assert(setenv("PD10_UI_FRAME_RESULT", "pending", 1) == 0);
 swap_submits=1;
 mesa_trace.clock_us=fake_clock;
 assert(mesa_gl_swap_export_dmabuf(&pitch, &fmt, &err) == 42 && err == 0);
 assert(pitch==4096 && fmt==0x34325258 && swaps==2 && locks==1 && finishes==4);
 assert(mesa_trace.finish==1 && mesa_trace.swap==1 && mesa_trace.lock==1 && mesa_trace.fd==1);
 return 0;
}
"""
    source = tmp / 'pd10-kms-frame-gating.c'
    exe = tmp / 'pd10-kms-frame-gating'
    source.write_text(mock + backend[note:end_note] + home[start:stop] + exercises, encoding='utf-8')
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
        check_backend_bo_lifetime(cc, tmp)
        check_sa_mode_selection(cc, tmp)
        check_sa9_readback(cc, tmp)
        check_uniform_readback(cc, tmp)
        check_sa_programs(cc, tmp, script)
        check_ht_program_capacity(cc, tmp, script)
        check_kms_frame_gating(cc, tmp)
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

    print('PASS: Stage 2 Mesa cross-build policy, smoke binary, SA mode selection, DOUTA, uniform updates and isolated SA9 encoding and eMMC-only packaging guard verified')


if __name__ == '__main__':
    main()
