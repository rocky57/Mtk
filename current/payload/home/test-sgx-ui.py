#!/usr/bin/env python3
"""Host regression tests for current/payload/home/sgx-ui.h (and nano-home.c on Linux)."""
import os
from pathlib import Path
import platform
import shlex
import subprocess
import sys
import tempfile

P = Path(__file__).resolve().parent

MOCK_HOOKS = r'''
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include "../module/pd10-sgx-uapi.h"

static int mock_mode = 0; /* 0=PASS, 1=ENOENT, 2=BIF_FAULT */
static int mock_open_calls = 0, mock_close_calls = 0, mock_gem_closes = 0;
static int mock_submits = 0;
static uint8_t mock_bo_mem[256 * 128 * 2];

static int mock_sgx_open(const char *path, int flags) {
 (void)path; (void)flags;
 if (mock_mode == 1) { errno = ENOENT; return -1; }
 mock_open_calls++;
 return 42;
}
static int mock_sgx_close(int fd) {
 if (fd == 42) mock_close_calls++;
 return 0;
}
static int mock_sgx_ioctl(int fd, unsigned long req, void *arg) {
 if (fd != 42) { errno = EBADF; return -1; }
 if (req == DRM_IOCTL_PD10_SGX_BO_CREATE) {
  struct drm_pd10_sgx_bo_create *bo = (struct drm_pd10_sgx_bo_create *)arg;
  bo->handle = 7U;
  bo->gpu_va = 0x00400000U;
  bo->dma_addr = 0x03a00000U;
  bo->actual_size = bo->size;
  memset(mock_bo_mem, 0, sizeof mock_bo_mem);
  return 0;
 }
 if (req == DRM_IOCTL_PD10_SGX_SUBMIT) {
  struct drm_pd10_sgx_submit *s = (struct drm_pd10_sgx_submit *)arg;
  mock_submits++;
  if (mock_mode == 2 && mock_submits == 5) {
   s->irq_hits = 1U;
   s->bif_int_stat = 0x0000d000U;
   s->bif_fault = 0x00402000U;
   return 0;
  }
  uint32_t *dst = (uint32_t *)(mock_bo_mem + s->out_offset);
  for (uint32_t i = 0; i < s->dword_count; i++) {
   uint32_t w = s->color0;
   if (s->pattern == PD10_SGX_PAT_CHECKER) w = (i & 1U) ? s->color1 : s->color0;
   else if (s->pattern == PD10_SGX_PAT_STRIPES) w = ((i >> 2) & 1U) ? s->color1 : s->color0;
   else if (s->pattern == PD10_SGX_PAT_TRIANGLE) {
    uint32_t row = (s->out_offset / (s->dword_count * 4U)) & 127U;
    uint32_t mid = s->dword_count / 2U;
    uint32_t half = row / 2U;
    w = (i + half >= mid && i <= mid + half) ? s->color0 : s->color1;
   }
   dst[i] = w;
  }
  s->irq_hits = 1U;
  s->bif_int_stat = 0x00008000U;
  s->bif_fault = 0U;
  return 0;
 }
 if (req == DRM_IOCTL_PD10_SGX_BO_READ) {
  struct drm_pd10_sgx_bo_read *r = (struct drm_pd10_sgx_bo_read *)arg;
  memcpy((void *)(uintptr_t)r->user_ptr, mock_bo_mem + r->offset, r->size);
  return 0;
 }
 /* GEM_CLOSE */
 mock_gem_closes++;
 return 0;
}
#define SGX_UI_OPEN(p, f) mock_sgx_open((p), (f))
#define SGX_UI_IOCTL(fd, r, a) mock_sgx_ioctl((fd), (r), (a))
#define SGX_UI_CLOSE(fd) mock_sgx_close((fd))
'''

STANDALONE_STUBS = r'''
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define W 1024
#define H 600
static uint16_t pixels[W * H];
static const char *music_run_dir = "/run/pd10";
static uint16_t rgb(unsigned r,unsigned g,unsigned b){return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));}
static void rect(int x,int y,int w,int h,uint16_t c){
 for(int j=y;j<y+h&&j<H;j++)if(j>=0)for(int i=x;i<x+w&&i<W;i++)if(i>=0)pixels[j*W+i]=c;
}
static void text(int x,int y,const char *s,int sc,uint16_t c){(void)x;(void)y;(void)s;(void)sc;(void)c;}
static int text_wrap_clip(int x,int y,const char *s,int sc,uint16_t c,int cols,int rows,int x0,int y0,int x1,int y1){
 (void)x;(void)y;(void)s;(void)sc;(void)c;(void)cols;(void)rows;(void)x0;(void)y0;(void)x1;(void)y1;return 1;
}
static int hit(int x,int y,int bx,int by,int bw,int bh){return x>=bx&&x<bx+bw&&y>=by&&y<by+bh;}
static void bento_sub_bg(void){memset(pixels,0,sizeof pixels);}
static void wifi_button(int x,int y,int w,int h,const char *label,int active,int scale){
 (void)x;(void)y;(void)w;(void)h;(void)label;(void)active;(void)scale;
}
static int music_path(char *out,size_t cap,const char *name){
 int n=snprintf(out,cap,"%s/%s",music_run_dir,name);return n>0&&(size_t)n<cap;
}
#include "sgx-ui.h"
'''

