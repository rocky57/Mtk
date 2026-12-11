#!/usr/bin/env python3
import hashlib,json,os,sys,tempfile
from pathlib import Path
P=Path(__file__).resolve().parent
M=json.loads((P/'manifest.json').read_text())
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def need(ok,msg):
 if not ok: raise SystemExit(msg)
def atomic(p,data):
 with tempfile.NamedTemporaryFile(dir=p.parent,prefix='.pd10-',delete=False) as t:
  t.write(data); n=t.name
 os.chmod(n,0o644);os.replace(n,p)
def apply(root,base):
 need(sha(root/f'patch-{base}/init')==M['prev_init'][base],f'Expected exact {base} PID1')
 linux=root/'linux'
 for rel,rec in M['files'].items():
  p=linux/rel; actual=sha(p) if p.is_file() else None
  allowed=[rec['previous'][base]]
  if rec['new']: allowed.append(sha(P/rec['new']))
  need(actual in allowed,'Unexpected kernel tree file: '+rel)
  need(p.parent.is_dir(),'Missing directory: '+str(p.parent))
 dtmk=linux/'arch/arm/boot/dts/Makefile';text=dtmk.read_text();line='dtb-$(CONFIG_MACH_MT6577) += pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb'
 need('pd10-display.dtb' in text and line in text,'Original DT build targets absent')
 for rel,rec in M['files'].items():
  if rec['new']:
   data=(P/rec['new']).read_bytes();p=linux/rel
   if p.read_bytes()!=data:atomic(p,data);print('PATCH',rel)
 print(f'PASS: exact {base} sources; incremental USB link and retained RTC, battery, SD; display/graphics unchanged')
def rootfs(root,base):
 old=(root/'patch-v29.3/rootfs.original.list').read_text()
 need(old.count('file /lib/pd10/')==9,'Expected exactly nine original platform modules')
 need(old.count('file /init /work/init 0755 0 0')==1,'Unexpected original init manifest')
 def generate(ver):
  new=old.replace('file /init /work/init 0755 0 0',f'file /init /work/patch-{ver}/init 0755 0 0')
  new=new.replace(' /work/ramdisk/',f' /work/patch-{ver}/ramdisk/').replace(f'file /bin/busybox /work/patch-{ver}/ramdisk/busybox','file /bin/busybox /work/ramdisk/busybox')
  return new+f'file /bin/nano-home /work/patch-{ver}/ramdisk/nano-home 0755 0 0\n'
 f=root/'rootfs.list';new=generate('v30.9');need(f.read_text() in (generate(base),new),'Unexpected initramfs manifest; not overwriting')
 if f.read_text()!=new:atomic(f,new.encode())
 print('PASS: incremental initramfs manifest')
if __name__=='__main__':
 if len(sys.argv)!=4 or sys.argv[3] not in M['prev_init']:raise SystemExit('prepare.py apply|rootfs WORK v30.6|v30.7|v30.8')
 {'apply':apply,'rootfs':rootfs}[sys.argv[1]](Path(sys.argv[2]),sys.argv[3])
