#!/usr/bin/env python3
import lzma,sys
from pathlib import Path
work=Path(sys.argv[1]);p=work/'patch-v30.11-fullport1';base=work/'patch-v30.11/ramdisk'
def entries(data):
 pos=0
 while data[pos:pos+6] in (b'070701',b'070702'):
  vals=[int(data[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
  size,namesize=vals[6],vals[11];pos+=110
  name=data[pos:pos+namesize-1].decode();pos=(pos+namesize+3)&~3
  if name=='TRAILER!!!':return
  yield name.lstrip('/'),data[pos:pos+size];pos=(pos+size+3)&~3
for f in (work/'linux/usr').glob('initramfs_data.cpio*'):
 data=f.read_bytes()
 if data.startswith(b'\xfd7zXZ\x00'):data=lzma.decompress(data)
 if not data.startswith(b'070701'):continue
 a=dict(entries(data)); mods=list(base.glob('*.ko'));assert len(mods)==9
 for mod in mods:
  src=p/'module'/mod.name if mod.name=='clk-mt6575-pd10.ko' else mod
  assert a.get('lib/pd10/'+mod.name)==src.read_bytes(),mod.name
 for n in ('pd10-extra-mmc','pd10-camera-id'):
  assert a['lib/pd10/'+n+'.ko']==(p/'module'/ (n+'.ko')).read_bytes()
 assert a['init']==(p/'init').read_bytes() and a['bin/nano-home']==(base/'nano-home').read_bytes()
 print('PASS: exact 11 modules, fullport1 PID1, preserved Nano renderer in actual initramfs');break
else:raise SystemExit('Cannot verify built initramfs')
