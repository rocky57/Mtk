#!/usr/bin/env python3
import hashlib,json,sys
from pathlib import Path
p=Path(__file__).resolve().parent
h=json.loads((p/'base-hashes.json').read_text())
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
def need(condition,message):
 if not condition:raise SystemExit(message)
def prepare(work):
 old=work/'patch-v30.11'; linux=work/'linux'
 for name,digest in h.items():
  f=(old/name if name=='init' else linux/'drivers/clk/mediatek'/name if name.endswith('.c') else linux/'arch/arm/boot/dts'/name)
  need(f.is_file() and sha(f)==digest,'Expected exact v30.11 source: '+str(f))
 original=(work/'rootfs.list').read_text()
 # Refuse stale or unrelated rootfs; only these two exact entries change.
 oldinit='file /init /work/patch-v30.11/init 0755 0 0'
 oldclk='file /lib/pd10/clk-mt6575-pd10.ko /work/patch-v30.11/ramdisk/clk-mt6575-pd10.ko 0644 0 0'
 need(original.count(oldinit)==1 and original.count(oldclk)==1 and original.count('file /lib/pd10/')==9,'Not the standard v30.11 initramfs')
 need('file /bin/nano-home /work/patch-v30.11/ramdisk/nano-home 0755 0 0' in original,'Renderer missing')
 target='/work/patch-v30.11-fullport2'
 new=original.replace(oldinit,'file /init '+target+'/init 0755 0 0').replace(oldclk,'file /lib/pd10/clk-mt6575-pd10.ko '+target+'/module/clk-mt6575-pd10.ko 0644 0 0')
 return new.rstrip('\n')+'\n'+''.join('file /lib/pd10/'+n+'.ko '+target+'/module/'+n+'.ko 0644 0 0\n' for n in ('pd10-extra-mmc','pd10-camera-id'))
if __name__=='__main__':print(prepare(Path(sys.argv[1])),end='')
