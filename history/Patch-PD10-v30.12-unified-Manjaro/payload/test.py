#!/usr/bin/env python3
import subprocess,tempfile
from pathlib import Path
from prepare import prepare,names,extra,replace,old,target
p=Path(__file__).parent
with tempfile.TemporaryDirectory() as td:
 w=Path(td)
 for f in (p/'fixture').iterdir():
  path=w/('patch-v30.11' if f.name=='init' else 'linux/drivers/clk/mediatek' if f.name=='clk-mt6575-pd10.c' else 'linux/drivers/input/touchscreen' if f.name=='pd10-gt827.c' else 'linux/arch/arm/boot/dts')/f.name
  path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(f.read_bytes())
 original=f'file /init {old}/init 0755 0 0\nfile /bin/nano-home {old}/ramdisk/nano-home 0755 0 0\n'+''.join(f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0\n' for n in names)
 root=w/'rootfs.list';root.write_text(original)
 new=prepare(w);assert new==prepare(w) and root.read_text()==original
 assert new.count('file /lib/pd10/')==12
 for n in names+extra:
  assert (f'{target}/module/{n}.ko' if n in replace or n in extra else f'{old}/ramdisk/{n}.ko') in new
 assert f'{target}/nano-home' in new
 root.write_text(new)
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('stale unified rootfs was accepted')
 root.write_text(original);(w/'patch-v30.11/init').write_text('wrong')
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('wrong base was accepted')
 print('PASS: unchanged base files, exact module and renderer paths, 12 modules, idempotent plan and invalid base rejection')
 exe=w/'nano-home'
 subprocess.run(['cc','-DNANO_HOST_TEST','-DNANO_BUILD_EPOCH=1796860000','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p/'home/nano-home.c'),'-o',str(exe)],check=True)
 for arg in ('--touch-filter-test','--clock-cal-test','--keyboard-test'):
  subprocess.run([str(exe),arg],check=True);print('PASS: '+arg)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-policy.c'),'-o',str(w/'policy')],check=True)
 subprocess.run([str(w/'policy')],check=True)
i=(p/'init').read_text();d=(p/'unified.dts').read_text();a=(p/'module/pd10-audio-diag.c').read_text();b=(p/'rebuild.sh').read_text()
assert 'write_test() { return 0; }' in i and 'remount,rw' not in i
assert 'home-ready' in i and 'unified_worker >>' in i and i.index('lab_load pd10-extra-mmc')<i.index('lab_load pd10-camera-id')<i.index('lab_load pd10-audio-diag')
assert '/c1230000.mmc/' in i and '/c1220000.mmc/' in i and 'blockdev --setro' in i
assert all(x in i for x in ('rtc-raw.txt','rtc-later.txt','touch-cal.txt','unified.txt','battery_status'))
assert d.count('yecon,pd10-')==4 and '#include "pd10-home.dts"' in d and '0xc20c1200' not in d
assert 'devm_ioremap(d,0xc20c1200,4)' in a and 'devm_platform_ioremap_resource(pdev,1)' not in a
assert b.count('python3 pack-v22.py')==1 and 'trap restore EXIT' in b and 'make clean' not in b
assert 'yecon,pd10-sgx-identify-v29' not in d
print('PASS: single-image boot wiring, deferred probes, shared LARB3 mapping, read-only storage and USB diagnostics')