LINUX_PREFIX = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#define TEST_FULL_NANO_HOME 1
'''

COMMON_TESTS = r'''
#include <assert.h>

int main(int argc, char **argv) {
 assert(argc == 2);
 music_run_dir = argv[1];

 /* 1. Open from Settings -> runs 128 hardware submits, blits 512x256, closes GEM + fd. */
 mock_mode = 0;
#ifdef TEST_FULL_NANO_HOME
 settings_screen = 1;
 settings_touch(180, 320, 1000);
 assert(!settings_screen && sgx_screen);
#else
 sgx_ui_open();
 assert(sgx_screen);
#endif
 assert(sgx_ui_have_frame == 1);
 assert(sgx_ui_runs == 1U && sgx_ui_errors == 0U);
 assert(mock_submits == 128);
 assert(mock_gem_closes == 1 && mock_open_calls == mock_close_calls);
 assert(strstr(sgx_ui_status, "SGX531 PASS: SUBMIT 128/128") != NULL);

 memset(pixels, 0, W * H * sizeof(*pixels));
 sgx_ui_render();
 /* Verify 2x upscale wrote non-zero GPU pixels inside (32..543, 84..339). */
 assert(pixels[90 * W + 40] != 0);
 assert(pixels[90 * W + 40] == pixels[90 * W + 41]);
 assert(pixels[90 * W + 40] == pixels[91 * W + 40]);

 /* Verify 0600 log file written in run_dir. */
 char logp[PATH_MAX];
 struct stat st;
 assert(music_path(logp, sizeof logp, "sgx-ui.txt"));
 assert(stat(logp, &st) == 0 && (st.st_mode & 07777) == 0600);

 /* 2. Next preset + render button cycles preset (including ANIMACJA GPU) and animates cleanly. */
 sgx_ui_touch(700, 260);
 assert(sgx_ui_preset == 1U && sgx_ui_runs == 2U);
 sgx_ui_touch(700, 260);
 sgx_ui_touch(700, 260);
 assert(sgx_ui_preset == 3U && sgx_ui_runs == 4U);
 assert(sgx_ui_animating() == 1);
 assert(strstr(sgx_ui_status, "ANIMACJA GPU") != NULL);
 assert(sgx_ui_tick(sgx_ui_anim_next_ms + 1ULL, 0) == 0);
 assert(sgx_ui_tick(sgx_ui_anim_next_ms + 1ULL, 1) == 1);
 assert(sgx_ui_anim_frame == 1U && sgx_ui_runs == 5U);
 assert(mock_gem_closes == 5 && mock_open_calls == mock_close_calls);

 /* 3. Missing device (ENOENT) does not crash, stops animation, and reports clear error. */
 mock_mode = 1;
 sgx_ui_touch(700, 110);
 assert(sgx_ui_errors == 1U && sgx_ui_anim_active == 0);
 assert(strstr(sgx_ui_status, "NIEDOST") != NULL);

 /* 4. BIF fault still closes GEM handle + fd and increments error count. */
 mock_mode = 2;
 mock_submits = 0;
 sgx_ui_touch(700, 110);
 assert(sgx_ui_errors == 2U);
 assert(mock_gem_closes == 6 && mock_open_calls == mock_close_calls);
 assert(strstr(sgx_ui_detail, "BIF=0000d000/00402000") != NULL);

 /* 5. BACK returns from screen cleanly. */
 sgx_ui_touch(900, 36);
 assert(!sgx_screen);
 assert(!m12_request);
 sgx_ui_open();
 sgx_ui_touch(650, 37);
 assert(!sgx_screen && m12_request && !sgx_ui_anim_active);
 return 0;
}
'''


def main() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    full_linux = platform.system() == 'Linux'
    src_body = MOCK_HOOKS + (LINUX_PREFIX if full_linux else STANDALONE_STUBS) + COMMON_TESTS
    with tempfile.TemporaryDirectory(prefix='pd10-sgx-ui-') as td:
        tdir = Path(td)
        src = tdir / 'test_sgx_ui.c'
        exe = tdir / 'test_sgx_ui'
        run_dir = tdir / 'run'
        run_dir.mkdir()
        src.write_text(src_body, encoding='utf-8')
        flags = ['-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                 '-Wno-misleading-indentation', '-DNANO_HOST_TEST',
                 f'-I{P}']
        subprocess.run(cc + flags + [str(src), '-o', str(exe)], check=True, timeout=60)
        subprocess.run([str(exe), str(run_dir)], check=True, timeout=30)
        if full_linux:
            subprocess.run(cc + flags + [str(P/'test-present.c'), '-o', str(exe)], check=True, timeout=90)
            subprocess.run([exe], check=True, timeout=30)
            subprocess.run([sys.executable, P/"test-kms-present.py"], check=True, timeout=60)
    mode = 'full nano-home.c' if full_linux else 'standalone sgx-ui.h'
    print(f'PASS: SGX531 UI render, 2x blit, preset cycle, ENOENT/BIF-fault safety verified ({mode})')


if __name__ == '__main__':
    main()
