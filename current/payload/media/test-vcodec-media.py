#!/usr/bin/env python3
"""Behavior regression tests for the generic PD10 VCodec multimedia parent layer:
- pd10-vcodec-engine.h ABI match vs kernel pd10-vcodec-uapi.h + CPU fallback + PD56 seq-lock
- pd10-video.c CLI, --selftest, 0600 auth-file one-shot read/unlink + no secret leak to state
- media-hub.h URL/token validation, single-child lifecycle, alarm preemption
- media-player-ui.h HUD button geometry bounds and hit-test consistency (1024x600)
"""
import os
import shlex
import stat
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MEDIA = ROOT / 'media'
NANONET = ROOT / 'nanonet'
HOME = ROOT / 'home'
MOD = ROOT / 'module'
CC = shlex.split(os.environ.get('CC', 'cc'))


def test_abi_and_engine() -> None:
    code = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "module/pd10-vcodec-uapi.h"
#include "media/pd10-vcodec-engine.h"

_Static_assert(sizeof(struct pd10_vcodec_info) == 32, "info");
_Static_assert(sizeof(struct pd10_vcodec_buf_req) == 16, "buf");
_Static_assert(sizeof(struct pd10_vcodec_mdp_req) == 48, "mdp");
_Static_assert(sizeof(struct pd10_media_frame_hdr) == 64, "pd56 hdr");

