#!/usr/bin/env python3
"""Host regression tests for current/payload/nanonet/smb-upload.h.

Exercises RFC MD4/MD5/HMAC-MD5 vectors, UNC validation, RAM log signatures,
and real TCP SMB2 uploads (Guest, NTLMv2 valid/invalid auth, >32 KiB chunking,
secret/symlink exclusion, and unreachable server handling).
"""
import hashlib
import hmac
import os
from pathlib import Path
import shlex
import socket
import struct
import subprocess
import tempfile
import threading

P = Path(__file__).resolve().parent

HARNESS = r'''
#include "smb-upload.h"
#include <assert.h>

static void hex_of(const unsigned char *in, size_t n, char *out) {
 static const char d[] = "0123456789abcdef";
 for (size_t i = 0; i < n; i++) {
  out[2 * i] = d[in[i] >> 4];
  out[2 * i + 1] = d[in[i] & 15];
 }
 out[2 * n] = 0;
}

static int test_crypto_and_unc(void) {
 unsigned char out[16];
 char hx[33];

 /* RFC 1320 MD4 vectors */
 smb_md4((const unsigned char *)"", 0, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "31d6cfe0d16ae931b73c59d7e0c089c0"));
 smb_md4((const unsigned char *)"abc", 3, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "a448017aaf21d8525fc10ae87aa6729d"));
 smb_md4((const unsigned char *)"message digest", 14, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "d9130a8164549fe818874806e1c7014b"));

 /* RFC 1321 MD5 vectors */
 smb_md5_2((const unsigned char *)"", 0, NULL, 0, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "d41d8cd98f00b204e9800998ecf8427e"));
 smb_md5_2((const unsigned char *)"abc", 3, NULL, 0, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "900150983cd24fb0d6963f7d28e17f72"));

 /* RFC 2202 HMAC-MD5 vector #2: key="Jefe", data="what do ya want for nothing?" */
 smb_hmac_md5((const unsigned char *)"Jefe", 4,
              (const unsigned char *)"what do ya want for nothing?", 28, out);
 hex_of(out, 16, hx);
 assert(!strcmp(hx, "750c783e6ab0b503eaa86e310a5db738"));

 /* UNC parser tests */
 struct smb_target t;
 assert(smb_parse_unc(SMB_DEFAULT_SHARE, &t));
 assert(!strcmp(t.host, "pliki"));
 assert(!strcmp(t.port, "445"));
 assert(!strcmp(t.share, "Dane"));
 assert(!strcmp(t.subpath, "PD10\\Logs"));
 assert(!strcmp(t.canonical, "\\\\pliki\\Dane\\PD10\\Logs"));

 assert(smb_parse_unc("\\\\pliki.local\\Dane\\PD10\\Logs", &t));
 assert(!strcmp(t.host, "pliki.local"));

 assert(smb_parse_unc("//127.0.0.1:4445/Logs/PD10/Sub/", &t));
 assert(!strcmp(t.host, "127.0.0.1"));
 assert(!strcmp(t.port, "4445"));
 assert(!strcmp(t.share, "Logs"));
 assert(!strcmp(t.subpath, "PD10\\Sub"));
 assert(!strcmp(t.canonical, "\\\\127.0.0.1:4445\\Logs\\PD10\\Sub"));

 assert(smb_parse_unc("\\\\nas\\share", &t));
 assert(!strcmp(t.host, "nas") && !strcmp(t.share, "share") && t.subpath[0] == 0);

 /* Rejected UNC inputs */
 assert(!smb_parse_unc("", &t));
 assert(!smb_parse_unc("pliki.local\\Dane", &t));
 assert(!smb_parse_unc("\\\\pliki.local", &t));
 assert(!smb_parse_unc("\\\\pliki.local\\Dane\\..\\etc", &t));
 assert(!smb_parse_unc("\\\\pliki.local\\Dane\\.", &t));
 assert(!smb_parse_unc("\\\\pliki.local:0\\Dane", &t));
 assert(!smb_parse_unc("\\\\pliki.local:70000\\Dane", &t));
 assert(!smb_parse_unc("\\\\bad;host\\Dane", &t));
 assert(!smb_parse_unc("\\\\pliki.local\\bad\"share", &t));

 assert(smb_user_ok(""));
 assert(smb_user_ok("DOMAIN\\pd10-user"));
 assert(!smb_user_ok("bad\nuser"));
 assert(!smb_user_ok("bad\tuser"));
 return 0;
}

int main(int argc, char **argv) {
 if (argc == 2 && !strcmp(argv[1], "--unit")) {
  return test_crypto_and_unc();
 }
 if (argc == 3 && !strcmp(argv[1], "--cache-test")) {
  char ip[16] = "";
  assert(!smb_mdns_cache_load(argv[2], "pliki", ip));
  smb_mdns_cache_save(argv[2], "pliki", "192.168.1.50");
  assert(smb_mdns_cache_load(argv[2], "pliki", ip) && !strcmp(ip, "192.168.1.50"));
  assert(!smb_mdns_cache_load(argv[2], "other", ip));
  smb_mdns_cache_clear(argv[2]);
  assert(!smb_mdns_cache_load(argv[2], "pliki", ip));
  return 0;
 }
 if (argc == 3 && !strcmp(argv[1], "--sig")) {
  int count = 0;
  uint64_t sig = smb_logs_signature(argv[2], &count);
  printf("%llu %d\n", (unsigned long long)sig, count);
  return 0;
 }
 if (argc == 6 && !strcmp(argv[1], "--upload")) {
  char st[320] = "";
  int uploaded = 0;
  int rc = smb_upload_logs(argv[2], "127.0.0.1", argv[3], argv[4], argv[5], st, sizeof st, &uploaded);
  printf("RC=%d COUNT=%d STATUS=%s", rc, uploaded, st);
  return 0;
 }
 return 2;
}
'''


