#!/usr/bin/env python3
# Verify actual kernel build archive against the staged ELF modules, not just filenames.
import hashlib,lzma,sys
from pathlib import Path
root,staged,init=map(Path,sys.argv[1:])
files=list(root.glob('initramfs_data.cpio*'))
def entries(data):
 pos=0
 while data[pos:pos+6] in (b'070701',b'070702'):
  vals=[int(data[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
  size,namesize=vals[6],vals[11]; pos+=110
  name=data[pos:pos+namesize-1].decode();pos=(pos+namesize+3)&~3
  if name=='TRAILER!!!':return
  yield name.lstrip('/'),data[pos:pos+size];pos=(pos+size+3)&~3
for f in files:
 data=f.read_bytes()
 if data.startswith(b'\xfd7zXZ\x00'):data=lzma.decompress(data)
 if not data.startswith(b'070701'):continue
 a=dict(entries(data)); mods=list(staged.glob('*.ko'))
 assert len(mods)==9, 'nine modules required'
 for p in mods: assert a.get('lib/pd10/'+p.name)==p.read_bytes(), 'missing or stale '+p.name
 assert a['init']==init.read_bytes(), 'stale PID1'
 assert b'PD10-v30.11' in a['init']
 assert a['bin/nano-home']==(staged/'nano-home').read_bytes(), 'missing or stale native renderer'
 print('PASS: exact nine ARM modules and v30.11 PID1 and native renderer in actual initramfs',f);break
else:raise SystemExit('Cannot verify actual initramfs archive; no image published')
