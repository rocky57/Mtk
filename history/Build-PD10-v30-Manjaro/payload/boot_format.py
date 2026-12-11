#!/usr/bin/env python3
"""Reproducible, offline PD10 boot probes. Does not flash or access a device."""
import argparse
import hashlib
import struct
from pathlib import Path

BASES = {
    'v05': '024b36ceebb9281a0d6c52a251216192818246e934f53698d306dfd0bfcf2b95',
    'debug': '6afcb9593556d2e2279d2a303f21323dda915bc20f06d467b8b078368fb19cdf',
}
# Compiled with clang --target=armv7a-linux-gnueabi; ARM-state LE.
# mov r3, #0xc0000000; movw r4, #0x1209; str r4,[r3,#0x14]; dsb sy; b .
RESET = struct.pack('<5I', 0xe3a03103, 0xe3014209, 0xe5834014, 0xf57ff04f, 0xeafffffe)
NOP_NEW = struct.pack('<I', 0xe320f000)
NOP_OLD = struct.pack('<I', 0xe1a00000)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def parse(b):
    require(b[:8] == b'ANDROID!', 'Bad Android boot magic')
    ks, ka, rs, ra, ss, sa, ta, pg, dt, unused = struct.unpack_from('<10I', b, 8)
    require((ka, ra, sa, ta, pg, ss, dt, unused) == (0x10008000, 0x11000000, 0x10f00000, 0x10000100, 2048, 0, 0, 0), 'Unexpected boot layout')
    rp = pg + ((ks + pg - 1) // pg) * pg
    require(len(b) == rp + ((rs + pg - 1) // pg) * pg, 'Unexpected image size')
    k = b[pg:pg+ks]
    r = b[rp:rp+rs]
    for payload, name in [(k, b'KERNEL'), (r, b'RECOVERY')]:
        require(payload[:4] == b'\x88\x16\x88\x58', 'Bad MTK magic')
        require(struct.unpack_from('<I', payload, 4)[0] == len(payload)-512, 'Bad MTK payload size')
        require(payload[8:40].split(b'\0')[0] == name, 'Unexpected MTK name')
    require(k[512+36:512+40] == b'\x18\x28\x6f\x01', 'Bad ARM zImage magic')
    check = hashlib.sha1(k+struct.pack('<I',ks)+r+struct.pack('<I',rs)+struct.pack('<I',ss)).digest()
    require(b[576:596] == check, 'Bad Android boot SHA1')
    return pg, ks, rp, rs, k, r


def branch(source, target):
    delta = target - (source+8)
    require(delta % 4 == 0 and -(1<<25) <= delta < (1<<25), 'Invalid ARM branch')
    return struct.pack('<I', 0xea000000 | ((delta // 4) & 0xffffff))


def patch(base, edits):
    pg, ks, rp, rs, k, r = parse(base)
    off = pg + 512
    out = bytearray(base)
    allowed = set(range(576,596))
    for location, old, new in edits:
        require(len(old)==len(new), 'Length-changing edit')
        require(base[off+location:off+location+len(old)]==old, f'Unexpected instruction(s) at zImage {location:#x}')
        out[off+location:off+location+len(new)] = new
        allowed.update(range(off+location,off+location+len(new)))
    newk = out[pg:pg+ks]
    out[576:596] = hashlib.sha1(newk+struct.pack('<I',ks)+r+struct.pack('<I',rs)+struct.pack('<I',0)).digest()
    out = bytes(out)
    npg, nks, nrp, nrs, nk, nr = parse(out)
    require((npg,nks,nrp,nrs)==(pg,ks,rp,rs),'Layout changed')
    require(nr==r and len(out)==len(base), 'Ramdisk or image length changed')
    require(all(i in allowed for i,(a,b) in enumerate(zip(base,out)) if a!=b),'Unintended binary change')
    return out


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('v05',type=Path)
    ap.add_argument('debug',type=Path)
    ap.add_argument('--out',type=Path,default=Path('PD10-v06-out'))
    a=ap.parse_args()
    v05, debug = a.v05.read_bytes(), a.debug.read_bytes()
    require(sha256(v05)==BASES['v05'],'Unexpected v05 input SHA256')
    require(sha256(debug)==BASES['debug'],'Unexpected v04-debug input SHA256')
    # 0x94c..0x95f is five NOPs in padding between the literal pool
    # (last word at 0x948) and the exception vector table at 0x960.
    cave = (0x94c, NOP_NEW*5, RESET)
    # Entry: preserve eight legacy NOPs and the zImage magic/size words.
    # The branch at 0x20 originally targets the initial code at 0x3c.
    entry = patch(v05, [(0x20,branch(0x20,0x3c),branch(0x20,0x94c)),cave])
    # The handoff at 0x980 runs after XZ decompression and cache shutdown.
    # The reset routine lies in the same relocated region as this handoff.
    handoff = patch(v05, [(0x980,struct.pack('<I',0xe3a00000),branch(0x980,0x94c)),cave])
    # Control: known working old kernel, use the same reset instructions in
    # the initial NOP area. Does not boot the original kernel in this test.
    control = patch(debug,[(0,NOP_OLD*5,RESET)])
    a.out.mkdir(parents=True,exist_ok=True)
    for name, data in [
        ('recovery-pd10-nano-v06a-entry-reset.img',entry),
        ('recovery-pd10-nano-v06b-after-decompress-reset.img',handoff),
        ('recovery-pd10-nano-v06c-v04-control-reset.img',control),
    ]:
        target=a.out/name
        require(not target.exists(),f'Output already exists: {target}')
        target.write_bytes(data)
        print(f'{sha256(data)}  {name}')
    print('PASS: input hashes, MTK headers, boot SHA1, fixed offsets, exact edit allowlists, ramdisk and length preservation.')

if __name__=='__main__':
    main()
