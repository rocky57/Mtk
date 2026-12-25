#!/usr/bin/env python3
"""Host regression tests for radio-m3u.h (M3U/M3U8 parser, presets, content types, JSON escaping)."""
import shutil
import subprocess
import tempfile
from pathlib import Path

P = Path(__file__).resolve().parent

TEST_C = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "radio-m3u.h"

int main(void) {
 /* 1. Built-in presets are valid and unique */
 assert(RADIO_PRESET_COUNT >= 10);
 for (int i = 0; i < RADIO_PRESET_COUNT; i++) {
  assert(radio_presets[i].name[0] != '\0');
  assert(radio_presets[i].group[0] != '\0');
  assert(radio_url_ok(radio_presets[i].url));
  for (int j = i + 1; j < RADIO_PRESET_COUNT; j++) {
   assert(strcmp(radio_presets[i].url, radio_presets[j].url) != 0);
  }
 }

 /* 2. Valid M3U with BOM, #EXTINF attributes, tvg-logo, group-title, CRLF */
 const char *m3u =
  "\xef\xbb\xbf#EXTM3U\r\n"
  "#EXTINF:-1 tvg-logo=\"https://img.example.com/rnw.png\" group-title=\"Polska\",Radio Test PL\r\n"
  "https://stream.example.com/rnw.mp3\r\n"
  "#EXTINF:-1 tvg-logo=\"javascript:alert(1)\" group-title=\"BadLogo\",Chill Stream\r\n"
  "http://ice.example.com:8000/chill.aac?token=1\r\n"
  "# Duplicate URL should be skipped\r\n"
  "#EXTINF:-1,Dup\r\n"
  "https://stream.example.com/rnw.mp3\r\n"
  "# Invalid schemes must be rejected\r\n"
  "#EXTINF:-1,Local File\r\n"
  "file:///etc/passwd\r\n"
  "#EXTINF:-1,JS\r\n"
  "javascript:void(0)\r\n"
  "#EXTINF:-1,Injected\r\n"
  "https://evil.example.com/\"bad\r\n"
  "# Bare HTTP URL without EXTINF still works with fallback title\r\n"
  "https://radio.example.com/live.m3u8\r\n";

 struct radio_station out[16];
 int n = radio_parse_m3u(m3u, strlen(m3u), out, 16);
 assert(n == 3);
 assert(strcmp(out[0].name, "Radio Test PL") == 0);
 assert(strcmp(out[0].group, "Polska") == 0);
 assert(strcmp(out[0].url, "https://stream.example.com/rnw.mp3") == 0);
 assert(strcmp(out[0].logo, "https://img.example.com/rnw.png") == 0);

 assert(strcmp(out[1].name, "Chill Stream") == 0);
 assert(strcmp(out[1].group, "BadLogo") == 0);
 assert(strcmp(out[1].logo, "") == 0); /* javascript: logo stripped */

 assert(strcmp(out[2].name, "Radio #3") == 0);
 assert(strcmp(out[2].url, "https://radio.example.com/live.m3u8") == 0);

 /* 3. Content type detection */
 assert(strcmp(radio_content_type("https://a/b.mp3"), "audio/mpeg") == 0);
 assert(strcmp(radio_content_type("https://a/b.AAC?x=1"), "audio/aac") == 0);
 assert(strcmp(radio_content_type("https://a/b.m3u8?auth=2"), "application/x-mpegURL") == 0);
 assert(strcmp(radio_content_type("https://a/b.ogg"), "audio/ogg") == 0);
 assert(strcmp(radio_content_type("https://a/b.flac"), "audio/flac") == 0);

 /* 4. JSON escaping */
 char esc[64];
 radio_json_escape(esc, sizeof esc, "A \"quote\" \\ slash\n");
 assert(strcmp(esc, "A \\\"quote\\\" \\\\ slash ") == 0);

 /* 5. Invalid URL rejection */
 assert(!radio_url_ok(""));
 assert(!radio_url_ok("ftp://example.com/a.mp3"));
 assert(!radio_url_ok("http://"));
 assert(!radio_url_ok("https://example.com/a b.mp3"));
 assert(!radio_url_ok("https://example.com/a\r\nb"));

 puts("PASS: radio-m3u (presets, M3U/EXTINF, BOM, dedup, bad schemes, MIME, JSON escape)");
 return 0;
}
"""

def main():
    compilers = []
    for cc in ("cc", "clang", "gcc"):
        path = shutil.which(cc)
        if path and path not in compilers:
            compilers.append(path)
    assert compilers, "No C compiler found"
    with tempfile.TemporaryDirectory(prefix="pd10-radio-m3u-") as tmp:
        src = Path(tmp) / "test.c"
        exe = Path(tmp) / "test"
        src.write_text(TEST_C)
        for cc in compilers:
            subprocess.run([cc, "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(P), str(src), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

if __name__ == "__main__":
    main()
