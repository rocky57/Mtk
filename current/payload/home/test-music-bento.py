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
#include "yt-ui.h"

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
 assert(music_allowed("local_volume"));
 assert(music_allowed("cast_select"));
 assert(music_allowed("music_play_cast"));
 music_pending = 0;
 music_list_kind = 0;
 music_output_cast = 0;
 music_cast_device[0] = 0;
 music_touch(700, 38); /* header shared GŁOŚNIK <-> CAST switcher */
 assert(music_cast_modal == 1);
 music_render();
 /* Tapping again closes modal and keeps local speaker */
 music_list_kind = 0;
 music_touch(700, 38);
 assert(music_output_cast == 0 && music_cast_modal == 0);
 music_render();

 /* 7. Smart music_open(): Radio playing -> opens Radio tab (3); Spotify playing -> Spotify tab (1) */
 char rstat_path[PATH_MAX], rcur_path[PATH_MAX], sp_path[PATH_MAX];
 snprintf(rstat_path, sizeof rstat_path, "%s/radio-local-status.txt", music_run_dir);
 snprintf(rcur_path, sizeof rcur_path, "%s/radio-current.txt", music_run_dir);
 snprintf(sp_path, sizeof sp_path, "%s/spotify-playback.txt", music_run_dir);
 f = fopen(rstat_path, "wb"); assert(f); fputs("HTTP=200 CT=audio/mpeg STREAMING\\n", f); fclose(f);
 f = fopen(rcur_path, "wb"); assert(f); fputs("Radio 357\\nPolska\\nhttps://stream.example/357\\n", f); fclose(f);
 music_open();
 assert(music_screen == 1 && music_tab == 3);
 unlink(rstat_path);
 unlink(rcur_path);
 music_radio_title[0] = 0;
 music_status[0] = 0;
 music_cast_status[0] = 0;
 f = fopen(sp_path, "wb"); assert(f); fputs("Source: Spotify Connect\\nState: playing\\nTrack: Demo\\n", f); fclose(f);
 music_open();
 assert(music_screen == 1 && music_tab == 1);
 unlink(sp_path);
 music_open();
 assert(music_screen == 1 && music_tab == 0);

 /* 8. Radio tab volume bar controls active output: PD10 speaker (local_volume) vs Cast (cast_volume) */
 char act_path[PATH_MAX], act_buf[256];
 snprintf(act_path, sizeof act_path, "%s/music-action", music_run_dir);
 unlink(act_path);
 music_tab = 3;
 music_output_cast = 0;
 music_pending = 0;
 music_local_volume = 50;
 music_touch(640, 445); /* '+' on Radio volume bar in local speaker mode */
 f = fopen(act_path, "rb");
 assert(f != NULL);
 memset(act_buf, 0, sizeof act_buf);
 assert(fread(act_buf, 1, sizeof act_buf - 1, f) > 0);
 fclose(f);
 assert(strstr(act_buf, " local_volume 55\\n") != NULL);
 unlink(act_path);
 music_pending = 0;

 music_output_cast = 1;
 music_cast_volume = 30;
 music_touch(640, 445); /* '+' on Radio volume bar in Cast mode */
 f = fopen(act_path, "rb");
 assert(f != NULL);
 memset(act_buf, 0, sizeof act_buf);
 assert(fread(act_buf, 1, sizeof act_buf - 1, f) > 0);
 fclose(f);
 assert(strstr(act_buf, " cast_volume 35\\n") != NULL);
 unlink(act_path);
 music_pending = 0;

 /* 9. Cast modal selection sends valid music_select <gen>:<idx> (not raw IP!) */
 memset(&music_catalog, 0, sizeof music_catalog);
 snprintf(music_catalog.generation, sizeof music_catalog.generation, "gen42");
 snprintf(music_catalog.kind, sizeof music_catalog.kind, "cast");
 music_catalog.count = 1;
 snprintf(music_catalog.rows[0].type, sizeof music_catalog.rows[0].type, "cast");
 snprintf(music_catalog.rows[0].key, sizeof music_catalog.rows[0].key, "192.168.1.55");
 snprintf(music_catalog.rows[0].title, sizeof music_catalog.rows[0].title, "Salon TV");
 music_cast_modal = 1;
 music_cast_page = 0;
 music_touch(200, 240);
 assert(music_cast_modal == 0 && music_output_cast == 1);
 f = fopen(act_path, "rb");
 assert(f != NULL);
 memset(act_buf, 0, sizeof act_buf);
 assert(fread(act_buf, 1, sizeof act_buf - 1, f) > 0);
 fclose(f);
 assert(strstr(act_buf, " music_select gen42:0\\n") != NULL);
 unlink(act_path);
 music_pending = 0;

 /* 10. Radio list tap in Cast mode sends music_play_cast and returns to Radio tab */
 memset(&music_catalog, 0, sizeof music_catalog);
 snprintf(music_catalog.generation, sizeof music_catalog.generation, "rad99");
 snprintf(music_catalog.kind, sizeof music_catalog.kind, "radio_presets");
 music_catalog.count = 1;
 snprintf(music_catalog.rows[0].type, sizeof music_catalog.rows[0].type, "radio");
 snprintf(music_catalog.rows[0].key, sizeof music_catalog.rows[0].key, "https://stream.example.com/live.mp3");
 snprintf(music_catalog.rows[0].title, sizeof music_catalog.rows[0].title, "Radio Test");
 snprintf(music_catalog.rows[0].subtitle, sizeof music_catalog.rows[0].subtitle, "Polska");
 music_list_kind = 11;
 music_output_cast = 1;
 music_row_command(0, 0);
 assert(music_list_kind == 0 && music_tab == 3);
 f = fopen(act_path, "rb");
 assert(f != NULL);
 memset(act_buf, 0, sizeof act_buf);
 assert(fread(act_buf, 1, sizeof act_buf - 1, f) > 0);
 fclose(f);
 assert(strstr(act_buf, " music_play_cast rad99:0\\n") != NULL);
 unlink(act_path);

 /* 11. YouTube UI: never shows PAUZA when idle or tapping Play with empty target */
 assert(yt_playing == 0 && yt_progress == 0);
 yt_query[0] = 0;
 yt_list_count = 0;
 yt_selected = -1;
 yt_ui_touch(100, 280); /* Hero ODTWÓRZ with empty query -> opens keyboard, yt_playing stays 0 */
 assert(yt_playing == 0 && yt_keyboard == 1);
 yt_keyboard = 0;
 yt_ui_render();
 assert(yt_playing == 0);

 puts("PASS: Bento Music + YouTube UI (smart widget routing, active speaker/Cast volume, Cast modal select, radio cast, YT idle state)");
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
