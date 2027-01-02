#!/usr/bin/env python3
"""Host regression tests for Bootstrap web UI login, password hashing, session cookies, and SMB photo helpers."""
import os
import pathlib
import shutil
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent


def extract_between(text: str, start_marker: str, end_marker: str) -> str:
    a = text.index(start_marker)
    b = text.index(end_marker, a)
    return text[a:b]


def main() -> None:
    nanonet = (ROOT / 'nano-net.c').read_text()
    pw_helpers = (
        extract_between(nanonet, 'static int web_pass_ok(', '\nstatic int send_all(')
        + '\n'
        + extract_between(nanonet, 'static int cookie_session_ok(', '\nstatic int url_decode(')
    )

    test_c = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "smb-upload.h"

/* Minimal standalone stubs matching nano-net.c helper contracts */
static int test_mode = 1;
static const char *runtime_version = "v30.11-test";
static char pin[16] = "12345678";
static char session_token[49] = "0123456789abcdef0123456789abcdef0123456789abcdef";
static char web_pass_file[PATH_MAX];

static int equal(const char *a, const char *b) {
 size_t la = strlen(a), lb = strlen(b), n = la > lb ? la : lb;
 unsigned diff = (unsigned)(la ^ lb);
 for (size_t i = 0; i < n; i++)
  diff |= (unsigned char)(i < la ? a[i] : 0) ^ (unsigned char)(i < lb ? b[i] : 0);
 return diff == 0;
}
static int random_bytes(void *p, size_t n) {
 unsigned char *b = p;
 for (size_t i = 0; i < n; i++) b[i] = (unsigned char)(0xA5U + i * 17U);
 return 0;
}
static void hex(char *out, const unsigned char *b, size_t n) {
 static const char h[] = "0123456789abcdef";
 for (size_t i = 0; i < n; i++) { out[i * 2] = h[b[i] >> 4]; out[i * 2 + 1] = h[b[i] & 15]; }
 out[n * 2] = 0;
}
/* Deterministic 32-byte digest stub for host test (proves salting & mismatch rejection) */
static int spotify_sha256(const unsigned char *in, size_t n, unsigned char out[32]) {
 memset(out, 0, 32);
 uint32_t acc = 0x811c9dc5U;
 for (size_t i = 0; i < n; i++) {
  acc ^= in[i];
  acc *= 16777619U;
  out[i & 31] ^= (unsigned char)(acc ^ (acc >> 8) ^ in[i]);
 }
 for (int i = 0; i < 32; i++) out[i] ^= (unsigned char)((acc >> (i & 15)) + i * 13);
 return 0;
}
static int settings_atomic(const char *dir, const char *name, const char *data) {
 char p[PATH_MAX], tmp[PATH_MAX];
 int plen = snprintf(p, sizeof p, "%s/%s", dir, name);
 int tlen = snprintf(tmp, sizeof tmp, "%s/.%s.tmp", dir, name);
 if (plen < 0 || (size_t)plen >= sizeof p || tlen < 0 || (size_t)tlen >= sizeof tmp) return -1;
 int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
 if (fd < 0) return -1;
 FILE *w = fdopen(fd, "w");
 if (!w) { close(fd); unlink(tmp); return -1; }
 int ok = fputs(data, w) >= 0 && !fflush(w);
 if (fclose(w)) ok = 0;
 if (!ok || rename(tmp, p)) { unlink(tmp); return -1; }
 return 0;
}
static int hdr(const char *r, const char *name, char *out, size_t cap) {
 size_t len = strlen(name);
 for (const char *p = strstr(r, "\r\n"); p && p[2] && memcmp(p, "\r\n\r\n", 4); p = strstr(p + 2, "\r\n")) {
  p += 2;
  if (!strncasecmp(p, name, len) && p[len] == ':') {
   p += len + 1;
   while (*p == ' ' || *p == '\t') p++;
   size_t n = strcspn(p, "\r\n");
   if (n >= cap) n = cap - 1;
   memcpy(out, p, n); out[n] = 0;
   return 1;
  }
 }
 return 0;
}
static void escape_html(FILE *f, const char *s) {
 for (; *s; s++) {
  if (*s == '&') fputs("&amp;", f);
  else if (*s == '<') fputs("&lt;", f);
  else if (*s == '>') fputs("&gt;", f);
  else if (*s == '"') fputs("&quot;", f);
  else fputc(*s, f);
 }
}
''' + pw_helpers + r'''
#include "web-ui.h"

