#!/usr/bin/env python3
import lzma,sys
from pathlib import Path
from prepare import names,replace,extra
w=Path(sys.argv[1]);p=w/'patch-v30.19-unified';base=w/'patch-v30.11/ramdisk'
def entries(data):
 pos=0
 while data[pos:pos+6] in (b'070701',b'070702'):
  vals=[int(data[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
  size,namesize=vals[6],vals[11];pos+=110
  name=data[pos:pos+namesize-1].decode();pos=(pos+namesize+3)&~3
  if name=='TRAILER!!!':return
  yield name.lstrip('/'),data[pos:pos+size];pos=(pos+size+3)&~3
for f in (w/'linux/usr').glob('initramfs_data.cpio*'):
 data=f.read_bytes()
 if data.startswith(b'\xfd7zXZ\x00'):data=lzma.decompress(data)
 if not data.startswith(b'070701'):continue
 a=dict(entries(data))
 for n in names+extra:
  src=(p/'module' if n in replace or n in extra else base)/(n+'.ko')
  assert a.get('lib/pd10/'+n+'.ko')==src.read_bytes(),n
 assert a['init']==(p/'init').read_bytes() and a['bin/nano-home']==(p/'nano-home').read_bytes()
 assert a['bin/pd10-usb-storage.sh']==(p/'usb-storage.sh').read_bytes()
 assert a['bin/pd10-media-worker.sh']==(p/'media-worker.sh').read_bytes()
 assert a['bin/pd10-media']==(p/'pd10-media').read_bytes()
 print('PASS: composite USB worker, exact 14 modules, unified PID1 and updated ARM renderer in actual initramfs');break
else:raise SystemExit('Cannot verify built initramfs')
