#!/usr/bin/env python3
"""Host regression tests for modern Bento Music/Radio/Spotify/Cast UI,
cached bento_sub_bg(), binary cover art validation, and live animations."""
import shutil
import subprocess
import tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
src_text = (P / "nano-home.c").read_text()
start = src_text.index("enum glyph_mark")
ui_helpers_end = src_text.index("static uint16_t blend565(uint16_t s,uint16_t d,unsigned a){")
text_full = src_text[start:ui_helpers_end]

HARNESS = f"""
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define W 1024
#define H 600
#define NANO_HOST_TEST 1

static uint16_t pixels[W * H];
static int audio_settings_screen = 0;
static char audio_label[128] = "PLAY: Demo Track.mp3";
static char audio_test_status[192] = "Audio ready";
static const char *key_rows[3][4] = {{
 {{"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"}},
 {{"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}},
 {{"!@#$%^&*()", "-_=+[]{{}};:", "'\\",.<>/?", "`~|\\\\"}},
}};

static uint16_t rgb(unsigned r, unsigned g, unsigned b) {{
 return (uint16_t)(((r & 0xf8U) << 8) | ((g & 0xfcU) << 3) | (b >> 3));
}}
static uint16_t blend565(uint16_t fg, uint16_t bg, unsigned a) {{
 unsigned fr = fg >> 11, fg_ = (fg >> 5) & 63, fb = fg & 31;
 unsigned br = bg >> 11, bg_ = (bg >> 5) & 63, bb = bg & 31;
 unsigned r = (fr * a + br * (255U - a)) / 255U;
 unsigned g = (fg_ * a + bg_ * (255U - a)) / 255U;
 unsigned b = (fb * a + bb * (255U - a)) / 255U;
 return (uint16_t)((r << 11) | (g << 5) | b);
}}
static int hit(int x, int y, int rx, int ry, int rw, int rh) {{
 return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}}
static unsigned utf8_next(const char **p) {{
 const unsigned char *s = (const unsigned char *)*p;
 unsigned c = *s++;
 if (c < 0x80) {{ *p = (const char *)s; return c; }}
 if ((c & 0xe0) == 0xc0 && s[0]) {{ unsigned v = ((c & 0x1f) << 6) | (s[0] & 0x3f); *p = (const char *)(s + 1); return v; }}
 if ((c & 0xf0) == 0xe0 && s[0] && s[1]) {{ unsigned v = ((c & 0x0f) << 12) | ((s[0] & 0x3f) << 6) | (s[1] & 0x3f); *p = (const char *)(s + 2); return v; }}
 *p = (const char *)s; return 0x3f;
}}
static void rect(int x, int y, int w, int h, uint16_t c) {{
 for (int j = 0; j < h; j++) for (int i = 0; i < w; i++)
  if (x + i >= 0 && x + i < W && y + j >= 0 && y + j < H) pixels[(y + j) * W + x + i] = c;
}}
#include "glyphs.h"
{text_full}
static int audio_request(const char *path) {{ (void)path; return 1; }}
static void wifi_button(int x, int y, int w, int h, const char *label, int active, int scale) {{
 (void)scale;
 rect(x, y, w, h, active ? rgb(20, 120, 160) : rgb(30, 46, 68));
 text(x + 8, y + 8, label, 1, rgb(240, 248, 255));
}}
#include "bento-theme.h"
#include "music-ui.h"

int main(int argc, char **argv) {{
 assert(argc == 2);
 music_run_dir = argv[1];

 /* 1. Cached bento_sub_bg produces identical frames */
 bento_sub_bg();
 assert(bento_sub_bg_ready == 1);
 uint16_t p0 = pixels[300 * W + 512];
 memset(pixels, 0, sizeof pixels);
 bento_sub_bg();
 assert(pixels[300 * W + 512] == p0);

 /* 2. Render all 3 source tabs (MP3 | RADIO | SPOTIFY) and verify no crash */
 music_open();
 assert(music_screen == 1 && music_tab == 0);
 music_render();
 /* Switch to RADIO tab via segmented bar hit */
 music_touch(500, 105);
 assert(music_tab == 3);
 music_render();
 /* Switch to SPOTIFY tab */
 music_touch(820, 105);
 assert(music_tab == 1);
 music_render();
 /* Back to MP3 tab */
 music_touch(180, 105);
 assert(music_tab == 0);
 music_render();

 /* 3. Animation tick advances when playing, halts when alarm blocks */
 music_tab = 0;
 unsigned p_before = music_anim_phase;
 assert(music_ui_tick(1000, 1) == 1);
 assert(music_anim_phase == ((p_before + 1U) & 255U));
 assert(music_ui_tick(1010, 0) == 0); /* alarm/blanked inhibits animation */

 /* 4. Cover art validation: reject bad magic, accept valid PD10CVR1 */
 char path[PATH_MAX];
 snprintf(path, sizeof path, "%s/music-cover.rgb565", music_run_dir);
 unlink(path);
 FILE *f = fopen(path, "wb");
 assert(f);
 fputs("BADMAGIC", f);
 fclose(f);
 music_load_cover();
 assert(music_cover_ok == 0);

 f = fopen(path, "wb");
 assert(f);
 unsigned char hdr[12] = {{'P','D','1','0','C','V','R','1', 16, 0, 16, 0}};
 fwrite(hdr, 1, 12, f);
 uint16_t img[16 * 16];
 for (int i = 0; i < 256; i++) img[i] = rgb(255, 80, 120);
 fwrite(img, 2, 256, f);
 fclose(f);
 music_load_cover();
 assert(music_cover_ok == 1 && music_cover_w == 16 && music_cover_h == 16);
 music_render();

 /* 5. Symlink cover art rejected */
 unlink(path);
 char target[PATH_MAX];
 snprintf(target, sizeof target, "%s/real.bin", music_run_dir);
 f = fopen(target, "wb");
 assert(f);
 fwrite(hdr, 1, 12, f);
 fwrite(img, 2, 256, f);
 fclose(f);
 assert(symlink(target, path) == 0);
 music_load_cover();
 assert(music_cover_ok == 0);

 /* 6. Radio catalog & local speaker actions allowed & header CAST pill opens Cast discovery */
 assert(music_allowed("radio_presets"));
 assert(music_allowed("radio_pl"));
 assert(music_allowed("radio_top"));
 assert(music_allowed("radio_play_local"));
 assert(music_allowed("radio_stop_local"));
 music_pending = 0;
 music_list_kind = 0;
 music_output_cast = 0;
 music_cast_device[0] = 0;
 music_touch(700, 38); /* header shared GŁOŚNIK <-> CAST switcher */
 assert(music_output_cast == 1 && music_list_kind == 4);
 music_render();
 /* Tapping again switches back to local speaker */
 music_list_kind = 0;
 music_touch(700, 38);
 assert(music_output_cast == 0);
 music_render();

 puts("PASS: Bento Music UI (4 tabs, cached bg, cover validation, live anim, radio+cast actions)");
 return 0;
}}
"""

def main():
    compilers = []
    for cc in ("cc", "clang", "gcc"):
        path = shutil.which(cc)
        if path and path not in compilers:
            compilers.append(path)
    assert compilers, "No C compiler found"
    with tempfile.TemporaryDirectory(prefix="pd10-music-bento-") as tmp:
        src = Path(tmp) / "test.c"
        exe = Path(tmp) / "test"
        run = Path(tmp) / "run"
        run.mkdir()
        src.write_text(HARNESS)
        for idx, cc in enumerate(compilers):
            run = Path(tmp) / f"run-{idx}"
            run.mkdir()
            subprocess.run(
                [cc, "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                 "-I", str(P), str(src), "-o", str(exe)],
                check=True,
            )
            subprocess.run([str(exe), str(run)], check=True)

if __name__ == "__main__":
    main()
