#!/usr/bin/env python3
from pathlib import Path
import sys,re,shutil
s=Path(sys.argv[1]); p=Path(__file__).parent
head=s/'arch/arm/boot/compressed/head.S'; text=head.read_text()
# The upstream auto base rounds the PC down to a 128 MiB boundary. This
# board's observed first usable bank is 0x01600000. Preserve the rest of
# the decompressor and its TEXT_OFFSET, but use the PD10-specific base.
pat=r'(?m)^\s*mov\s+r0,\s*pc\s*\n\s*and\s+r0,\s*r0,\s*#0xf8000000\s*$'
repl='\t\tldr\tr0, =0x01600000\t@ TabletOS PD10 RAM base'
text,n=re.subn(pat,repl,text)
if n!=1: raise SystemExit(f'Unexpected decompressor source, patch matches={n}')
head.write_text(text)
# The optional ACP transaction setup is unnecessary for this first UP probe.
f=s/'arch/arm/mach-mediatek/mt6577.c'; t=f.read_text()
needle='\t"mediatek,mt6577",'; assert t.count(needle)==1
# retain fallback mt6577 for shared drivers
# Add explicit MT6575 match ahead of existing MT6577 machine entry.
t=t.replace(needle,'\t"mediatek,mt6575",\n'+needle,1)
needle='\tnp = of_find_compatible_node(NULL, NULL, "mediatek,mt6577-infracfg");'
assert t.count(needle)==1
t=t.replace(needle,'\tif (of_machine_is_compatible("yecon,pd10"))\n\t\treturn;\n\n'+needle,1);f.write_text(t)
d=s/'arch/arm/boot/dts'
for name in ('pd10-common.dtsi','pd10-display.dts','pd10-headless.dts','pd10-safe.dts','pd10-home.dts','pd10-sgx.dts','pd10-graphics-clocks.dtsi'):shutil.copyfile(p/name,d/name)
with (d/'Makefile').open('a') as f:f.write('\n# TabletOS Nano PD10 experimental targets\ndtb-$(CONFIG_MACH_MT6577) += pd10-display.dtb pd10-headless.dtb pd10-safe.dtb pd10-home.dtb pd10-sgx.dtb\n')
print('PASS: PD10 decompressor base, machine match, UP DT and optional ACP setup')

# Reuse MUSB core and MediaTek W1C interrupt glue. MT6575 lacks confirmed
# newer TX/RX toggle registers. Gadget-only PIO, no host/OTG/VBUS sourcing.
f=s/'drivers/usb/musb/mediatek.c'; t=f.read_text()
old='\t{.compatible = "mediatek,mtk-musb",},'
assert t.count(old)==1, 'MUSB match table changed'
t=t.replace(old,'\t{.compatible = "yecon,pd10-mt6575-musb",},\n'+old)
old='\tmusb_writew(musb->mregs, MUSB_TXTOGEN, MTK_TOGGLE_EN);\n\tmusb_writew(musb->mregs, MUSB_RXTOGEN, MTK_TOGGLE_EN);'
assert t.count(old)==1, 'MUSB toggle code changed'
t=t.replace(old,'\tif (!of_machine_is_compatible("yecon,pd10")) {\n'+old+'\n\t}')
f.write_text(t)
print('PASS: MT6575 MUSB peripheral glue compatibility patch')