def md4_pure(data: bytes) -> bytes:
    """Pure-Python MD4 for NTLMv2 test verification (OpenSSL 3 disables MD4)."""
    def lrot(x, n):
        return ((x << n) | (x >> (32 - n))) & 0xffffffff

    orig_len = len(data)
    data += b'\x80'
    while len(data) % 64 != 56:
        data += b'\x00'
    data += struct.pack('<Q', orig_len * 8)
    a, b, c, d = 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476
    for i in range(0, len(data), 64):
        X = struct.unpack('<16I', data[i:i + 64])
        aa, bb, cc, dd = a, b, c, d
        for j in range(16):
            s = (3, 7, 11, 19)[j % 4]
            f = (b & c) | (~b & d)
            a = lrot((a + f + X[j]) & 0xffffffff, s)
            a, b, c, d = d, a, b, c
        order2 = (0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15)
        for j in range(16):
            s = (3, 5, 9, 13)[j % 4]
            g = (b & c) | (b & d) | (c & d)
            a = lrot((a + g + X[order2[j]] + 0x5a827999) & 0xffffffff, s)
            a, b, c, d = d, a, b, c
        order3 = (0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15)
        for j in range(16):
            s = (3, 9, 11, 15)[j % 4]
            h = b ^ c ^ d
            a = lrot((a + h + X[order3[j]] + 0x6ed9eba1) & 0xffffffff, s)
            a, b, c, d = d, a, b, c
        a = (a + aa) & 0xffffffff
        b = (b + bb) & 0xffffffff
        c = (c + cc) & 0xffffffff
        d = (d + dd) & 0xffffffff
    return struct.pack('<4I', a, b, c, d)


