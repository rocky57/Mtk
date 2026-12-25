#!/usr/bin/env python3
"""Host regression test for SMB2 LAN Delta-OTA, eMMC slot persistence, and publish-smb-ota.py."""
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import shlex
import socket
import struct
import subprocess
import sys
import tempfile
import threading

P = Path(__file__).resolve().parent
REPO = P.parents[2]

HARNESS = r'''
#define _GNU_SOURCE
#define NANO_OTA_NO_TLS 1
#include "smb-upload.h"
#include "ota-github.h"
#include <assert.h>

int main(int argc, char **argv) {
 (void)smb_user_ok; (void)smb_logs_signature; (void)smb_upload_logs;
 (void)ota_github_run; (void)ota_flash_recovery;
 char st[256] = "";
 if (argc == 7 && !strcmp(argv[1], "--smb-ota")) {
  /* --smb-ota <run_dir> <sys_root> <persist_root> <unc> <apply> */
  int rc = ota_smb_run(argv[2], argv[3], argv[4], "127.0.0.1",
                       argv[5], "", "", atoi(argv[6]), 1, st, sizeof st);
  fputs(st, stdout);
  return rc == 0 ? 0 : 1;
 }
 if (argc == 7 && !strcmp(argv[1], "--smb-recovery")) {
  /* --smb-recovery <run_dir> <unc> <dev> <layout> <unlock> */
  int rc = ota_smb_flash_recovery(argv[2], "127.0.0.1", argv[3], "", "",
                                  argv[4], argv[5], argv[6], st, sizeof st);
  fputs(st, stdout);
  return rc == 0 ? 0 : 1;
 }
 return 2;
}
'''


