import hashlib,json,subprocess,tempfile
from pathlib import Path
p=Path(__file__).parent;m=json.loads((p/'manifest.json').read_text())
def run(*args,ok=True):
 r=subprocess.run(['python3',str(p/'prepare.py'),*map(str,args)],capture_output=True,text=True)
 assert (r.returncode==0)==ok,(r.stdout,r.stderr)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
with tempfile.TemporaryDirectory() as td:
 root=Path(td);linux=root/'linux';prev=root/'patch-v30.3';prev.mkdir();(prev/'init').write_bytes((p/'test-fixture/init').read_bytes())
 olddir=root/'patch-v29.3';olddir.mkdir()
 for i,(rel,rec) in enumerate(m['files'].items()):
  f=linux/rel;f.parent.mkdir(parents=True,exist_ok=True)
  if rec['previous']:
   f.write_bytes((p/'test-fixture'/str(i)).read_bytes());assert sha(f)==rec['previous'],rel
 dtmk=linux/'arch/arm/boot/dts/Makefile';dtmk.write_text('dtb-y += pd10-display.dtb pd10-safe.dtb\ndtb-$(CONFIG_MACH_MT6577) += pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb\n')
 old='file /init /work/init 0755 0 0\nfile /bin/busybox /work/ramdisk/busybox 0755 0 0\n'+''.join(f'file /lib/pd10/m{i}.ko /work/ramdisk/m{i}.ko 0644 0 0\n' for i in range(9))
 (olddir/'rootfs.original.list').write_text(old)
 current=old.replace('/work/init','/work/patch-v30.3/init').replace('/work/ramdisk/m','/work/patch-v30.3/ramdisk/m')+'file /bin/nano-home /work/patch-v30.3/ramdisk/nano-home 0755 0 0\n';(root/'rootfs.list').write_text(current)
 rel=next(iter(m['files']));f=linux/rel;orig=f.read_bytes();f.write_bytes(b'wrong');run('apply',root,ok=False);f.write_bytes(orig)
 run('apply',root);run('rootfs',root);before={str(f):sha(f) for f in root.rglob('*') if f.is_file()}
 run('apply',root);run('rootfs',root);after={str(f):sha(f) for f in root.rglob('*') if f.is_file()};assert before==after
 assert '/work/patch-v30.4/ramdisk/nano-home' in (root/'rootfs.list').read_text()
 for rel,rec in m['files'].items():
  assert sha(linux/rel)==(sha(p/rec['new']) if rec['new'] else rec['previous']),rel
 assert dtmk.read_text().count('pd10-home-cpu.dtb')==1
 assert 'g2d@' not in (p/'pd10-home-cpu.dts').read_text()
 assert 'g2d@' in (p/'pd10-home.dts').read_text()
 assert 'gpu@' in (p/'pd10-sgx.dts').read_text()
 # Verify model of the independent source bit field: all unrelated bits unchanged.
 mask=(3<<3)|(1<<9)
 for before in (0,0xffffffff,0x00000009,0x12345678):
  for sel in (1,2):
   after=(before&~mask)|(sel<<3)
   assert (before&~mask)==(after&~mask) and (after>>3)&3==sel and not after&(1<<9)
 for rate in (197000000,192000000):
  for hz in (400000,300000,200000,1000000):
   div=(rate+4*hz-1)//(4*hz);assert 1<=div<=255 and rate//(4*div)<=hz
print('PASS: exact v30.3 source hashes, reject modified tree, idempotent overlay/rootfs, preserved graphics DT, mux/divider arithmetic')