def verify_ntlmv2(type3: bytes, challenge: bytes, expected_user: str, expected_pass: str, expected_domain: str = '') -> bool:
    if len(type3) < 64 or not type3.startswith(b'NTLMSSP\x00'):
        return False
    if struct.unpack_from('<I', type3, 8)[0] != 3:
        return False
    nt_len, _, nt_off = struct.unpack_from('<HHI', type3, 20)
    dom_len, _, dom_off = struct.unpack_from('<HHI', type3, 28)
    usr_len, _, usr_off = struct.unpack_from('<HHI', type3, 36)
    if nt_len < 16 or nt_off + nt_len > len(type3):
        return False
    if dom_off + dom_len > len(type3) or usr_off + usr_len > len(type3):
        return False
    domain = type3[dom_off:dom_off + dom_len].decode('utf-16le')
    user = type3[usr_off:usr_off + usr_len].decode('utf-16le')
    if user != expected_user or domain != expected_domain:
        return False
    nt_resp = type3[nt_off:nt_off + nt_len]
    nt_proof = nt_resp[:16]
    blob = nt_resp[16:]
    nt_hash = md4_pure(expected_pass.encode('utf-16le'))
    user_dom = (user.upper() + domain).encode('utf-16le')
    v2_hash = hmac.new(nt_hash, user_dom, hashlib.md5).digest()
    expected_proof = hmac.new(v2_hash, challenge + blob, hashlib.md5).digest()
    return hmac.compare_digest(nt_proof, expected_proof)


