#!/usr/bin/env python3
import importlib.util
from pathlib import Path
from boot_format import parse,sha256,BASES
p=Path(__file__).parent
s=importlib.util.spec_from_file_location('pack',p/'pack-v22.py');m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
b=(p/'base-v05.img').read_bytes()
assert sha256(b)==BASES['v05']
_,_,_,_,k,r=parse(b)
# Known DTB offset in the supplied, verified v05; split and reassemble.
o=0x236060
z,dt=k[512:o],k[o:]
assert m.build(b,z,dt)==b
for base,zi,di in [(b[:100],z,dt),(b,b'bad',dt),(b,z,b'bad'),(b,z+bytes(0x600000),dt)]:
 try:m.build(base,zi,di)
 except ValueError:pass
 else:raise AssertionError('Malformed or oversized image accepted')
print('PASS: exact v05 image round trip, malformed input rejection, partition size gate')
