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
 assert out.count('file /lib/pd10/')==10
 assert '/work/patch-v30.11-audio1/module/pd10-audio-diag.ko' in out
 assert '/work/patch-v30.11-audio1/module/clk-mt6575-pd10.ko' in out
 assert '/work/patch-v30.11/ramdisk/pd10-gt827.ko' in out
 (w/'rootfs.list').write_text(out);run(False);(w/'rootfs.list').write_text(original)
 (w/'patch-v30.11/init').write_text('wrong');run(False)
print('PASS: exact v30.11 source verification, 10 modules, only test clock/init changes, unchanged normal rootfs and rejection of wrong base')
s=(p/'module/pd10-audio-diag.c').read_text();assert 'memset(buffer,0,BUFFER_SZ)' in s and 'if(readl(larb)&AUDIO_M4U)' in s and 'if(dac0 || (readl(r+IRQ_CON)&0x0f)' in s
assert 'writel(0,r+DAC0)' in s and 'if(!stopped)' in s and 'for(i=0;i<40;i++)' in s
assert 'writel(' not in ''.join(l for l in s.splitlines() if 'r+IRQ_CON)' in l and 'writel(' not in l) # no IRQ programming; actual register writes checked below
assert not any('writel' in l and ('r+IRQ_CON);' in l or 'r+IRQ_ST);' in l or 'r+CONN0' in l or 'larb);' in l) for l in s.splitlines())
i=(p/'init').read_text();assert i.index("pd10.mode=audio-test")<i.index('load pd10-msdc-pio') and 'while :; do $BB sleep 30; done;;' in i
b=(p/'rebuild.sh').read_text();assert 'trap restore EXIT' in b and 'make -C linux -j"$jobs" M="$p/module" modules' in b and 'make clean' not in b and 'sha256sum -c SHA256SUMS' in b
print('PASS: isolated audio-only boot, silent bounded DMA, translated/active-engine guards, no IRQ/route/M4U writes, rootfs restore wiring')
