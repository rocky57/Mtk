#!/usr/bin/env python3
import hashlib,sys
from pathlib import Path
p=Path(__file__).resolve().parent
names=['clk-mt6575-pd10','gpio-mt6575-pd10','i2c-mt6575-pd10','regulator-mt6329-pd10','pd10-msdc-pio','pd10-mt6575-display','pd10-mt6575-eint','pd10-gt827','pd10-mt6575-usb-phy']
replace={'clk-mt6575-pd10','pd10-gt827','i2c-mt6575-pd10','gpio-mt6575-pd10','pd10-msdc-pio'}
extra=['pd10-extra-mmc','pd10-camera-id','pd10-audio-diag','pd10-aux-i2c','pd10-mt6620-hif']
target='/work/patch-v30.18-unified'
old='/work/patch-v30.11'
def require(v,msg):
 if not v:raise SystemExit(msg)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
def prepare(w):
 for f in (p/'fixture').iterdir():
  path=w/('patch-v30.11' if f.name=='init' else 'linux/drivers/clk/mediatek' if f.name=='clk-mt6575-pd10.c' else 'linux/drivers/gpio' if f.name=='gpio-mt6575-pd10.c' else 'linux/drivers/input/touchscreen' if f.name=='pd10-gt827.c' else 'linux/drivers/mmc/host' if f.name=='pd10-msdc-pio.c' else 'linux/drivers/i2c/busses' if f.name=='i2c-mt6575-pd10.c' else 'linux/arch/arm/boot/dts')/f.name
  require(path.is_file() and sha(path)==sha(f),'Expected exact v30.11 source: '+str(path))
 orig=(w/'rootfs.list').read_text()
 require(orig.count('file /lib/pd10/')==len(names),'Unexpected original modules')
 edits={f'file /init {old}/init 0755 0 0':f'file /init {target}/init 0755 0 0',f'file /bin/nano-home {old}/ramdisk/nano-home 0755 0 0':f'file /bin/nano-home {target}/nano-home 0755 0 0'}
 for n in names:
  a=f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0'
  require(orig.count(a)==1,'Missing original module: '+n)
  if n in replace:edits[a]=f'file /lib/pd10/{n}.ko {target}/module/{n}.ko 0644 0 0'
 for a,b in edits.items():
  require(orig.count(a)==1,'Unexpected rootfs entry: '+a);orig=orig.replace(a,b)
 return orig.rstrip('\n')+'\n'+f'file /bin/pd10-usb-storage.sh {target}/usb-storage.sh 0755 0 0\nfile /bin/pd10-media-worker.sh {target}/media-worker.sh 0755 0 0\nfile /bin/pd10-media {target}/pd10-media 0755 0 0\n'+''.join(f'file /lib/pd10/{n}.ko {target}/module/{n}.ko 0644 0 0\n' for n in extra)
if __name__=='__main__':print(prepare(Path(sys.argv[1])),end='')
