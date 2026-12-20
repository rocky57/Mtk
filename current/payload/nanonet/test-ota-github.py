#!/usr/bin/env python3
"""Host regression tests for current/payload/nanonet/ota-github.h."""
from __future__ import annotations
import hashlib
import http.server
import os
from pathlib import Path
import platform
import shlex
import socketserver
import subprocess
import tempfile
import threading

P = Path(__file__).resolve().parent

HARNESS = r'''
#define _GNU_SOURCE
#define NANO_OTA_NO_TLS 1
#include "ota-github.h"
#include <assert.h>

static void test_sha256_and_parsers(void) {
 struct ota_sha256_ctx c;
 char hex[65];
 ota_sha256_init(&c);
 ota_sha256_final(&c, hex);
 assert(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

 ota_sha256_init(&c);
 ota_sha256_update(&c, "abc", 3);
 ota_sha256_final(&c, hex);
 assert(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

 struct ota_url u;
 assert(ota_parse_url("https://github.com/rocky57/Mtk/releases/download/pd10-ota-latest/pd10-ota-manifest.txt", &u, 0) == 0);
 assert(u.is_https == 1 && !strcmp(u.host, "github.com") && !strcmp(u.port, "443"));
 assert(ota_parse_url("https://release-assets.githubusercontent.com/file.bin", &u, 0) == 0);
 assert(ota_parse_url("https://objects.githubusercontent.com/file.bin", &u, 0) == 0);
 assert(ota_parse_url("http://github.com/rocky57/Mtk/file", &u, 0) != 0);
 assert(ota_parse_url("https://evil.example/file", &u, 0) != 0);
 assert(ota_parse_url("https://127.0.0.1/file", &u, 0) != 0);
 assert(ota_parse_url("https://github.com:8443/file", &u, 0) != 0);
 assert(ota_parse_url("https://github.com/rocky57/../evil", &u, 0) != 0);
 assert(ota_parse_url("https://user@github.com/file", &u, 0) != 0);

 struct ota_manifest m;
 const char *good =
  "PD10OTA 1\n"
  "BUILD=b42-1234567\n"
  "RUNTIME=v32.21\n"
  "KERNEL=5.19.17\n"
  "FILE pd10-sgx-probe.ko 128 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n";
 assert(ota_parse_manifest(good, strlen(good), &m) == 0);
 assert(m.count == 1 && !strcmp(m.build, "b42-1234567") && m.files[0].size == 128);

 const char *bad_name =
  "PD10OTA 1\nBUILD=b1\nRUNTIME=v32.21\nKERNEL=5.19\n"
  "FILE ../evil 10 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n";
 assert(ota_parse_manifest(bad_name, strlen(bad_name), &m) != 0);

 const char *bad_size =
  "PD10OTA 1\nBUILD=b1\nRUNTIME=v32.21\nKERNEL=5.19\n"
  "FILE pd10-sgx-probe.ko 9999999 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n";
 assert(ota_parse_manifest(bad_size, strlen(bad_size), &m) != 0);

 const char *bad_sha =
  "PD10OTA 1\nBUILD=b1\nRUNTIME=v32.21\nKERNEL=5.19\n"
  "FILE pd10-sgx-probe.ko 128 ZZZ0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n";
 assert(ota_parse_manifest(bad_sha, strlen(bad_sha), &m) != 0);
}

int main(int argc, char **argv) {
 test_sha256_and_parsers();
 if (argc == 1) return 0;
 assert(argc == 5);
 const char *run_dir = argv[1];
 const char *sys_root = argv[2];
 const char *base_url = argv[3];
 int apply = atoi(argv[4]);
 char st[256] = "";
 int rc = ota_github_run(run_dir, sys_root, base_url, apply, 1, 1, st, sizeof st);
 fputs(st, stdout);
 return rc == 0 ? 0 : 1;
}
'''