int main(void) {
    /* 1. Fit preserves aspect ratio with even bounds inside 1024x600. */
    uint32_t dw = 0, dh = 0, x0 = 0, y0 = 0;
    pd10_vc_fit_even(640, 360, 1024, 600, &dw, &dh, &x0, &y0);
    assert(dw == 1024 && dh == 576 && x0 == 0 && y0 == 12);
    assert((dw & 1U) == 0 && (dh & 1U) == 0);

    pd10_vc_fit_even(600, 800, 1024, 600, &dw, &dh, &x0, &y0);
    assert(dw == 450 && dh == 600 && x0 == 287 && y0 == 0);

    /* 2. Engine CPU fallback converts pure red I420 -> RGB565 (R high, G/B low). */
    struct pd10_vcodec_engine eng;
    memset(&eng, 0, sizeof(eng));
    eng.fd = -1;
    uint8_t y[16 * 16], u[8 * 8], v[8 * 8];
    uint16_t dst[32 * 32];
    memset(y, 81, sizeof(y));
    memset(u, 90, sizeof(u));
    memset(v, 240, sizeof(v));
    memset(dst, 0, sizeof(dst));
    int rc = pd10_vcodec_engine_i420_to_rgb565(&eng, y, u, v, 16, 8, 8, 16, 16, dst, 32, 32, 32);
    assert(rc == 0); /* CPU fallback */
    uint16_t px = dst[16 * 32 + 16];
    unsigned r5 = (px >> 11) & 31U, g6 = (px >> 5) & 63U, b5 = px & 31U;
    assert(r5 >= 28 && g6 <= 4 && b5 <= 4);

    /* Odd scaling ratios must keep the original nearest-neighbor samples. */
    for (unsigned i = 0; i < sizeof y; i++) y[i] = (uint8_t)(i % 220 + 16);
    for (unsigned i = 0; i < sizeof u; i++) {
        u[i] = (uint8_t)(70 + i);
        v[i] = (uint8_t)(180 - i);
    }
    const unsigned widths[] = {7, 16, 29};
    for (unsigned k = 0; k < sizeof widths / sizeof widths[0]; k++) {
        unsigned dw = widths[k];
        pd10_vc_cpu_i420_to_rgb565(y, u, v, 16, 8, 8, 16, 16, dst, 32, dw, 27);
        for (unsigned dy = 0; dy < 27; dy++) {
            unsigned sy = dy * 16 / 27;
            for (unsigned dx = 0; dx < dw; dx++) {
                unsigned sx = dx * 16 / dw, uv = (sy / 2) * 8 + sx / 2;
                assert(dst[dy * 32 + dx] == pd10_vc_yuv_to_rgb565_px(y[sy * 16 + sx], u[uv], v[uv]));
            }
        }
    }

    /* 3. Mirror constants in pd10-vcodec-engine.h match kernel uapi. */
    assert(PD10_VCODEC_CAP_MDP_BLIT == (1U << 10));
    assert(PD10_VCODEC_FMT_I420 == 1U);
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-vc-eng-') as td:
        t = Path(td)
        src = t / 'test.c'
        exe = t / 'test'
        src.write_text(code, encoding='utf-8')
        subprocess.run(
            [*CC, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), str(src), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)


def test_pd10_video_selftest_and_secrets() -> None:
    with tempfile.TemporaryDirectory(prefix='pd10-vid-') as td:
        t = Path(td)
        exe = t / 'pd10-video'
        subprocess.run(
            [*CC, '-std=gnu11', '-Os', '-Wall', '-Wextra', '-Werror',
             str(MEDIA / 'pd10-video.c'), '-o', str(exe)],
            check=True,
        )
        frame = t / 'media-frame.raw'
        state = t / 'media-state.txt'
        ctrl = t / 'media-ctrl.txt'
        auth = t / 'auth.secret'
        secret = 'Authorization: Bearer SUPER_SECRET_HA_TOKEN_987654'
        auth.write_text(secret + '\n', encoding='utf-8')
        os.chmod(auth, 0o600)
        ctrl.write_text('seek 10\n', encoding='utf-8')

        out = subprocess.check_output(
            [str(exe), '--selftest', '--owner', 'ha', '--kind', 'mjpeg',
             '--title', 'Kamera Brama', '--auth-file', str(auth),
             '--frame', str(frame), '--state', str(state), '--ctrl', str(ctrl)],
            env={**os.environ, 'PD10_VCODEC_CPU_ONLY': '1'},
            text=True,
        )
        assert 'PD10_VIDEO_SELFTEST=PASS BACKEND=CPU SEQ=2 CTRL=4 ARG=10' in out, out
        assert f'AUTH_LEN={len(secret)}' in out, out
        # Secret file must be unlinked immediately and never leak into state or stdout.
        assert not auth.exists(), 'auth-file was not unlinked after read'
        assert not ctrl.exists(), 'ctrl-file was not consumed'
        assert secret not in out
        st_txt = state.read_text(encoding='utf-8')
        assert secret not in st_txt
        assert 'STATE=PLAYING' in st_txt and 'OWNER=ha' in st_txt and 'TITLE=Kamera Brama' in st_txt

        # Verify PD56 header and red center pixel written cleanly.
        raw = frame.read_bytes()
        assert len(raw) == 64 + 1024 * 600 * 2
        magic, seq, w, h, x0, y0, dw, dh, flags = struct.unpack('<9I', raw[:36])
        assert magic == 0x36354450 and (seq & 1) == 0 and seq == 2
        assert w == 1024 and h == 600 and dw == 1024 and dh == 576 and y0 == 12
        assert (flags & 2) != 0  # LIVE
        center_px = struct.unpack_from('<H', raw, 64 + (300 * 1024 + 512) * 2)[0]
        assert ((center_px >> 11) & 31) >= 28

        # Reject world-readable auth file (mode 0644 -> must not load secret, must unlink).
        auth.write_text(secret + '\n', encoding='utf-8')
        os.chmod(auth, 0o644)
        out2 = subprocess.check_output(
            [str(exe), '--selftest', '--auth-file', str(auth),
             '--frame', str(frame), '--state', str(state), '--ctrl', str(ctrl)],
            env={**os.environ, 'PD10_VCODEC_CPU_ONLY': '1'},
            text=True,
        )
        assert 'AUTH_LEN=0' in out2, out2
        assert not auth.exists()


def test_media_hub_and_player_ui() -> None:
    code = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nanonet/media-hub.h"

int main(int argc, char **argv) {
    assert(argc == 2);
    const char *dir = argv[1];
    assert(media_hub_url_ok("https://example.com/v.mp4"));
    assert(media_hub_url_ok("http://pliki:8123/api/camera_proxy_stream/camera.front"));
    assert(!media_hub_url_ok("ftp://bad/x"));
    assert(!media_hub_url_ok("http://host/../etc/passwd"));
    assert(!media_hub_url_ok("http://host/x'quote"));
    assert(media_hub_safe_token("yt", 24));
    assert(!media_hub_safe_token("../evil", 24));

    /* Request play with auth header -> 0600 secret file + request file. */
    assert(media_hub_request_play(dir, "ha", "mjpeg",
                                  "http://pliki:8123/api/camera_proxy_stream/camera.gate",
                                  "Brama", "Authorization: Bearer TOK123") == 0);
    char ap[512];
    snprintf(ap, sizeof(ap), "%s/media-auth.secret", dir);
    struct stat st;
    assert(stat(ap, &st) == 0 && (st.st_mode & 077) == 0);

    /* Alarm preemption blocks playback launch and records explicit status. */
    media_hub_poll_requests(dir, -1, -1, 1, 1);
    assert(media_stream_job == 0);
    char sp[512], buf[512];
    snprintf(sp, sizeof(sp), "%s/media-state.txt", dir);
    FILE *f = fopen(sp, "rb");
    assert(f != NULL);
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    assert(strstr(buf, "STATE=STOPPED") != NULL);
    assert(strstr(buf, "Budzik") != NULL);
    assert(strstr(buf, "TOK123") == NULL);
    assert(media_hub_request_play_ex(dir, "yt", "video", "https://cdn.example/video",
            "Film", NULL, "PD10\r\nbad", NULL) < 0);
    assert(media_hub_request_play_ex(dir, "yt", "video", "https://cdn.example/video",
            "Film", NULL, "PD10 test", "/tmp/local") < 0);
    assert(media_hub_request_play_ex(dir, "yt", "video", "https://cdn.example/video",
            "Film\nDruga linia", NULL, "PD10 test", "https://cdn.example/audio") == 0);
    char request[512];
    snprintf(request, sizeof(request), "%s/media-request.txt", dir);
    f = fopen(request, "rb"); assert(f);
    n = fread(buf, 1, sizeof(buf)-1, f); fclose(f);
    buf[n]=0;
    assert(!strcmp(buf, "play\nyt\nvideo\nhttps://cdn.example/video\n"
                       "Film Druga linia\n0\nPD10 test\nhttps://cdn.example/audio\n"));
    media_hub_write_state(dir, "ERROR", "yt", "video", "Film", "HTTP 403");
    media_stream_job = 123;
    strcpy(media_stream_owner, "yt");
    assert(media_hub_handle_reap(123, 2 << 8, dir));
    f = fopen(sp, "rb"); assert(f);
    n = fread(buf, 1, sizeof(buf)-1, f); fclose(f);
    buf[n]=0;
    assert(strstr(buf, "STATE=ERROR") && strstr(buf, "HTTP 403"));
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-mhub-') as td:
        t = Path(td)
        src = t / 'hub.c'
        exe = t / 'hub'
        src.write_text(code, encoding='utf-8')
        subprocess.run(
            [*CC, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), str(src), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe), str(t)], check=True)

    # Verify media-player-ui.h compiles cleanly and HUD buttons stay inside 1024x600 without overlap.
    ui_code = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#define W 1024
