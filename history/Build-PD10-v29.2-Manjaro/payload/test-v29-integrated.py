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

# Reproduce the pinned 5.19 macro from the actual ARM build.log. This is a
# host compile regression of the real IRQ function, not a kernel build.
irq = s[s.index('static irqreturn_t pd10_irq('):s.index('\nstatic int init(')]
assert 'struct musb *musb=arg;' in irq
assert b.index('make -j"$JOBS" drivers/usb/musb/pd10-musb.o') < b.index('make -j"$JOBS" vmlinux modules')
fixture = r"""
#include <stdbool.h>
#include <stdint.h>
typedef int irqreturn_t;
#define IRQ_NONE 0
#define L1_STATUS 0xa0
#define L1_MASK 0xa4
#define L1_PIO 7
#define MUSB_INTRUSB 10
#define MUSB_INTRTX 2
#define MUSB_INTRRX 4
#define MUSB_INTR_RESET 4
#define MUSB_FADDR 0
struct musb { void *mregs; int lock; unsigned int int_usb,int_tx,int_rx; struct { void (*ep_select)(void *,unsigned int); } io; };
#define musb_ep_select(_mbase, _epnum) musb->io.ep_select((_mbase), (_epnum))
#define spin_lock_irqsave(lock, flags) do { (void)(lock); (flags)=0; } while (0)
#define spin_unlock_irqrestore(lock, flags) do { (void)(lock); (void)(flags); } while (0)
unsigned int musb_readl(void *,unsigned int);
unsigned int clear8(void *,unsigned int);
unsigned int clear16(void *,unsigned int);
void musb_writeb(void *,unsigned int,unsigned int);
irqreturn_t musb_interrupt(struct musb *);
"""
cc=shutil.which('cc') or shutil.which('gcc')
if cc:
 with tempfile.TemporaryDirectory() as td:
  path=Path(td)/'irq.c'
  path.write_text(fixture+irq)
  subprocess.run([cc,'-std=c11','-Werror','-fsyntax-only',str(path)],check=True)
  broken=irq.replace('*musb=arg','*m=arg').replace('musb->','m->').replace('musb_interrupt(musb)','musb_interrupt(m)')
  path.write_text(fixture+broken)
  failed=subprocess.run([cc,'-std=c11','-Werror','-fsyntax-only',str(path)],capture_output=True,text=True)
  assert failed.returncode != 0 and 'undeclared' in failed.stderr, failed.stderr
 print('PASS: actual MUSB IRQ function compiles with Linux 5.19 macro; old code fails as reported')
else:
 print('SKIP: host C compiler unavailable; target ARM preflight remains mandatory')
