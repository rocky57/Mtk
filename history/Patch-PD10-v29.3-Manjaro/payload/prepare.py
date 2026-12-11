#!/usr/bin/env python3
import hashlib,json,os,shutil,sys,tempfile
from pathlib import Path
payload=Path(__file__).resolve().parent
m=json.loads((payload/'manifest.json').read_text())
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def require(ok,msg):
 if not ok: raise SystemExit(msg)
def atomic(p,data):
 with tempfile.NamedTemporaryFile(dir=p.parent,prefix='.pd10-',delete=False) as t:
  t.write(data); n=t.name
 os.chmod(n,0o644);os.replace(n,p)
def validate_payload():
 for name,rec in m['files'].items(): require(sha(payload/name)==rec['new'],f'Bad payload: {name}')
 require(sha(payload/'init')==m['init_new'],'Bad init payload')
def apply(root):
 validate_payload()
 # Check all files before modifying any. Retry accepts only the exact old/new versions.
 require(sha(root/'init')==m['init_original'],'Original v29.2 init does not match')
 for name,rec in m['files'].items():
  require(sha(root/name)==rec['old'],f'Unexpected original source: {name}')
  require(sha(root/rec['path']) in (rec['old'],rec['new']),f'Unknown local kernel changes: {rec["path"]}')
 for name,rec in m['files'].items():
  dest=root/rec['path']
  if sha(dest)!=rec['new']:
   atomic(dest,(payload/name).read_bytes());print('PATCH:',rec['path'])
  else: print('Already patched:',rec['path'])
def rootfs(root):
 current=root/'rootfs.list'; backup=payload/'rootfs.original.list'
 if not backup.exists():
  old=current.read_text();require('file /init /work/init 0755 0 0' in old,'Unexpected rootfs init entry')
  require(old.count('file /lib/pd10/')==9,'Expected exactly nine staged modules');backup.write_text(old)
 old=backup.read_text(); new=old.replace('file /init /work/init 0755 0 0','file /init /work/patch-v29.3/init 0755 0 0')
 new=new.replace(' /work/ramdisk/',' /work/patch-v29.3/ramdisk/')
 # The old static BusyBox is reused at its original path.
 new=new.replace('file /bin/busybox /work/patch-v29.3/ramdisk/busybox','file /bin/busybox /work/ramdisk/busybox')
 require(current.read_text() in (old,new),'rootfs.list was changed outside this patch')
 for name in ['clk-mt6575-pd10','gpio-mt6575-pd10','i2c-mt6575-pd10','regulator-mt6329-pd10','pd10-msdc-pio','pd10-mt6575-display','pd10-mt6575-eint','pd10-gt827','pd10-mt6575-usb-phy']:
  require(new.count(f'file /lib/pd10/{name}.ko /work/patch-v29.3/ramdisk/{name}.ko 0644 0 0')==1,f'Invalid rootfs module entry: {name}')
 if current.read_text()!=new: atomic(current,new.encode())
 print('PASS: initramfs manifest updated, original retained')
if __name__=='__main__':
 validate_payload()
 if len(sys.argv)>1:
  {'apply':apply,'rootfs':rootfs}[sys.argv[1]](Path(sys.argv[2]))
 else: print('PASS: payload source SHA256')