#define H 600
static uint16_t pixels[W * H];
static int desktop_page = 1;
static uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3)); }
static void rect(int x, int y, int w, int h, uint16_t c) { (void)x;(void)y;(void)w;(void)h;(void)c; }
static void bento_fill_rr(int x, int y, int w, int h, int r, uint16_t c, unsigned a) { (void)x;(void)y;(void)w;(void)h;(void)r;(void)c;(void)a; }
static void bento_stroke_rr(int x, int y, int w, int h, int r, uint16_t c, unsigned a) { (void)x;(void)y;(void)w;(void)h;(void)r;(void)c;(void)a; }
static void bento_dot(int x, int y, int r, uint16_t c) { (void)x;(void)y;(void)r;(void)c; }
static void text(int x, int y, const char *s, int sc, uint16_t c) { (void)x;(void)y;(void)s;(void)sc;(void)c; }
static void text_wrap_clip(int x, int y, const char *s, int sc, uint16_t c, int mw, int ml, int x0, int y0, int x1, int y1) {
 (void)x;(void)y;(void)s;(void)sc;(void)c;(void)mw;(void)ml;(void)x0;(void)y0;(void)x1;(void)y1;
}
#include <string.h>
static void *copy_test_frame(void *, const void *, size_t);
#define memcpy copy_test_frame
#include "home/media-player-ui.h"
#undef memcpy

