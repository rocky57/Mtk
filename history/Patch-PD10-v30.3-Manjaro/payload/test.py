import hashlib,json,subprocess,tempfile
from pathlib import Path
p=Path(__file__).parent;m=json.loads((p/'manifest.json').read_text())
def run(*args,ok=True):
 r=subprocess.run(['python3',str(p/'prepare.py'),*map(str,args)],capture_output=True,text=True)
 assert (r.returncode==0)==ok,(r.stdout,r.stderr)
with tempfile.TemporaryDirectory() as td:
 root=Path(td);linux=root/'linux';prev=root/'patch-v29.3';prev.mkdir();(prev/'init').write_bytes((p/'test-fixture/init').read_bytes())
 for i,(rel,rec) in enumerate(m['files'].items()):
  f=linux/rel;f.parent.mkdir(parents=True,exist_ok=True)
  if rec['previous']:(linux/rel).write_bytes((p/'test-fixture'/str(i)).read_bytes())
 dtmk=linux/'arch/arm/boot/dts/Makefile';dtmk.write_text('dtb-y += pd10-display.dtb pd10-safe.dtb\n')
 old='file /init /work/init 0755 0 0\nfile /bin/busybox /work/ramdisk/busybox 0755 0 0\n'+''.join(f'file /lib/pd10/m{i}.ko /work/ramdisk/m{i}.ko 0644 0 0\n' for i in range(9))
 (prev/'rootfs.original.list').write_text(old)
 current=old.replace('/work/init','/work/patch-v29.3/init').replace('/work/ramdisk/m','/work/patch-v29.3/ramdisk/m');(root/'rootfs.list').write_text(current)
 # Reject an unexpected source without touching anything.
 rel=next(iter(m['files']));f=linux/rel;orig=f.read_bytes();f.write_bytes(b'wrong');run('apply',root,ok=False);f.write_bytes(orig)
 assert not (linux/'drivers/soc/mediatek/pd10-v29/pd10-g2d-v30.c').exists()
 run('apply',root);run('rootfs',root);before={str(f):hashlib.sha256(f.read_bytes()).hexdigest() for f in root.rglob('*') if f.is_file()}
 run('apply',root);run('rootfs',root);after={str(f):hashlib.sha256(f.read_bytes()).hexdigest() for f in root.rglob('*') if f.is_file()}
 assert before==after
 assert '/bin/nano-home' in (root/'rootfs.list').read_text()
 assert dtmk.read_text().count('pd10-home-cpu.dtb')==1
 assert 'g2d@' not in (p/'pd10-home-cpu.dts').read_text()
 assert 'pd10-graphics-clocks.dtsi' not in (p/'pd10-home-cpu.dts').read_text()
 assert 'g2d@' in (p/'pd10-home.dts').read_text()
 assert 'gpu@' in (p/'pd10-sgx.dts').read_text()
 assert 'pinctrl-0 = <&sd1_pins>' in (p/'pd10-common.dtsi').read_text()
 assert 'recover_host(h)' in (p/'pd10-msdc-pio.c').read_text()
 # Simulate previously applied v30.2 manifest and verify it is accepted.
 (root/'rootfs.list').write_text((root/'rootfs.list').read_text().replace('patch-v30.3','patch-v30.2'))
 run('rootfs',root)
 assert 'patch-v30.3' in (root/'rootfs.list').read_text()
print('PASS: expected source hashes, reject unknown tree, idempotent overlay/rootfs, isolated CPU/G2D/SGX DT sources')