class MockSMB2Server:
    """Minimal real TCP SMB2 server supporting Guest and verified NTLMv2 auth."""

    def __init__(self, expected_share: str, expected_user: str = '', expected_pass: str = '',
                 expected_domain: str = '', fail_write_status: int = 0,
                 session_flags: int = 0, fail_tree_status: int = 0):
        self.expected_share = expected_share
        self.expected_user = expected_user
        self.expected_pass = expected_pass
        self.expected_domain = expected_domain
        self.fail_write_status = fail_write_status
        self.session_flags = session_flags
        self.fail_tree_status = fail_tree_status
        self.challenge = b'\x11\x22\x33\x44\x55\x66\x77\x88'
        self.dirs = set()
        self.files = {}
        self.open_handles = {}
        self.next_fid = 1
        self.errors = []
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sock.bind(('127.0.0.1', 0))
        self.port = self._sock.getsockname()[1]
        self._sock.listen(4)
        self._sock.settimeout(0.5)
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def __enter__(self):
        self._thread.start()
        return self

    def __exit__(self, *_):
        self._stop.set()
        try:
            self._sock.close()
        except OSError:
            pass
        self._thread.join(timeout=3)

    def _recv_exact(self, conn: socket.socket, n: int) -> bytes:
        chunks = []
        got = 0
        while got < n:
            part = conn.recv(n - got)
            if not part:
                raise EOFError()
            chunks.append(part)
            got += len(part)
        return b''.join(chunks)

    def _send_smb2(self, conn: socket.socket, cmd: int, msg_id: int, status: int,
                   session_id: int, tree_id: int, body: bytes):
        hdr = bytearray(64)
        hdr[0:4] = b'\xfeSMB'
        struct.pack_into('<H', hdr, 4, 64)
        struct.pack_into('<I', hdr, 8, status)
        struct.pack_into('<H', hdr, 12, cmd)
        struct.pack_into('<H', hdr, 14, 1)  # Credits granted
        struct.pack_into('<I', hdr, 16, 1)  # SMB2_FLAGS_SERVER_TO_REDIR
        struct.pack_into('<Q', hdr, 24, msg_id)
        struct.pack_into('<I', hdr, 36, tree_id)
        struct.pack_into('<Q', hdr, 40, session_id)
        pdu = bytes(hdr) + body
        nb = bytes([0, (len(pdu) >> 16) & 0xff, (len(pdu) >> 8) & 0xff, len(pdu) & 0xff])
        conn.sendall(nb + pdu)

    def _build_ntlm_type2(self) -> bytes:
        # TargetInfo AV_PAIRs: MsvAvNbComputerName("PLIKI") + MsvAvEOL
        name_u16 = 'PLIKI'.encode('utf-16le')
        tinfo = struct.pack('<HH', 1, len(name_u16)) + name_u16 + struct.pack('<HH', 0, 0)
        msg = bytearray(56)
        msg[0:8] = b'NTLMSSP\x00'
        struct.pack_into('<I', msg, 8, 2)
        struct.pack_into('<I', msg, 20, 0x00028201)
        msg[24:32] = self.challenge
        struct.pack_into('<HHI', msg, 40, len(tinfo), len(tinfo), 56)
        return bytes(msg) + tinfo

    def _serve(self):
        while not self._stop.is_set():
            try:
                conn, _ = self._sock.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            with conn:
                conn.settimeout(5.0)
                try:
                    self._handle_conn(conn)
                except EOFError:
                    pass
                except Exception as exc:
                    self.errors.append(repr(exc))

    def _handle_conn(self, conn: socket.socket):
        session_id = 0x100000001
        tree_id = 0x2001
        stage = 0
        while True:
            nb = self._recv_exact(conn, 4)
            length = (nb[1] << 16) | (nb[2] << 8) | nb[3]
            pdu = self._recv_exact(conn, length)
            assert pdu[0:4] == b'\xfeSMB'
            cmd = struct.unpack_from('<H', pdu, 12)[0]
            msg_id = struct.unpack_from('<Q', pdu, 24)[0]
            body = pdu[64:]

            if cmd == 0x0000:  # NEGOTIATE
                resp = bytearray(65)
                struct.pack_into('<H', resp, 0, 65)
                struct.pack_into('<H', resp, 4, 0x0210)  # SMB 2.1
                struct.pack_into('<I', resp, 28, 65536)  # MaxTransactSize
                struct.pack_into('<I', resp, 32, 65536)  # MaxReadSize
                struct.pack_into('<I', resp, 36, 32768)  # MaxWriteSize (forces chunking!)
                self._send_smb2(conn, cmd, msg_id, 0, 0, 0, bytes(resp))
            elif cmd == 0x0001:  # SESSION_SETUP
                sec_off = struct.unpack_from('<H', body, 12)[0]
                sec_len = struct.unpack_from('<H', body, 14)[0]
                sec = pdu[sec_off:sec_off + sec_len]
                idx = sec.find(b'NTLMSSP\x00')
                if idx < 0:
                    self._send_smb2(conn, cmd, msg_id, 0xC000006D, session_id, 0, struct.pack('<HHHH', 9, 0, 0, 0))
                    return
                ntlm = sec[idx:]
                mtype = struct.unpack_from('<I', ntlm, 8)[0]
                if mtype == 1 and stage == 0:
                    stage = 1
                    t2 = self._build_ntlm_type2()
                    resp = bytearray(8 + len(t2))
                    struct.pack_into('<H', resp, 0, 9)
                    struct.pack_into('<H', resp, 4, 64 + 8)
                    struct.pack_into('<H', resp, 6, len(t2))
                    resp[8:] = t2
                    self._send_smb2(conn, cmd, msg_id, 0xC0000016, session_id, 0, bytes(resp))
                elif mtype == 3 and stage == 1:
                    if not self.expected_user:
                        ok = True
                    else:
                        ok = verify_ntlmv2(ntlm, self.challenge, self.expected_user, self.expected_pass, self.expected_domain)
                    if ok:
                        stage = 2
                        resp = struct.pack('<HHHH', 9, self.session_flags, 0, 0)
                        self._send_smb2(conn, cmd, msg_id, 0, session_id, 0, resp)
                    else:
                        resp = struct.pack('<HHHH', 9, 0, 0, 0)
                        self._send_smb2(conn, cmd, msg_id, 0xC000006D, session_id, 0, resp)
                        return
                else:
                    self._send_smb2(conn, cmd, msg_id, 0xC000006D, session_id, 0, struct.pack('<HHHH', 9, 0, 0, 0))
                    return
            elif cmd == 0x0003:  # TREE_CONNECT
                if self.fail_tree_status:
                    self._send_smb2(conn, cmd, msg_id, self.fail_tree_status, session_id, 0, struct.pack('<HHI', 9, 0, 0))
                    return
                poff = struct.unpack_from('<H', body, 4)[0]
                plen = struct.unpack_from('<H', body, 6)[0]
                share_path = pdu[poff:poff + plen].decode('utf-16le')
                if not share_path.endswith('\\' + self.expected_share):
                    self._send_smb2(conn, cmd, msg_id, 0xC00000CC, session_id, 0, struct.pack('<HHI', 9, 0, 0))
                    return
                resp = struct.pack('<HBBIII', 16, 1, 0, 0, 0, 0x001f01ff)
                self._send_smb2(conn, cmd, msg_id, 0, session_id, tree_id, resp)
            elif cmd == 0x0005:  # CREATE
                opts = struct.unpack_from('<I', body, 40)[0]
                noff = struct.unpack_from('<H', body, 44)[0]
                nlen = struct.unpack_from('<H', body, 46)[0]
                name = pdu[noff:noff + nlen].decode('utf-16le')
                is_dir = bool(opts & 0x00000001)
                if is_dir:
                    if name in self.dirs:
                        self._send_smb2(conn, cmd, msg_id, 0xC0000035, session_id, tree_id, struct.pack('<HHI', 9, 0, 0))
                        continue
                    self.dirs.add(name)
                else:
                    self.files[name] = bytearray()
                fid = struct.pack('<QQ', self.next_fid, 0xabcd)
                self.next_fid += 1
                self.open_handles[fid] = (name, is_dir)
                resp = bytearray(89)
                struct.pack_into('<H', resp, 0, 89)
                resp[64:80] = fid
                self._send_smb2(conn, cmd, msg_id, 0, session_id, tree_id, bytes(resp))
            elif cmd == 0x0008:  # READ (never valid for upload; real servers deny on write-only handle)
                self.errors.append('Client sent SMB2 READ (0x0008) instead of SMB2 WRITE (0x0009)')
                self._send_smb2(conn, cmd, msg_id, 0xC0000022, session_id, tree_id, struct.pack('<HHI', 9, 0, 0))
            elif cmd == 0x0009:  # WRITE (MS-SMB2 2.2.21 / 2.2.22)
                if self.fail_write_status:
                    self._send_smb2(conn, cmd, msg_id, self.fail_write_status, session_id, tree_id, struct.pack('<HHI', 9, 0, 0))
                    continue
                doff = struct.unpack_from('<H', body, 2)[0]
                dlen = struct.unpack_from('<I', body, 4)[0]
                offset = struct.unpack_from('<Q', body, 8)[0]
                fid = body[16:32]
                name, is_dir = self.open_handles[fid]
                assert not is_dir
                chunk = pdu[doff:doff + dlen]
                buf = self.files[name]
                if len(buf) < offset + len(chunk):
                    buf.extend(b'\x00' * (offset + len(chunk) - len(buf)))
                buf[offset:offset + len(chunk)] = chunk
                resp = struct.pack('<HHIIHH', 17, 0, len(chunk), 0, 0, 0)
                self._send_smb2(conn, cmd, msg_id, 0, session_id, tree_id, resp)
            elif cmd == 0x0006:  # CLOSE
                fid = body[8:24]
                self.open_handles.pop(fid, None)
                resp = bytearray(60)
                struct.pack_into('<H', resp, 0, 60)
                self._send_smb2(conn, cmd, msg_id, 0, session_id, tree_id, bytes(resp))
            elif cmd in (0x0004, 0x0002):  # TREE_DISCONNECT / LOGOFF
                self._send_smb2(conn, cmd, msg_id, 0, session_id, tree_id, struct.pack('<HH', 4, 0))
                if cmd == 0x0002:
                    return
            else:
                raise AssertionError(f'Unexpected SMB2 command {cmd:#x}')


