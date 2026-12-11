#!/usr/bin/env python3
import argparse,hashlib,struct
from pathlib import Path
from boot_format import parse,BASES,require,sha256

def align(b,n): return b+b'\0'*(-len(b)%n)
def build(base,z,dtb):
 require(sha256(base)==BASES['v05'],'unexpected v05 base SHA256')
 pg,_,_,_,k,r=parse(base)
 require(z[36:40]==bytes.fromhex('18286f01'),'not ARM zImage')
 require(dtb[:4]==bytes.fromhex('d00dfeed'),'not DTB')
 require(struct.unpack_from('>I',dtb,4)[0]==len(dtb),'DTB length mismatch')
 require(len(z)%4==0,'unaligned zImage')
 payload=z+dtb
 kh=bytearray(k[:512]);struct.pack_into('<I',kh,4,len(payload))
 k=bytes(kh)+payload
 hdr=bytearray(base[:pg]);struct.pack_into('<I',hdr,8,len(k))
 hdr[576:596]=hashlib.sha1(k+struct.pack('<I',len(k))+r+struct.pack('<I',len(r))+struct.pack('<I',0)).digest()
 out=bytes(hdr)+align(k,pg)+align(r,pg)
 require(len(out)<=0x600000,'recovery partition 6 MiB overflow')
 _,_,_,_,kk,rr=parse(out)
 require(kk[512:]==payload and rr==r,'payload verification failed')
 return out

def main():
 p=argparse.ArgumentParser();p.add_argument('base',type=Path);p.add_argument('zimage',type=Path);p.add_argument('dtb',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
 out=build(a.base.read_bytes(),a.zimage.read_bytes(),a.dtb.read_bytes())
 with a.output.open('xb') as f:f.write(out)
 print('PASS: MTK KERNEL/RECOVERY headers, Android SHA1, DTB, 6 MiB bound, known v05 header')
 print(sha256(out),a.output.name)
if __name__=='__main__':main()