def main() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src = tmp / 'ota_test.c'
        exe = tmp / 'ota_test'
        src.write_text(HARNESS, encoding='utf-8')
        subprocess.run(
            [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
             '-I', str(P), str(src), '-o', str(exe)],
            check=True,
        )
        # Unit tests for SHA-256, URL whitelist, and manifest parser.
        subprocess.run([str(exe)], check=True)

        # Build realistic ELF fixtures.
        ko_data = b'\x7fELF' + b'KO_STAGE4E_DATA_' * 32
        home_data = b'\x7fELF' + b'NANO_HOME_DATA__' * 64
        bad_elf = b'NOT_AN_ELF_FILE_' * 16
        cur_kernel = platform.release()

        routes: dict[str, tuple[int, dict[str, str], bytes, bool]] = {}

        def make_manifest(build: str, kernel: str, items: list[tuple[str, bytes, str | None]]) -> bytes:
            lines = ['PD10OTA 1', f'BUILD={build}', 'RUNTIME=v32.21', f'KERNEL={kernel}']
            for name, payload, sha_override in items:
                digest = sha_override or hashlib.sha256(payload).hexdigest()
                lines.append(f'FILE {name} {len(payload)} {digest}')
            return ('\n'.join(lines) + '\n').encode('ascii')

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'

            def log_message(self, fmt, *args):
                pass

            def do_GET(self):
                entry = routes.get(self.path)
                if entry is None:
                    self.send_response(404)
                    self.send_header('Content-Length', '9')
                    self.send_header('Connection', 'close')
                    self.end_headers()
                    self.wfile.write(b'not found')
                    return
                code, hdrs, body, chunked = entry
                self.send_response(code)
                for k, v in hdrs.items():
                    self.send_header(k, v)
                if chunked:
                    self.send_header('Transfer-Encoding', 'chunked')
                    self.send_header('Connection', 'close')
                    self.end_headers()
                    step = 137
                    for i in range(0, len(body), step):
                        chunk = body[i:i + step]
                        self.wfile.write(f'{len(chunk):x}\r\n'.encode('ascii') + chunk + b'\r\n')
                    self.wfile.write(b'0\r\n\r\n')
                else:
                    self.send_header('Content-Length', str(len(body)))
                    self.send_header('Connection', 'close')
                    self.end_headers()
                    self.wfile.write(body)

        server = socketserver.TCPServer(('127.0.0.1', 0), Handler)
        port = server.server_address[1]
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            base = f'http://127.0.0.1:{port}/rel'
            run_dir = tmp / 'run'
            sys_root = tmp / 'sys'
            (run_dir).mkdir()
            (sys_root / 'bin').mkdir(parents=True)
            (sys_root / 'lib/pd10').mkdir(parents=True)

            # 1. Happy path with 302 redirect and chunked body.
            manifest = make_manifest('b101-abcdef0', cur_kernel, [
                ('pd10-sgx-probe.ko', ko_data, None),
                ('nano-home', home_data, None),
            ])
            routes['/rel/pd10-ota-manifest.txt'] = (302, {'Location': f'http://127.0.0.1:{port}/cdn/manifest.txt'}, b'', False)
            routes['/cdn/manifest.txt'] = (200, {}, manifest, False)
            routes['/rel/pd10-sgx-probe.ko'] = (302, {'Location': f'http://127.0.0.1:{port}/cdn/probe.ko'}, b'', False)
            routes['/cdn/probe.ko'] = (200, {}, ko_data, True)
            routes['/rel/nano-home'] = (200, {}, home_data, False)

            chk = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '0'], capture_output=True, text=True, check=True)
            assert 'OTA AVAILABLE: b101-abcdef0 (v32.21) 2/2' in chk.stdout and 'kernel=OK' in chk.stdout, chk.stdout

            app = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '1'], capture_output=True, text=True, check=True)
            assert 'OTA OK: b101-abcdef0 (v32.21) applied=2/2' in app.stdout and 'home=restarting' in app.stdout, app.stdout
            assert (run_dir / 'ota/pd10-sgx-probe.ko').read_bytes() == ko_data
            assert (run_dir / 'ota/nano-home').read_bytes() == home_data
            assert (run_dir / 'ota/pd10-sgx-probe.ko').stat().st_mode & 0o777 == 0o644
            assert (run_dir / 'ota/nano-home').stat().st_mode & 0o777 == 0o755
            assert (run_dir / 'ota/restart-home').is_file()

            # 2. Idempotent re-check and re-apply: already up to date.
            chk2 = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '0'], capture_output=True, text=True, check=True)
            assert 'OTA UP TO DATE: b101-abcdef0' in chk2.stdout, chk2.stdout

            # 3. Negative: SHA-256 mismatch rejects and preserves staged file.
            routes['/cdn/manifest.txt'] = (200, {}, make_manifest('b102-badsha1', cur_kernel, [
                ('nano-home', home_data + b'X', '0' * 64),
            ]), False)
            routes['/rel/nano-home'] = (200, {}, home_data + b'X', False)
            bad = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '1'], capture_output=True, text=True)
            assert bad.returncode != 0 and 'SHA256 mismatch' in bad.stdout, bad.stdout
            assert (run_dir / 'ota/nano-home').read_bytes() == home_data

            # 4. Negative: non-ELF binary rejected even with matching SHA-256.
            routes['/cdn/manifest.txt'] = (200, {}, make_manifest('b103-notelf1', cur_kernel, [
                ('nano-home', bad_elf, None),
            ]), False)
            routes['/rel/nano-home'] = (200, {}, bad_elf, False)
            notelf = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '1'], capture_output=True, text=True)
            assert notelf.returncode != 0 and 'invalid ELF' in notelf.stdout, notelf.stdout
            assert (run_dir / 'ota/nano-home').read_bytes() == home_data

            # 5. Negative: redirect to untrusted external host blocked.
            routes['/rel/pd10-ota-manifest.txt'] = (302, {'Location': 'https://evil.example/manifest.txt'}, b'', False)
            redir = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '0'], capture_output=True, text=True)
            assert redir.returncode != 0 and 'blocked URL/host' in redir.stdout, redir.stdout

            # 6. Negative: kernel mismatch skips .ko safely.
            routes['/rel/pd10-ota-manifest.txt'] = (200, {}, make_manifest('b104-badkern', '9.99.99-other', [
                ('pd10-sgx-probe.ko', ko_data + b'Z', None),
            ]), False)
            km = subprocess.run([str(exe), str(run_dir), str(sys_root), base, '1'], capture_output=True, text=True)
            assert km.returncode != 0 and 'kernel mismatch' in km.stdout, km.stdout
            assert (run_dir / 'ota/pd10-sgx-probe.ko').read_bytes() == ko_data

            # 7. Negative: symlink at run_dir/ota refused.
            run_sym = tmp / 'run_sym'
            run_sym.mkdir()
            (run_sym / 'ota').symlink_to(tmp)
            routes['/rel/pd10-ota-manifest.txt'] = (200, {}, make_manifest('b105-sym', cur_kernel, [
                ('nano-home', home_data, None),
            ]), False)
            routes['/rel/nano-home'] = (200, {}, home_data, False)
            sym = subprocess.run([str(exe), str(run_sym), str(sys_root), base, '1'], capture_output=True, text=True)
            assert sym.returncode != 0 and 'cannot prepare ota dir' in sym.stdout, sym.stdout
        finally:
            server.shutdown()
            server.server_close()

    print('PASS: GitHub Hot-OTA SHA-256, redirect whitelist, ELF/kernel guards and RAM-only staging')


if __name__ == '__main__':
    main()
