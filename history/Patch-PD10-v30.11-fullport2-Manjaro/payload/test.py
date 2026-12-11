#!/usr/bin/env python3
import hashlib,json,subprocess,tempfile
from pathlib import Path
p=Path(__file__).parent
h=json.loads((p/'base-hashes.json').read_text())
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
with tempfile.TemporaryDirectory() as td:
 w=Path(td)
 for name,digest in h.items():
  target=w/('patch-v30.11' if name=='init' else 'linux/drivers/clk/mediatek' if name.endswith('.c') else 'linux/arch/arm/boot/dts')/name
  target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes((p/'fixture'/name).read_bytes());assert sha(target)==digest
 names=['clk-mt6575-pd10','gpio-mt6575-pd10','i2c-mt6575-pd10','regulator-mt6329-pd10','pd10-msdc-pio','pd10-mt6575-display','pd10-mt6575-eint','pd10-gt827','pd10-mt6575-usb-phy']
 original='file /init /work/patch-v30.11/init 0755 0 0\nfile /bin/nano-home /work/patch-v30.11/ramdisk/nano-home 0755 0 0\n'+''.join(f'file /lib/pd10/{n}.ko /work/patch-v30.11/ramdisk/{n}.ko 0644 0 0\n' for n in names)
 (w/'rootfs.list').write_text(original)
 def run(ok):
  r=subprocess.run(['python3',str(p/'prepare.py'),str(w)],capture_output=True,text=True);assert (r.returncode==0)==ok,(r.stdout,r.stderr);return r.stdout
 out=run(True);assert run(True)==out
 assert (w/'rootfs.list').read_text()==original
 assert out.count('file /lib/pd10/')==11
 assert '/work/patch-v30.11-fullport2/module/pd10-extra-mmc.ko' in out
 assert '/work/patch-v30.11-fullport2/module/pd10-camera-id.ko' in out
 assert '/work/patch-v30.11-fullport2/module/clk-mt6575-pd10.ko' in out
 assert '/work/patch-v30.11/ramdisk/pd10-gt827.ko' in out
 (w/'rootfs.list').write_text(out);run(False);(w/'rootfs.list').write_text(original)
 (w/'patch-v30.11/init').write_text('wrong');run(False)
print('PASS: exact v30.11 source verification, 11 modules, only test clock/init changes, unchanged normal rootfs and rejection of wrong base')
with tempfile.TemporaryDirectory() as td:
 exe=Path(td)/'policy'
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-policy.c'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
i=(p/'init').read_text()
assert i.index('pd10.mode=fullport-emmc')<i.index('load pd10-msdc-pio')
assert i.index('pd10.mode=fullport-camera')<i.index('load pd10-msdc-pio')
assert 'blockdev --setro' in i and 'fullport2.txt' in i
b=(p/'rebuild.sh').read_text()
assert 'trap restore EXIT' in b and 'make -C linux -j"$jobs" M="$p/module" modules' in b and 'make clean' not in b and 'sha256sum -c SHA256SUMS' in b
for variant,compat in [('emmc','msdc0-emmc-lab'),('sdio','msdc3-sdio-lab'),('camera','camera-id-lab')]:
 d=(p/(variant+'-test.dts')).read_text()
 assert d.count('yecon,pd10-')==1 and 'yecon,pd10-'+compat in d and 'pd10.mode=fullport-'+variant in d
print('PASS: isolated lab boot branches and incremental build wiring')
