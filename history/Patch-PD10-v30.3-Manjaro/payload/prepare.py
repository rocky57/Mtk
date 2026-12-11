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
def apply(root):
 need(sha(root/'patch-v29.3/init')==M['prev_init'],'Expected exact v29.3 PID1')
 linux=root/'linux'
 for rel,rec in M['files'].items():
  p=linux/rel; actual=sha(p) if p.is_file() else None
  allowed=[rec['previous']]
  if rec['new']: allowed.append(sha(P/rec['new']))
  need(actual in allowed,'Unexpected kernel tree file: '+rel)
  need(p.parent.is_dir(),'Missing directory: '+str(p.parent))
 dtmk=linux/'arch/arm/boot/dts/Makefile'; text=dtmk.read_text();line='dtb-$(CONFIG_MACH_MT6577) += pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb'
 need('pd10-display.dtb' in text,'Original DT build targets absent')
 for rel,rec in M['files'].items():
  if rec['new']:
   data=(P/rec['new']).read_bytes();p=linux/rel
   if not p.exists() or p.read_bytes()!=data:atomic(p,data);print('PATCH',rel)
 if line not in text:atomic(dtmk,(text+'\n# PD10 incremental HOME/SGX targets\n'+line+'\n').encode())
 print('PASS: expected v29.3 sources, SD recovery, pinmux and graphics overlay updated')
def rootfs(root):
 old=(root/'patch-v29.3/rootfs.original.list').read_text()
 need(old.count('file /lib/pd10/')==9,'Expected exactly nine original platform modules')
 need(old.count('file /init /work/init 0755 0 0')==1,'Unexpected original init manifest')
 def generate(ver):
  new=old.replace('file /init /work/init 0755 0 0',f'file /init /work/patch-{ver}/init 0755 0 0')
  new=new.replace(' /work/ramdisk/',f' /work/patch-{ver}/ramdisk/').replace(f'file /bin/busybox /work/patch-{ver}/ramdisk/busybox','file /bin/busybox /work/ramdisk/busybox')
  return new
 previous=generate('v29.3');home_old=generate('v30.2')+'file /bin/nano-home /work/patch-v30.2/ramdisk/nano-home 0755 0 0\n';new=generate('v30.3')+'file /bin/nano-home /work/patch-v30.3/ramdisk/nano-home 0755 0 0\n'
 f=root/'rootfs.list';need(f.read_text() in (previous,home_old,new),'Unexpected initramfs manifest; not overwriting')
 if f.read_text()!=new:atomic(f,new.encode())
 print('PASS: incremental initramfs manifest')
if __name__=='__main__':
 if len(sys.argv)!=3:raise SystemExit('prepare.py apply|rootfs WORK')
 {'apply':apply,'rootfs':rootfs}[sys.argv[1]](Path(sys.argv[2]))