static struct {
    struct mp_frame_hdr header;
    uint16_t pixels[W * H];
} test_frame;
static int race_copy;

static void *copy_test_frame(void *dst, const void *src, size_t n) {
    void *result = memcpy(dst, src, n);
    if (src == test_frame.pixels && race_copy)
        test_frame.header.seq += 2U;
    return result;
}

static int overlaps(struct mp_btn_rect a, struct mp_btn_rect b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}
int main(void) {
    struct mp_btn_rect btns[] = { mp_btn_back, mp_btn_home, mp_btn_rwd, mp_btn_toggle, mp_btn_fwd, mp_btn_stop, mp_bar_seek };
    size_t n = sizeof(btns) / sizeof(btns[0]);
    for (size_t i = 0; i < n; i++) {
        assert(btns[i].x >= 0 && btns[i].y >= 0 && btns[i].x + btns[i].w <= W && btns[i].y + btns[i].h <= H);
        for (size_t j = i + 1; j < n; j++) assert(!overlaps(btns[i], btns[j]));
    }
    media_player_open("yt", "video", "Test Film", 1000ULL);
    assert(mp_active == 1 && mp_hud_visible == 1);
    mp_map_hdr = &test_frame.header;
    test_frame.header = (struct mp_frame_hdr){.magic = MP_FRAME_MAGIC, .seq = 2,
                                             .width = W, .height = H};
    test_frame.pixels[0] = 0x1234;
    test_frame.pixels[W * H - 1] = 0x5678;
    assert(mp_poll_frame() && mp_have_frame);
    uint32_t gen = mp_gpu_gen;

    test_frame.header.seq = 4;
    test_frame.pixels[0] = 0x4321;
    test_frame.pixels[W * H - 1] = 0x8765;
    race_copy = 1;
    assert(!mp_poll_frame() && mp_gpu_gen == gen);
    media_player_render();
    assert(pixels[W * 100] == 0);
    assert(mp_frame_buf[mp_frame_front][0] == 0x1234);
    assert(mp_frame_buf[mp_frame_front][W * H - 1] == 0x5678);

    race_copy = 0;
    assert(mp_poll_frame() && mp_gpu_gen != gen && mp_last_seq == 6);
    assert(mp_frame_buf[mp_frame_front][0] == 0x4321);
    assert(mp_frame_buf[mp_frame_front][W * H - 1] == 0x8765);
    mp_map_hdr = NULL;
    /* Alarm preemption closes player immediately. */
    assert(media_player_tick(1200ULL, 1) == 1);
    assert(mp_active == 0);
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-mpui-') as td:
        t = Path(td)
        src = t / 'ui.c'
        exe = t / 'ui'
        src.write_text(ui_code, encoding='utf-8')
        subprocess.run(
            [*CC, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), str(src), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)


def test_generic_parent_wiring() -> None:
    yt_ui = (HOME / 'yt-ui.h').read_text(encoding='utf-8')
    ha_ui = (HOME / 'ha-ui.h').read_text(encoding='utf-8')
    net_c = (NANONET / 'nano-net.c').read_text(encoding='utf-8')
    assert 'media_player_open_now("yt", "video"' in yt_ui
    assert 'media_player_open_now("ha", "mjpeg"' in ha_ui
    assert 'pd10-vcodec-engine.h' not in yt_ui and 'pd10-vcodec-engine.h' not in ha_ui
    assert 'media_hub_request_play_ex(run_dir,"yt","video"' in net_c
    assert 'media_hub_request_play(run_dir,"ha","mjpeg"' in net_c
    assert 'media_hub_stop(run_dir);' in net_c


if __name__ == '__main__':
    test_abi_and_engine()
    test_pd10_video_selftest_and_secrets()
    test_media_hub_and_player_ui()
    test_generic_parent_wiring()
    print('PASS: generic VCodec engine, pd10-video, media-hub parent, and media-player-ui verified')
