#!/usr/bin/env python3
import itertools,runpy,re
from pathlib import Path
p=Path(__file__).resolve().parent.parent
verify=runpy.run_path(str(p/'emmc/verify-mmc-dt.py'))['verify']
for a,b,c in itertools.product((0,1),repeat=3):
    dt='/ {\n mmc@c1220000 {\n'+(' yecon,msdc-dma;\n' if a else '')+(' yecon,emmc-wide;\n' if c else '')+' };\n mmc@c1240000 {\n'+(' yecon,msdc-dma;\n' if b else '')+' };\n};\n'
    verify(dt,a,b,c)
    for args in [(1-a,b,c),(a,1-b,c),(a,b,1-c)]:
        try: verify(dt,*args)
        except ValueError: pass
        else: raise AssertionError('wrong controller config accepted')
assert 'wmt_rev=0x8a11' in (p/'init').read_text()
assert 'pd10_wmt_rev != 0x8a11' in (p/'network/mt6620/port.py').read_text()
assert 'patch_rev=rev==0x8a11?0x8a10:rev' in (p/'radio/pd10-wmt.c').read_text()
print('PASS: all eight controller flag combinations, 24 mismatches rejected, E4 revision propagation')
