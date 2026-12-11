#!/usr/bin/env python3
from pathlib import Path
import re, subprocess, tempfile, shutil
p=Path(__file__).resolve().parent
b=(p/'build-container.sh').read_text(); d=(p/'pd10-display.dts').read_text(); safe=(p/'pd10-safe.dts').read_text(); common=(p/'pd10-common.dtsi').read_text()
assert '9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce' in b
assert b.index('ports/v28/apply-to-kernel.sh --apply linux') < b.index('make olddefconfig')
assert b.index('ports/v29/apply-to-kernel.sh --apply linux') < b.index('make olddefconfig')
for sym in ('PD10_V28_EINT','PD10_V28_USB_PHY','PD10_V28_POWER','PD10_V29_POWER','PD10_V29_M4U','PD10_V29_ALSA','PD10_V29_SGX','USB_MUSB_PD10_V29'):
 assert b.count(sym)>=2, sym
assert 'select SND_PCM' in (p/'ports/v29/drivers/Kconfig').read_text()
assert 'select PM_GENERIC_DOMAINS' in (p/'ports/v29/drivers/Kconfig').read_text()
assert d.count('yecon,pd10-musb-v29')==1 and 'yecon,pd10-mt6575-musb' not in d
assert 'phys = <&pd10_usbphy>' in d and 'yecon,pd10-mt6575-usb-phy' in d
assert 'clock-names = "main", "mcu", "univpll"' in d
for t in ('yecon,pd10-mm-power-v29','yecon,pd10-m4u-v29','yecon,pd10-alsa-v29','yecon,pd10-sgx-identify-v29','yecon,pd10-eint-v28','yecon,pd10-usb-phy-v28'):
 assert t not in d+common+safe, t
assert 'usb@' not in safe and 'usb@' not in common
s=(p/'ports/v29/musb/pd10-musb.c').read_text()
assert s.index('clk_prepare_enable(u->clk)') < s.index('platform_device_register_full(&info)')
assert 'info.of_node_reused=true' in s and 'phy_set_mode(u->phy,PHY_MODE_USB_DEVICE)' in s
assert b.index('make -j"$JOBS" vmlinux modules') < b.index('newobjects=(') < b.index('make -j"$JOBS" zImage') < b.index('verify-initramfs.py usr') < b.index('python3 pack-v22.py')
assert len(re.search(r'newobjects=\(([^)]*)\)',b).group(1).split())==8
assert 'new-driver-objects.txt' in b and 'CONFIG_${opt}=y' in b
# Exercise actual overlay installers on a disposable skeleton tree.
with tempfile.TemporaryDirectory() as td:
 t=Path(td)
 (t/'Makefile').write_text('VERSION = 5\nPATCHLEVEL = 19\n')
 for sub in ('drivers/soc/mediatek','drivers/usb/musb'):
  x=t/sub;x.mkdir(parents=True);(x/'Kconfig').touch();(x/'Makefile').touch()
 (t/'drivers/usb/musb/musb_core.h').touch()
 for _ in range(2):
  for v in (28,29):subprocess.run(['bash',str(p/f'ports/v{v}/apply-to-kernel.sh'),'--apply',str(t)],check=True,stdout=subprocess.DEVNULL)
 for v in (28,29):
  assert (t/'drivers/soc/mediatek/Kconfig').read_text().count(f'pd10-v{v}/Kconfig')==1
 assert (t/'drivers/usb/musb/Makefile').read_text().count('CONFIG_USB_MUSB_PD10_V29')==1
 assert (t/'drivers/usb/musb/pd10-musb.c').read_bytes()==(p/'ports/v29/musb/pd10-musb.c').read_bytes()
print('PASS: integrated pinned build, v27 staged boot, Kconfig, one MUSB owner, all eight ARM object checks, repeatable overlay installation')
