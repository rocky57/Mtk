#!/usr/bin/env python3
import os, subprocess, tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
src_text = (P / 'nano-home.c').read_text()
start = src_text.index('enum glyph_mark')
end = src_text.index('static int text_cols')
snippet = src_text[start:end]

harness = f"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 1024
#define H 600
static uint16_t pixels[W * H];
static uint16_t blend565(uint16_t fg, uint16_t bg, unsigned a) {{
 unsigned fr = fg >> 11, fg_ = (fg >> 5) & 63, fb = fg & 31;
 unsigned br = bg >> 11, bg_ = (bg >> 5) & 63, bb = bg & 31;
 unsigned r = (fr * a + br * (255U - a)) / 255U;
 unsigned g = (fg_ * a + bg_ * (255U - a)) / 255U;
 unsigned b = (fb * a + bb * (255U - a)) / 255U;
 return (uint16_t)((r << 11) | (g << 5) | b);
}}
static unsigned utf8_next(const char **p) {{
 const unsigned char *s = (const unsigned char *)*p;
 unsigned c = *s++;
 if (c < 0x80) {{ *p = (const char *)s; return c; }}
 if ((c & 0xe0) == 0xc0 && s[0]) {{ unsigned v = ((c & 0x1f) << 6) | (s[0] & 0x3f); *p = (const char *)(s + 1); return v; }}
 if ((c & 0xf0) == 0xe0 && s[0] && s[1]) {{ unsigned v = ((c & 0x0f) << 12) | ((s[0] & 0x3f) << 6) | (s[1] & 0x3f); *p = (const char *)(s + 2); return v; }}
 *p = (const char *)s; return 0x3f;
}}
#include "glyphs.h"
{snippet}

int main(void) {{
 /* 1. Render Bento Hero clock "13:09" at scale=7 in (43, 120), clipped to (28, 110, 408, 252). */
 memset(pixels, 0, sizeof pixels);
 text_clip(16 + (404 - 350) / 2, 56 + 64, "13:09", 7, 0xffff, 16 + 12, 56 + 54, 16 + 404 - 12, 56 + 196);
 /* Verify colon (3rd glyph, x = 43 + 140 .. 43 + 210) has two distinct vertical dots and blank middle row. */
 int mid_row = 120 + 119 / 2;
 int colon_mid_lit = 0, colon_top_lit = 0, colon_bot_lit = 0;
 for (int x = 43 + 140; x < 43 + 210; x++) {{
  if (pixels[mid_row * W + x]) colon_mid_lit++;
  for (int y = 120 + 25; y < 120 + 50; y++) if (pixels[y * W + x]) colon_top_lit++;
  for (int y = 120 + 70; y < 120 + 95; y++) if (pixels[y * W + x]) colon_bot_lit++;
 }}
 assert(colon_mid_lit == 0);
 assert(colon_top_lit > 20);
 assert(colon_bot_lit > 20);
 /* Verify zero pixels leak into weather band (y >= 252) or outside card (x < 28 or x >= 408). */
 for (int y = 252; y < H; y++) for (int x = 0; x < W; x++) assert(pixels[y * W + x] == 0);
 for (int y = 0; y < H; y++) for (int x = 408; x < W; x++) assert(pixels[y * W + x] == 0);
 for (int y = 0; y < H; y++) for (int x = 0; x < 28; x++) assert(pixels[y * W + x] == 0);
 /* 2. Render bullet U+2022 and verify it draws a 3x3 centered dot (9 pixels), not a '?'. */
 memset(pixels, 0, sizeof pixels);
 text_clip(10, 10, "\\xe2\\x80\\xa2", 1, 0xffff, 0, 0, W, H);
 int lit = 0;
 for (int y = 0; y < 40; y++) for (int x = 0; x < 40; x++) if (pixels[y * W + x]) lit++;
 assert(lit == 9);
 /* 2b. Verify UI arrows/media symbols (←, →, ■, ▶, ●) render real vector shapes, never '?'. */
 {{
  uint16_t qbuf[40 * 40];
  memset(pixels, 0, sizeof pixels);
  text_clip(10, 10, "?", 1, 0xffff, 0, 0, W, H);
  for (int y = 0; y < 40; y++) memcpy(qbuf + y * 40, pixels + y * W, 40 * sizeof(uint16_t));
  const char *syms[] = {{ "\\xe2\\x86\\x90", "\\xe2\\x86\\x92", "\\xe2\\x96\\xa0", "\\xe2\\x96\\xb6", "\\xe2\\x97\\x8f" }};
  for (size_t s = 0; s < sizeof(syms) / sizeof(syms[0]); s++) {{
   memset(pixels, 0, sizeof pixels);
   text_clip(10, 10, syms[s], 1, 0xffff, 0, 0, W, H);
   int px = 0, same = 1;
   for (int y = 0; y < 40; y++)
    for (int x = 0; x < 40; x++) {{
     if (pixels[y * W + x]) px++;
     if (pixels[y * W + x] != qbuf[y * 40 + x]) same = 0;
    }}
   assert(px > 10 && !same);
  }}
 }}
 /* 3. Guard against scale <= 0. */
 memset(pixels, 0, sizeof pixels);
 text_clip(10, 10, "13:09", 0, 0xffff, 0, 0, W, H);
 for (int i = 0; i < W * H; i++) assert(pixels[i] == 0);
 return 0;
}}
"""

with tempfile.TemporaryDirectory() as td:
 c = Path(td) / 'bento_clock.c'
 exe = Path(td) / 'bento_clock'
 c.write_text(harness)
 subprocess.run(
  [os.environ.get('CC', 'cc'), '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(P), str(c), '-o', str(exe)],
  check=True,
 )
 subprocess.run([str(exe)], check=True)

bento = (P / 'bento-ui.h').read_text()
assert 'text_clip(BENTO_LEFT_X + ox + (BENTO_LEFT_W - 350) / 2, BENTO_ROW1_Y + 64, stamp, 7, fg,' in bento
print('PASS: Bento scale=7 clock rendering (bilinear, no stride corruption, no weather overlap) and U+2022 bullet')