def main():
    cc = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    with tempfile.TemporaryDirectory(prefix='pd10-smb-test-') as td:
        root = Path(td)
        src = root / 'smb-test.c'
        exe = root / 'smb-test'
        src.write_text(HARNESS, encoding='utf-8')
        subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-I', str(P), str(src), '-o', str(exe)], check=True, timeout=60)

        # 1. Crypto RFC vectors + UNC parser + mDNS cache
        subprocess.run([str(exe), '--unit'], check=True, timeout=10)
        subprocess.run([str(exe), '--cache-test', str(root)], check=True, timeout=10)

        # 2. Prepare synthetic /run/pd10 with whitelisted logs, large log (>64 KiB),
        #    secrets that MUST be excluded, and a symlink that MUST be ignored.
        run_dir = root / 'run'
        run_dir.mkdir()
        (run_dir / 'boot-id.txt').write_text('a1b2c3d4\n', encoding='utf-8')
        large_klog = ('[    1.234567] pd10 kernel log line 0123456789abcdef\n' * 1500).encode('ascii')
        assert len(large_klog) > 70000
        (run_dir / 'kernel-boot.log').write_bytes(large_klog)
        (run_dir / 'pstore-previous.txt').write_text('=== prev oops ===\npanic trace\n', encoding='utf-8')
        (run_dir / 'power.txt').write_text('VBAT=4120 mV CHG=1\n', encoding='utf-8')
        (run_dir / 'audio-test.txt').write_text('PCM_OK\n', encoding='utf-8')
        # Empty 0-byte RAM log MUST be skipped (never creates empty files on share)
        (run_dir / 'module-load.txt').write_bytes(b'')
        # Forbidden secret files & symlink
        (run_dir / 'nano-home.conf').write_text('ics=https://calendar.google.com/secret\n', encoding='utf-8')
        (run_dir / 'pd10-smb-secret').write_text('pass=TOPSECRET\n', encoding='utf-8')
        (run_dir / 'spotify-token').write_text('access=SECRET_TOKEN\n', encoding='utf-8')
        outside = root / 'outside.txt'
        outside.write_text('DO_NOT_EXFILTRATE\n', encoding='utf-8')
        (run_dir / 'sgx-probe.txt').symlink_to(outside)

        stage6 = run_dir / 'sgx-stage6.txt'
        stage6.write_bytes(b'BUILD_TAG=b150-test\nSTAGE6_RUN=STARTED\n')
        pending = subprocess.run([str(exe), '--sig', str(run_dir)], check=True,
                                 capture_output=True, text=True).stdout.strip()
        assert pending.endswith(' 4'), pending
        report = stage6.read_bytes() + b'STAGE6_EXIT=1\n' + b'Stage 6 trace\n' * 5200 + b'STAGE6_REPORT=COMPLETE\n'
        stage6.with_suffix('.tmp').write_bytes(report)
        stage6.with_suffix('.tmp').replace(stage6)

        sig1 = subprocess.run([str(exe), '--sig', str(run_dir)], check=True, capture_output=True, text=True).stdout.strip()
        assert sig1.endswith(' 5'), f'Expected 5 whitelisted regular logs, got: {sig1}'

        mfv_report = b'MFV_REPORT=1\nFW_RESULT=PASS ID=5\nDBK_SUBMITTED=0\n'
        (run_dir / 'mfv-vdec.txt').write_bytes(mfv_report)
        sig_mfv = subprocess.run([str(exe), '--sig', str(run_dir)], check=True,
                                 capture_output=True, text=True).stdout.strip()
        assert sig_mfv.endswith(' 6'), sig_mfv

        # 3. Guest upload test (with multi-chunk >32 KiB kernel-boot.log)
        with MockSMB2Server('Dane') as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, '', ''],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert not srv.errors, f'Server errors: {srv.errors}'
            assert out.startswith('RC=0 COUNT=6 STATUS=SMB LOGS OK: 6 files ->'), out
            assert 'PD10' in srv.dirs and 'PD10\\Logs' in srv.dirs and 'PD10\\Logs\\boot-a1b2c3d4' in srv.dirs
            prefix = 'PD10\\Logs\\boot-a1b2c3d4\\'
            assert set(srv.files.keys()) == {
                prefix + 'kernel-boot.log',
                prefix + 'pstore-previous.txt',
                prefix + 'power.txt',
                prefix + 'audio-test.txt',
                prefix + 'sgx-stage6.txt',
                prefix + 'mfv-vdec.txt',
            }, f'Unexpected uploaded files: {set(srv.files.keys())}'
            assert bytes(srv.files[prefix + 'mfv-vdec.txt']) == mfv_report
            assert bytes(srv.files[prefix + 'sgx-stage6.txt']) == report
            assert bytes(srv.files[prefix + 'kernel-boot.log']) == large_klog
            assert bytes(srv.files[prefix + 'power.txt']) == b'VBAT=4120 mV CHG=1\n'

        (run_dir / 'mfv-vdec.txt').unlink()

        success = b'BUILD_TAG=b156-test\nSTAGE6_SUMMARY CLEAR_OK=1 TRIANGLES_OK=4/4 TILE=PASS\nSTAGE6_RENDER_TEST=PASS\nSTAGE6_EXIT=0\nSTAGE6_REPORT=COMPLETE\n'
        stage6.with_suffix('.tmp').write_bytes(success)
        stage6.with_suffix('.tmp').replace(stage6)

        # 4. NTLMv2 authenticated upload (valid credentials)
        secret_pw = 'P@ssw0rd!PD10#2026'
        with MockSMB2Server('Dane', expected_user='pd10logger', expected_pass=secret_pw) as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, 'pd10logger', secret_pw],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert not srv.errors, f'Server errors: {srv.errors}'
            assert out.startswith('RC=0 COUNT=5 STATUS=SMB LOGS OK: 5 files ->'), out
            assert bytes(srv.files[prefix + 'sgx-stage6.txt']) == success
            assert secret_pw not in out, 'Password leaked into status!'
            assert bytes(srv.files['PD10\\Logs\\boot-a1b2c3d4\\audio-test.txt']) == b'PCM_OK\n'

        # 4b. NTLMv2 authenticated upload with DOMAIN\user syntax
        with MockSMB2Server('Dane', expected_user='pd10logger', expected_pass=secret_pw, expected_domain='WORKGROUP') as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, 'WORKGROUP\\pd10logger', secret_pw],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert not srv.errors, f'Server errors: {srv.errors}'
            assert out.startswith('RC=0 COUNT=5 STATUS=SMB LOGS OK: 5 files ->'), out
            assert secret_pw not in out

        # 5. NTLMv2 invalid password must fail cleanly with NTSTATUS and without leaking password
        with MockSMB2Server('Dane', expected_user='pd10logger', expected_pass=secret_pw) as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, 'pd10logger', 'WrongPass999'],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert out.startswith('RC=-1 COUNT=0 STATUS=SMB LOGS ERROR: SMB auth failed'), out
            assert 'st=c000006d' in out, out
            assert 'WrongPass999' not in out and secret_pw not in out
            assert not srv.files

        # 6. Signature must change when logs grow
        with (run_dir / 'kernel-boot.log').open('ab') as fh:
            fh.write(b'[   10.000000] new runtime line\n')
        sig2 = subprocess.run([str(exe), '--sig', str(run_dir)], check=True, capture_output=True, text=True).stdout.strip()
        assert sig2 != sig1, f'Signature did not change: {sig1} == {sig2}'

        # Appending after the cap must update the signature and the uploaded tail.
        home = run_dir / 'home.txt'
        original = b'old startup\n' * 7000
        newest = b'[mesa-gl] primary-pa-summary pass=2 checked=2 total=2 confirmed=1\n'
        home.write_bytes(original)
        sig_home = subprocess.check_output([str(exe), '--sig', str(run_dir)])
        with home.open('ab') as log:
            log.write(newest)
        assert subprocess.check_output([str(exe), '--sig', str(run_dir)]) != sig_home
        with MockSMB2Server('Dane') as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            result = subprocess.run([str(exe), '--upload', str(run_dir), unc, '', ''],
                                    check=True, capture_output=True, text=True, timeout=15)
            assert result.stdout.startswith('RC=0 ') and not srv.errors, result.stdout
            assert bytes(srv.files[prefix + 'home.txt']) == (original + newest)[-65536:]
        home.unlink()

        # 7. Closed port must return RETRY cleanly
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.bind(('127.0.0.1', 0))
        closed_port = s.getsockname()[1]
        s.close()
        res = subprocess.run([str(exe), '--upload', str(run_dir), f'\\\\127.0.0.1:{closed_port}\\Dane\\Logs', '', ''],
                             check=True, capture_output=True, text=True, timeout=15)
        assert 'RC=-1 COUNT=0 STATUS=SMB LOGS RETRY: cannot connect' in res.stdout, res.stdout

        # Reconnect after the closed port and verify both outcomes and updates.
        (run_dir / 'sgx-probe.txt').unlink()  # replace the symlink fixture
        names = ['sgx-' + n + '.txt' for n in
                 ('probe','stage6','stage7','stage8','stage9','kms','display','queue','ta','mte','nano-home','shaders','recovery','performance','memory','summary')]
        previous = None
        for state in ('FAIL', 'PASS'):
            for name in names:
                dest = run_dir / name
                dest.with_suffix('.tmp').write_text(f'BUILD_TAG=b158-test\n{name}={state}\n')
                dest.with_suffix('.tmp').replace(dest)
            signature = subprocess.check_output([str(exe), '--sig', str(run_dir)])
            assert signature != previous
            previous = signature
            with MockSMB2Server('Dane') as srv:
                unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
                subprocess.run([str(exe), '--upload', str(run_dir), unc, '', ''],
                               check=True, capture_output=True, timeout=15)
                for name in names:
                    assert bytes(srv.files[prefix+name]) == (run_dir/name).read_bytes()

        # 8. Unresolvable host reports mDNS/DNS lookup failed clearly
        res = subprocess.run([str(exe), '--upload', str(run_dir), '\\\\nonexistent-pd10-host.invalid\\Dane\\Logs', '', ''],
                             check=True, capture_output=True, text=True, timeout=15)
        assert 'RC=-1 COUNT=0 STATUS=SMB LOGS RETRY: mDNS/DNS lookup failed' in res.stdout, res.stdout

        # 9. WRITE failure NTSTATUS must be preserved across cleanup smb2_close()
        with MockSMB2Server('Dane', fail_write_status=0xC0000022) as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, '', ''],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert 'RC=-1 COUNT=0 STATUS=SMB LOGS RETRY: write ' in out, out
            assert 'op=write st=c0000022' in out, out

        # 10. TREE_CONNECT 0xC0000022 reports dialect/sec_mode/session_flags/user without leaking secrets
        with MockSMB2Server('Dane', session_flags=0x0001, fail_tree_status=0xC0000022) as srv:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            res = subprocess.run([str(exe), '--upload', str(run_dir), unc, '', ''],
                                 check=True, capture_output=True, text=True, timeout=15)
            out = res.stdout.strip()
            assert 'SMB LOGS ERROR: share unavailable' in out, out
            assert 'st=c0000022 dial=0210 sec=00 sf=0001 user=0' in out, out

    print('PASS: SMB2 uploader (MD4/MD5/HMAC-MD5, UNC, Guest, NTLMv2, chunking, secret/symlink filter)')


if __name__ == '__main__':
    main()
