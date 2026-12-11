#!/usr/bin/env python3
"""Host-side regression tests; not an ARM build or hardware emulation."""
from pathlib import Path
import subprocess, tempfile, lzma, sys, os
p=Path(__file__).resolve().parent
names=['clk-mt6575-pd10','gpio-mt6575-pd10','pd10-mt6575-display','pd10-mt6575-eint','i2c-mt6575-pd10','regulator-mt6329-pd10','pd10-mt6575-usb-phy','pd10-gt827','pd10-msdc-pio']
common=(p/'pd10-common.dtsi').read_text(); safe=(p/'pd10-safe.dts').read_text(); display=(p/'pd10-display.dts').read_text(); init=(p/'init').read_text(); build=(p/'build-container.sh').read_text()
for t in ('nohlt','nohz=off','highres=off','rodata=off','nosmp','maxcpus=1','earlycon=uart8250,mmio32,0xc100c000'):
 assert t in common and t in safe,t
assert '0x1f500000 0x00100000' in common and '0x1f600000 0x00a00000' in common
assert common.count('mmc@')==1 and 'mmc@c1230000' in common
assert 'vmmc-supply = <&vmch>' in common and 'vqmmc-supply = <&vgp>' in common
assert '0x1fac0000 0x0012c000' in display and 'simple-framebuffer' not in display
assert 'fbcon=map:0' in common and 'console=tty0' in common
assert 'pd10-mt6575-display' not in safe
assert 'vled-gpios = <&pd10_gpio 52 0>' in display
assert 'standby-gpios = <&pd10_gpio 12 0>' in display
assert 'reset-gpios = <&pd10_gpio 49 0>' in display
assert 'lvds-gpios = <&pd10_gpio 51 0>' in display
assert 0x1fac0000+1024*600*2<=0x20000000
drv=(p/'pd10-mt6575-display.c').read_text()
assert drv.index('ret=pll_init(d)') < drv.index('writel(1,d->dpi+DPI_EN)') < drv.index('platform_device_register_resndata')
assert '46|(6<<8)' in drv and '127|(151<<8)|(39<<16)' in drv and '2|(21<<8)|(9<<16)' in drv
assert 'clk_bulk_prepare_enable' in drv and 'pd10_mm1_on' in (p/'clk-mt6575-pd10.c').read_text()
assert 'readl_poll_timeout' in drv and 'backlight_update_status' in drv
assert 'framebuffer@' not in safe and 'pd10.mode=safe' in safe
assert init.index('SAFE boot')<init.index('load clk-mt6575-pd10')
for a,b in zip(names,names[1:]): assert init.index('load '+a)<init.index('load '+b)
for n in names: assert (p/(n+'.c')).is_file() and n in build
assert init.index('mount -t vfat -o ro')<init.index('printf \'1\\n\' > "$PARAM"')<init.index('remount,rw')
assert init.index('printf \'%s\' "$CID"')<init.index('printf \'1\\n\' > "$PARAM"')
assert '*/c1230000.mmc/*' in init and 'PD10-LOG-CARD' in init
assert 'mkfs' not in init and 'mmcblk0p' not in init
assert (p/'PD10-LOG.OK').read_bytes()==b'PD10-LOG-CARD\n'
assert '#define VMCH (0xaa + 1)' in (p/'regulator-mt6329-pd10.c').read_text()
assert '#define VGP (0xae + 1)' in (p/'regulator-mt6329-pd10.c').read_text()
import re
assert len(bytes.fromhex(re.search(r'yecon,stock-config = \[(.*?)\]', display).group(1)))==112
assert 'c2082200' in display and 'v&~BIT(2)' in drv
assert '0xca00' in (p/'clk-mt6575-pd10.c').read_text() and '0x7201' in (p/'clk-mt6575-pd10.c').read_text()
assert 'interrupts = <6 2>' in display and 'reg = <0x5d>' in display and 'reset-gpios = <&pd10_gpio 86 0>' in display
assert 'dr_mode = "peripheral"' in display and 'USB_MUSB_GADGET' in build and 'MUSB_PIO_ONLY' in build
assert 'usb@' not in common and 'usb@' not in safe and 'USB_G_SERIAL' in build
assert init.index('load pd10-mt6575-usb-phy')<init.index('load pd10-msdc-pio')
assert 'ttyGS0' in init and 'yecon,write-stock-config' in display and 'yecon,stock-config' in display
print('PASS: v27 E1/M4U narrow bypass/EINT/touch/USB wiring')
print('PASS: timer/ramoops/display regression, single external controller, staged boot, marker/CID gates')
# Construct an independent synthetic newc archive to exercise the verifier.
def entry(name,data,ino):
 n=name.encode()+b'\0'; fields=[ino,0o100644,0,0,1,0,len(data),0,0,0,0,len(n),0]
 h=b'070701'+b''.join(f'{v:08x}'.encode() for v in fields)+n
 return h+b'\0'*((-len(h))%4)+data+b'\0'*((-len(data))%4)
with tempfile.TemporaryDirectory() as d:
 root=Path(d)/'usr'; stage=Path(d)/'stage'; root.mkdir(); stage.mkdir(); entries={'init':init.encode()}
 for n in names:
  v=b'synthetic-test-fixture:'+n.encode(); (stage/(n+'.ko')).write_bytes(v); entries['lib/pd10/'+n+'.ko']=v
 def archive(items): return b''.join(entry(k,v,i) for i,(k,v) in enumerate(items.items(),1))+entry('TRAILER!!!',b'',100)
 f=root/'initramfs_data.cpio'; f.write_bytes(archive(entries))
 cmd=[sys.executable,str(p/'verify-initramfs.py'),str(root),str(stage)]
 subprocess.run(cmd,check=True,stdout=subprocess.DEVNULL)
 f.unlink(); f=root/'initramfs_data.cpio.xz'; f.write_bytes(lzma.compress(archive(entries)))
 subprocess.run(cmd,check=True,stdout=subprocess.DEVNULL)
 entries['lib/pd10/'+names[0]+'.ko']=b'stale'; f.write_bytes(lzma.compress(archive(entries)))
 assert subprocess.run(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode!=0
print('PASS: initramfs verifier accepts matching raw/XZ fixtures and rejects stale module bytes (synthetic data)')
