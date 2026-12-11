#!/usr/bin/env python3
"""Use the original verified PD10 packer, then convert MTK ramdisk name for BOOTIMG."""
import hashlib, importlib.util, struct, sys
from pathlib import Path

def load_packer(base):
    root=base.resolve().parent;sys.path.insert(0,str(root))
    spec=importlib.util.spec_from_file_location('pd10_legacy_packer',root/'pack-v22.py')
    mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
    return mod

def rename_ramdisk(data,old,new):
    b=bytearray(data)
    if b[:8]!=b'ANDROID!':raise ValueError('bad Android magic')
    ks,_,rs,_,ss,_,_,pg,dt,unused=struct.unpack_from('<10I',b,8)
    if pg!=2048 or ss or dt or unused or len(b)>0x600000:raise ValueError('unexpected boot layout')
    rp=pg+((ks+pg-1)//pg)*pg
    if len(b)!=rp+((rs+pg-1)//pg)*pg or rs<512 or ks<512:raise ValueError('bad boot length')
    k=bytes(b[pg:pg+ks]);r=bytes(b[rp:rp+rs]);size=lambda n:struct.pack('<I',n)
    if k[:4]!=bytes.fromhex('88168858') or r[:4]!=bytes.fromhex('88168858') or k[8:40].split(b'\0')[0]!=b'KERNEL' or r[8:40].split(b'\0')[0]!=old:raise ValueError('bad MTK payload names')
    if struct.unpack_from('<I',k,4)[0]!=ks-512 or struct.unpack_from('<I',r,4)[0]!=rs-512:raise ValueError('bad MTK payload length')
    if b[576:596]!=hashlib.sha1(k+size(ks)+r+size(rs)+size(ss)).digest():raise ValueError('bad input Android SHA1')
    b[rp+8:rp+40]=new.ljust(32,b'\0')
    b[576:596]=hashlib.sha1(k+size(ks)+b[rp:rp+rs]+size(rs)+size(ss)).digest()
    return bytes(b)

def build(base,z,dtb):
    legacy=load_packer(base)
    recovery=legacy.build(base.read_bytes(),z,dtb)
    normal=rename_ramdisk(recovery,b'RECOVERY',b'ROOTFS')
    if rename_ramdisk(normal,b'ROOTFS',b'RECOVERY')!=recovery:raise ValueError('normal boot conversion roundtrip changed payload')
    legacy.parse(recovery)
    return normal

if __name__=='__main__':
    base,z,dtb,out=map(Path,sys.argv[1:]);data=build(base,z.read_bytes(),dtb.read_bytes())
    with out.open('xb') as f:f.write(data)
    print('PASS: original PD10 legacy layout, MTK KERNEL/ROOTFS for normal BOOTIMG, Android SHA1, exact kernel and ramdisk data, 6 MiB bound')
    print(hashlib.sha256(data).hexdigest(),out.name)
