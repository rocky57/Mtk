import hashlib,json,subprocess,tempfile
from pathlib import Path
p=Path(__file__).parent;m=json.loads((p/'manifest.json').read_text())
def run(*args,ok=True):
 r=subprocess.run(['python3',str(p/'prepare.py'),*map(str,args)],capture_output=True,text=True)
 assert (r.returncode==0)==ok,(r.stdout,r.stderr)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
with tempfile.TemporaryDirectory() as td:
 root=Path(td);linux=root/'linux';prev=root/'patch-v30.6';prev.mkdir();(prev/'init').write_bytes((p/'test-fixture/init').read_bytes())
 olddir=root/'patch-v29.3';olddir.mkdir()
 for i,(rel,rec) in enumerate(m['files'].items()):
  f=linux/rel;f.parent.mkdir(parents=True,exist_ok=True)
  if rec['previous']:
   f.write_bytes((p/'test-fixture'/str(i)).read_bytes());assert sha(f)==rec['previous'],rel
 dtmk=linux/'arch/arm/boot/dts/Makefile';dtmk.write_text('dtb-y += pd10-display.dtb pd10-safe.dtb\ndtb-$(CONFIG_MACH_MT6577) += pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb\n')
 old='file /init /work/init 0755 0 0\nfile /bin/busybox /work/ramdisk/busybox 0755 0 0\n'+''.join(f'file /lib/pd10/m{i}.ko /work/ramdisk/m{i}.ko 0644 0 0\n' for i in range(9))
 (olddir/'rootfs.original.list').write_text(old)
 current=old.replace('/work/init','/work/patch-v30.6/init').replace('/work/ramdisk/m','/work/patch-v30.6/ramdisk/m')+'file /bin/nano-home /work/patch-v30.6/ramdisk/nano-home 0755 0 0\n';(root/'rootfs.list').write_text(current)
 rel=next(iter(m['files']));f=linux/rel;orig=f.read_bytes();f.write_bytes(b'wrong');run('apply',root,ok=False);f.write_bytes(orig)
 run('apply',root);run('rootfs',root);before={str(f):sha(f) for f in root.rglob('*') if f.is_file()}
 run('apply',root);run('rootfs',root);after={str(f):sha(f) for f in root.rglob('*') if f.is_file()};assert before==after
 assert '/work/patch-v30.7/ramdisk/nano-home' in (root/'rootfs.list').read_text()
 for rel,rec in m['files'].items():
  assert sha(linux/rel)==(sha(p/rec['new']) if rec['new'] else rec['previous']),rel
 assert dtmk.read_text().count('pd10-home-cpu.dtb')==1
 assert 'g2d@' not in (p/'pd10-home-cpu.dts').read_text()
 assert 'g2d@' in (p/'pd10-home.dts').read_text()
 assert 'gpu@' in (p/'pd10-sgx.dts').read_text()
 # Stock profile, card-detect routing and force-scan default are explicit.
 assert 'sd1_cd_pin' in (p/'pd10-common.dtsi').read_text()
 assert 'gpio163' in (p/'pd10-common.dtsi').read_text()
 assert '8U<<12' in (p/'pd10-msdc-pio.c').read_text()
 assert 'static bool force_scan;' in (p/'pd10-msdc-pio.c').read_text()
 assert 'MMC_CAP_NEEDS_POLL' in (p/'pd10-msdc-pio.c').read_text()
 assert 'DEVICE_ATTR_RO(sd_status)' in (p/'pd10-msdc-pio.c').read_text()
 assert 'DEVICE_ATTR_RO(sd_pins)' in (p/'gpio-mt6575-pd10.c').read_text()
 assert 'watch_sd()' in (p/'init').read_text()
 assert 'refresh_sd()' in (p/'home/nano-home.c').read_text()
 assert '192000000' not in (p/'pd10-msdc-pio.c').read_text()
 assert 'touch_count++' in (p/'home/nano-home.c').read_text()
 assert 'refresh_battery()' in (p/'home/nano-home.c').read_text()
 assert 'battery_status' in (p/'init').read_text()
 assert 'for variant in display safe home-cpu home-g2d;' in (p/'rebuild.sh').read_text()
 assert 'PD10_ADC_CTRL,0x12' in (p/'regulator-mt6329-pd10.c').read_text()
 assert 'PD10_ADC_CTRL,0x13' in (p/'regulator-mt6329-pd10.c').read_text()
 assert 'm[0].buf[0]!=0x92&&m[0].buf[0]!=0x93' in (p/'i2c-mt6575-pd10.c').read_text()
 rail=(p/'regulator-mt6329-pd10.c').read_text()
 assert 'pd10_live_transition_allowed(reg,v,sel)' in rail
 assert 'reg==VGP && old==2 && (sel==6 || sel==7)' in rail
 assert 'if(!(v&SW_EN)||(v&ON_CTRL))return false;' in rail
print('PASS: exact v30.6 source hashes, reject modified tree, idempotent overlay/rootfs, preserved graphics DT, stock SD/CD, touch and battery diagnostic wiring')