int main(int argc, char **argv) {
 assert(argc == 2);
 (void)smb_logs_signature;
 (void)smb_upload_logs;
 snprintf(web_pass_file, sizeof web_pass_file, "%s/web-pass", argv[1]);

 /* 1. SMB photo extension & filename filtering */
 assert(smb_photo_ext_ok("wakacje.jpg"));
 assert(smb_photo_ext_ok("DSC_0001.JPEG"));
 assert(smb_photo_ext_ok("rodzina.PnG"));
 assert(smb_photo_ext_ok("frame.ppm"));
 assert(!smb_photo_ext_ok(""));
 assert(!smb_photo_ext_ok(".hidden.jpg"));
 assert(!smb_photo_ext_ok("../escape.jpg"));
 assert(!smb_photo_ext_ok("sub/pic.jpg"));
 assert(!smb_photo_ext_ok("sub\\pic.jpg"));
 assert(!smb_photo_ext_ok("readme.txt"));
 assert(!smb_photo_ext_ok("video.mp4"));

 /* 2. SMB photo UNC validation & error reporting */
 char chosen[128], status[256];
 int total = 99;
 char out_tmp[PATH_MAX];
 snprintf(out_tmp, sizeof out_tmp, "%s/out.jpg", argv[1]);
 assert(smb_fetch_photo(argv[1], "127.0.0.1", "not-a-unc", "user", "pass", 0, out_tmp, chosen, sizeof chosen, &total, status, sizeof status) == -1);
 assert(strstr(status, "nieprawidłowa ścieżka UNC") != NULL);
 assert(total == 0);
 assert(smb_fetch_photo(argv[1], "127.0.0.1", "\\\\pliki\\Zdjecia", "bad\nuser", "pass", 0, out_tmp, chosen, sizeof chosen, &total, status, sizeof status) == -1);
 assert(strstr(status, "nieprawidłowy użytkownik") != NULL);

 /* 3. Web password policy, salted SHA-256 storage (0600), verify + PIN fallback */
 assert(!web_pass_ok("123"));
 assert(!web_pass_ok("haslo\nline"));
 assert(web_pass_ok("MojeHaslo#2026"));
 assert(!web_pass_has());
 assert(web_pass_verify("12345678")); /* PIN works when no custom password set */
 assert(!web_pass_verify("wrongpin"));

 assert(web_pass_save("MojeHaslo#2026") == 0);
 assert(web_pass_has());
 struct stat st;
 assert(lstat(web_pass_file, &st) == 0 && (st.st_mode & 07777) == 0600);
 FILE *pf = fopen(web_pass_file, "r"); assert(pf);
 char rec[160] = ""; assert(fgets(rec, sizeof rec, pf) != NULL); fclose(pf);
 assert(strncmp(rec, "sha256$", 7) == 0);
 assert(strstr(rec, "MojeHaslo") == NULL); /* Never plaintext! */
 assert(web_pass_verify("MojeHaslo#2026"));
 assert(web_pass_verify("12345678")); /* Tablet PIN stays recovery login */
 assert(!web_pass_verify("MojeHaslo#2025"));
 assert(!web_pass_verify(""));

 assert(web_pass_remove() == 0);
 assert(!web_pass_has());
 assert(!web_pass_verify("MojeHaslo#2026"));
 assert(web_pass_verify("12345678"));

 /* 4. Session cookie validation */
 const char *good_req = "GET / HTTP/1.1\r\nHost: 192.168.1.50\r\nCookie: foo=1; pd10_session=0123456789abcdef0123456789abcdef0123456789abcdef; bar=2\r\n\r\n";
 const char *bad_req = "GET / HTTP/1.1\r\nCookie: pd10_session=0123456789abcdef0123456789abcdef0123456789abcde0\r\n\r\n";
 const char *spoof_req = "GET / HTTP/1.1\r\nCookie: not_pd10_session=0123456789abcdef0123456789abcdef0123456789abcdef\r\n\r\n";
 assert(cookie_session_ok(good_req) == 1);
 assert(cookie_session_ok(bad_req) == 0);
 assert(cookie_session_ok(spoof_req) == 0);
 assert(cookie_session_ok("GET / HTTP/1.1\r\n\r\n") == 0);

 /* 5. Login page rendering & HTML escaping */
 char html_path[PATH_MAX];
 snprintf(html_path, sizeof html_path, "%s/login.html", argv[1]);
 int lfd = open(html_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
 assert(lfd >= 0);
 web_login_page(lfd, 401, "Błędne <script>hasło</script>", 1);
 close(lfd);
 FILE *hf = fopen(html_path, "r"); assert(hf);
 char html[16384] = "";
 size_t hn = fread(html, 1, sizeof html - 1, hf); fclose(hf);
 assert(hn > 500);
 assert(strstr(html, "HTTP/1.1 401 Unauthorized") != NULL);
 assert(strstr(html, "action=/login") != NULL);
 assert(strstr(html, "type=password name=\"password\"") != NULL);
 assert(strstr(html, "&lt;script&gt;hasło&lt;/script&gt;") != NULL);
 assert(strstr(html, "<script>") == NULL);
 assert(strstr(html, "12345678") == NULL); /* Never leak PIN */

 /* 6. web_btn HTML helper */
 char btn_path[PATH_MAX];
 snprintf(btn_path, sizeof btn_path, "%s/btn.html", argv[1]);
 FILE *bf = fopen(btn_path, "w"); assert(bf);
 web_btn(bf, "save", "Zapisz", "btn btn-success");
 fclose(bf);
 bf = fopen(btn_path, "r"); assert(bf);
 char bhtml[256] = ""; assert(fgets(bhtml, sizeof bhtml, bf) != NULL); fclose(bf);
 assert(strstr(bhtml, "class=\"btn btn-success\" name=action value=\"save\"") != NULL);

 puts("PASS: web-ui login, salted SHA-256 password vault, session cookie, and SMB photo helpers");
 return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-web-vault-smb-') as td:
        t = pathlib.Path(td)
        src = t / 'test.c'
        exe = t / 'test'
        src.write_text(test_c)
        compilers = ('cc', 'clang', 'gcc')
        if os.environ.get('CC') == 'clang' and not shutil.which('gcc'):
            compilers = ('clang',)
        for cc in compilers:
            subprocess.run(
                [cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                 '-Wno-misleading-indentation', '-I', str(ROOT), str(src), '-o', str(exe)],
                check=True,
            )
            subprocess.run([str(exe), str(t)], check=True)


if __name__ == '__main__':
    main()