def recv_exact(conn: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise EOFError()
        buf.extend(chunk)
    return bytes(buf)


def smb2_reply(cmd: int, msg_id: int, status: int, body: bytes,
               sess_id: int = 1, tree_id: int = 1) -> bytes:
    hdr = bytearray(64)
    hdr[0:4] = b'\xfeSMB'
    struct.pack_into('<HHIHHIIQIIQ16s', hdr, 4,
                     64, 1, status, cmd, 16, 1, 0, msg_id, 0, tree_id, sess_id, b'\x00' * 16)
    pkt = bytes(hdr) + body
    return struct.pack('>I', len(pkt)) + pkt


class MiniSMB2ReadServer:
    def __init__(self, root: Path) -> None:
        self.root = root
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(('127.0.0.1', 0))
        self.sock.listen(8)
        self.port = self.sock.getsockname()[1]
        self.stop_evt = threading.Event()
        self.thread = threading.Thread(target=self._serve, daemon=True)
        self.thread.start()

    def _serve(self) -> None:
        self.sock.settimeout(0.2)
        while not self.stop_evt.is_set():
            try:
                conn, _ = self.sock.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            threading.Thread(target=self._handle, args=(conn,), daemon=True).start()

    def _handle(self, conn: socket.socket) -> None:
        handles: dict[bytes, bytes] = {}
        next_fid = 1
        try:
            conn.settimeout(5.0)
            while True:
                nb = recv_exact(conn, 4)
                plen = ((nb[1] << 16) | (nb[2] << 8) | nb[3])
                pkt = recv_exact(conn, plen)
                cmd = struct.unpack_from('<H', pkt, 12)[0]
                msg_id = struct.unpack_from('<Q', pkt, 24)[0]
                if cmd == 0:  # NEGOTIATE
                    body = bytearray(65)
                    struct.pack_into('<HHH', body, 0, 65, 1, 0x0210)
                    struct.pack_into('<III', body, 28, 65536, 65536, 65536)
                    conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd == 1:  # SESSION_SETUP
                    body = bytearray(9)
                    struct.pack_into('<HHHH', body, 0, 9, 1, 72, 0)
                    conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd == 3:  # TREE_CONNECT
                    body = bytearray(16)
                    struct.pack_into('<H', body, 0, 16)
                    conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd == 5:  # CREATE
                    name_off, name_len = struct.unpack_from('<HH', pkt, 64 + 44)
                    rel = pkt[name_off:name_off + name_len].decode('utf-16-le', errors='replace')
                    parts = [p for p in rel.split('\\') if p]
                    fpath = self.root.joinpath(*parts)
                    if not fpath.is_file():
                        conn.sendall(smb2_reply(cmd, msg_id, 0xC0000034, struct.pack('<H6x', 9)))
                    else:
                        data = fpath.read_bytes()
                        fid = struct.pack('<QQ', next_fid, next_fid)
                        next_fid += 1
                        handles[fid] = data
                        body = bytearray(89)
                        struct.pack_into('<H', body, 0, 89)
                        struct.pack_into('<Q', body, 48, len(data))
                        body[64:80] = fid
                        conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd == 8:  # READ
                    length = struct.unpack_from('<I', pkt, 64 + 4)[0]
                    offset = struct.unpack_from('<Q', pkt, 64 + 8)[0]
                    fid = pkt[64 + 16:64 + 32]
                    data = handles.get(fid, b'')
                    if offset >= len(data):
                        conn.sendall(smb2_reply(cmd, msg_id, 0xC0000011, struct.pack('<H6x', 9)))
                    else:
                        chunk = data[offset:offset + length]
                        body = bytearray(16 + len(chunk))
                        struct.pack_into('<HBBII', body, 0, 17, 64 + 16, 0, len(chunk), 0)
                        body[16:] = chunk
                        conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd == 6:  # CLOSE
                    fid = pkt[64 + 8:64 + 24]
                    handles.pop(fid, None)
                    body = bytearray(60)
                    struct.pack_into('<H', body, 0, 60)
                    conn.sendall(smb2_reply(cmd, msg_id, 0, bytes(body)))
                elif cmd in (2, 4):  # LOGOFF / TREE_DISCONNECT
                    conn.sendall(smb2_reply(cmd, msg_id, 0, struct.pack('<HH', 4, 0)))
                else:
                    conn.sendall(smb2_reply(cmd, msg_id, 0xC0000002, struct.pack('<H6x', 9)))
        except (EOFError, OSError):
            pass
        finally:
            conn.close()

    def close(self) -> None:
        self.stop_evt.set()
        self.sock.close()
        self.thread.join(timeout=2.0)


def make_recovery_img(tag: bytes) -> bytes:
    pg = 2048
    kbody = b'\x00' * 36 + b'\x18\x28\x6f\x01' + tag.ljust(100, b'K')
    km = b'\x88\x16\x88\x58' + struct.pack('<I', len(kbody)) + b'KERNEL\x00'.ljust(504, b'\x00') + kbody
    rbody = tag.ljust(256, b'R')
    rm = b'\x88\x16\x88\x58' + struct.pack('<I', len(rbody)) + b'RECOVERY\x00'.ljust(504, b'\x00') + rbody
    hdr = bytearray(pg)
    hdr[0:8] = b'ANDROID!'
    struct.pack_into('<IIIIIIIIII', hdr, 8,
                     len(km), 0x10008000, len(rm), 0x11000000, 0, 0x10f00000,
                     0x10000100, pg, 0, 0)
    hdr[576:596] = hashlib.sha1(tag).digest()
    kpad = ((len(km) + pg - 1) // pg) * pg
    rpad = ((len(rm) + pg - 1) // pg) * pg
    return bytes(hdr) + km.ljust(kpad, b'\x00') + rm.ljust(rpad, b'\x00')


def main() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src = tmp / 'smb_ota_test.c'
        exe = tmp / 'smb_ota_test'
        src.write_text(HARNESS, encoding='utf-8')
        subprocess.run(
            [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
             '-I', str(P), str(src), '-o', str(exe)],
            check=True,
        )

        # Build test artifacts and publish via tools/publish-smb-ota.py.
        art = tmp / 'artifacts'
        art.mkdir()
        home_elf = b'\x7fELF' + b'HOME_SMB_DELTA__' * 1200  # >16 KiB multi-chunk read
        mesa_elf = b'\x7fELF' + b'SGX_DRI_MESA_SO_' * 1500  # >24 KiB multi-chunk read
        (art / 'nano-home').write_bytes(home_elf)
        (art / 'sgx_dri.so').write_bytes(mesa_elf)
        rec_old = make_recovery_img(b'OLD_REC_V1')
        rec_new = make_recovery_img(b'NEW_REC_V2')
        (art / 'recovery.img').write_bytes(rec_new)

        share_root = tmp / 'smb_share'
        ota_sub = share_root / 'PD10' / 'OTA'
        subprocess.run([
            sys.executable, str(REPO / 'tools/publish-smb-ota.py'),
            '--dest', str(ota_sub),
            '--build', 'b900-smbtest',
            '--runtime', 'v32.6',
            '--kernel', os.uname().release,
            '--file', str(art / 'nano-home'),
            '--file', str(art / 'sgx_dri.so'),
            '--recovery', str(art / 'recovery.img'),
        ], check=True)

        # Negative test: publish-smb-ota.py must reject non-whitelisted files.
        evil = art / 'evil.bin'
        evil.write_bytes(b'\x7fELF1234')
        bad = subprocess.run([
            sys.executable, str(REPO / 'tools/publish-smb-ota.py'),
            '--dest', str(ota_sub), '--build', 'b1', '--file', str(evil),
        ], capture_output=True)
        assert bad.returncode != 0

        srv = MiniSMB2ReadServer(share_root)
        try:
            unc = f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\OTA'
            run_dir = tmp / 'run'
            sys_root = tmp / 'sys'
            persist = tmp / 'persist'
            run_dir.mkdir()
            sys_root.mkdir()
            persist.mkdir()

            # 1. SMB check sees both nano-home and sgx_dri.so (+recovery.img)
            r = subprocess.run([str(exe), '--smb-ota', str(run_dir), str(sys_root), str(persist), unc, '0'],
                               capture_output=True, text=True, check=True)
            assert 'OTA AVAILABLE: b900-smbtest' in r.stdout, r.stdout
            assert 'sgx_dri.so' in r.stdout and '+recovery.img' in r.stdout, r.stdout

            # 2. SMB apply stages into RAM /run/pd10/ota + persists into eMMC slot-a with pending rollback marker
            r = subprocess.run([str(exe), '--smb-ota', str(run_dir), str(sys_root), str(persist), unc, '1'],
                               capture_output=True, text=True, check=True)
            assert 'OTA OK: b900-smbtest' in r.stdout and 'emmc=slot' in r.stdout and 'mesa=updated' in r.stdout, r.stdout
            assert (run_dir / 'ota' / 'nano-home').read_bytes() == home_elf
            assert (run_dir / 'ota' / 'lib' / 'sgx_dri.so').read_bytes() == mesa_elf
            assert os.readlink(persist / 'active') == 'slot-a'
            assert (persist / 'slot-a' / 'nano-home').read_bytes() == home_elf
            assert (persist / 'slot-a' / 'lib' / 'sgx_dri.so').read_bytes() == mesa_elf
            assert (persist / 'pending').is_file()
            assert (persist / 'tries').read_text().strip() == '0'

            # 3. Second update flips slot-a -> slot-b and records prev -> slot-a
            home_v2 = b'\x7fELF' + b'HOME_SMB_V2_____' * 1200
            (art / 'nano-home').write_bytes(home_v2)
            subprocess.run([
                sys.executable, str(REPO / 'tools/publish-smb-ota.py'),
                '--dest', str(ota_sub), '--build', 'b901-slotb',
                '--kernel', os.uname().release,
                '--file', str(art / 'nano-home'),
            ], check=True)
            r = subprocess.run([str(exe), '--smb-ota', str(run_dir), str(sys_root), str(persist), unc, '1'],
                               capture_output=True, text=True, check=True)
            assert 'OTA OK: b901-slotb' in r.stdout and 'emmc=slot' in r.stdout, r.stdout
            assert os.readlink(persist / 'active') == 'slot-b'
            assert os.readlink(persist / 'prev') == 'slot-a'
            # Cumulative copy preserves sgx_dri.so in slot-b
            assert (persist / 'slot-b' / 'lib' / 'sgx_dri.so').read_bytes() == mesa_elf

            # 4. SMB Recovery flash writes to simulated eMMC with EXT_CSD layout + unlock + readback SHA-256
            subprocess.run([
                sys.executable, str(REPO / 'tools/publish-smb-ota.py'),
                '--dest', str(ota_sub), '--build', 'b902-rec',
                '--recovery', str(art / 'recovery.img'),
            ], check=True)
            mbr_lba = 2048
            rec_off = (mbr_lba + 28416) * 512
            emmc_img = tmp / 'emmc.bin'
            with emmc_img.open('wb') as f:
                f.truncate(rec_off + len(rec_new) + 4096)
                f.seek(rec_off)
                f.write(rec_old)
            layout = tmp / 'emmc_layout'
            layout.write_text(
                f'valid=1 raw_sectors=7634944 boot_bytes=1048576 rpmb_bytes=131072 '
                f'gp0_mult=0 gp1_mult=0 gp2_mult=0 gp3_mult=0 mbr_lba={mbr_lba} user_partition=0 generation=1\n',
                encoding='utf-8',
            )
            unlock = tmp / 'unlock'
            unlock.write_text('LOCK\n', encoding='utf-8')
            r = subprocess.run([
                str(exe), '--smb-recovery', str(run_dir), unc,
                str(emmc_img), str(layout), str(unlock),
            ], capture_output=True, text=True, check=True)
            assert 'OTA RECOVERY OK: b902-rec' in r.stdout, r.stdout
            assert unlock.read_text().strip() == 'LOCK'
            with emmc_img.open('rb') as f:
                f.seek(rec_off)
                assert f.read(len(rec_new)) == rec_new

            # 5. Tampered file over SMB must fail SHA-256 verification
            (art / 'nano-home').write_bytes(b'\x7fELF' + b'HOME_SMB_V3_____' * 1200)
            subprocess.run([
                sys.executable, str(REPO / 'tools/publish-smb-ota.py'),
                '--dest', str(ota_sub), '--build', 'b903-tamper',
                '--kernel', os.uname().release,
                '--file', str(art / 'nano-home'),
            ], check=True)
            (ota_sub / 'nano-home').write_bytes(b'\x7fELF' + b'TAMPERED________' * 1200)
            bad_ota = subprocess.run([
                str(exe), '--smb-ota', str(run_dir), str(sys_root), str(persist), unc, '1',
            ], capture_output=True, text=True)
            assert bad_ota.returncode != 0 and 'SHA256 mismatch' in bad_ota.stdout, bad_ota.stdout
        finally:
            srv.close()

    print('PASS: SMB2 READ, publish-smb-ota.py, Mesa .so Delta-OTA, eMMC A/B slots, and SMB Recovery flash verified')


if __name__ == '__main__':
    main()
