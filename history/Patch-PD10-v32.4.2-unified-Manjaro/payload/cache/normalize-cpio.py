#!/usr/bin/env python3
# Linux gen_init_cpio -t controls non-file dates only. Canonicalize newc
# timestamps, preserving modes, IDs, hardlinks, file data and padding.
from pathlib import Path
import sys

def normalize(data):
    out=bytearray(data); pos=0
    while pos < len(out):
        if out[pos:pos+6] not in (b'070701',b'070702') or pos+110>len(out):
            raise ValueError('invalid newc header')
        fields=[int(out[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
        size,namesize=fields[6],fields[11]
        if namesize<1 or pos+110+namesize>len(out):raise ValueError('invalid newc name')
        name=bytes(out[pos+110:pos+110+namesize]);
        if name[-1:]!=b'\0':raise ValueError('invalid newc name terminator')
        out[pos+46:pos+54]=b'00000000'
        pos=(pos+110+namesize+3)&~3
        pos=(pos+size+3)&~3
        if pos>len(out):raise ValueError('truncated newc data')
        if name==b'TRAILER!!!\0':
            if size or any(out[pos:]):raise ValueError('invalid newc trailer')
            return bytes(out)
    raise ValueError('missing newc trailer')

if __name__=='__main__':
    p=Path(sys.argv[1]);data=p.read_bytes();canonical=normalize(data)
    if canonical!=data:p.write_bytes(canonical)
