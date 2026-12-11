#!/usr/bin/env python3
"""Host structural and renderer tests; NOT hardware emulation."""
from pathlib import Path
import shutil, subprocess, tempfile, os
p=Path(__file__).resolve().parent
b=(p/'build-container.sh').read_text();i=(p/'init').read_text()
g=(p/'ports/v29/drivers/pd10-g2d-v30.c').read_text();c=(p/'clk-mt6575-pd10.c').read_text()
h=(p/'pd10-home.dts').read_text();s=(p/'pd10-sgx.dts').read_text()
assert 'PD10_V30_G2D' in b and 'pd10-g2d-v30.o' in b
assert 'pd10-home.dtb pd10-sgx.dtb' in b and 'for variant in display safe home sgx;' in b
assert 'arm-linux-gnueabihf-gcc -static' in b and 'file /bin/nano-home /work/ramdisk/nano-home' in b
assert 'pd10.mode=home' in i and 'start_home' in i and 'pd10.mode=home' in h
assert 'yecon,pd10-g2d-v30' in h and 'yecon,pd10-sgx-identify-v29' not in h
assert 'yecon,pd10-sgx-identify-v29' in s and 'yecon,pd10-g2d-v30' not in s
for f in ('pd10-common.dtsi','pd10-display.dts','pd10-safe.dts'):
 t=(p/f).read_text();assert 'yecon,pd10-g2d-v30' not in t and 'mm2-power' not in t and 'yecon,pd10-sgx-identify-v29' not in t
assert 'pd10_mm2_on' in c and 'c->power_status,v,v&BIT(5)' in c and 'if(ids[i]>=160&&!c->mm2)continue' in c
assert 'readl(g->larb)&MMU_G2D' in g and 'dma_alloc_coherent' in g and 'u64_to_user_ptr' in g
assert 'g->caps=0' in g and 'readw_poll_timeout' in g and 'memcmp(g->src,g->dst' in g
assert 'j.width>1024' in g and 'j.height>600' in g and 'CAP_SYS_RAWIO' in g
assert 'dma_free_coherent' not in g and 'dma_wmb' in g and 'dma_rmb' in g
assert 'G2D BLEND VERIFIED' in (p/'home/nano-home.c').read_text()
print('PASS: isolated HOME/SGX DT wiring, checked ARM object and binary gates, DMA ownership, bounds, clock and fallback guards')
cc=shutil.which('cc') or shutil.which('gcc')
if cc:
 with tempfile.TemporaryDirectory() as d:
  d=Path(d);fixture=d/'fixture.c';binary=d/'test'
  fixture.write_text('''#define main nano_home_main
#include "'''+str(p/'home/nano-home.c')+'''"
#undef main
#include <assert.h>
int main(void) {
 assert(blend565(0xf800,0x001f,255)==0xf800);
 assert(blend565(0xf800,0x001f,0)==0x001f);
 uint16_t half=blend565(0xf800,0x001f,128);
 assert((half>>11)==16 && (half&31)==15 && ((half>>5)&63)==0);
 assert(inside(50,50,100,100));assert(!inside(0,0,100,100));
 background(0);uint16_t before=pixels[50*W+50];
 panel(20,20,100,100,0xf800,255);
 assert(pixels[50*W+50]==0xf800 && before!=0xf800);
 assert(pixels[20*W+20]!=0xf800);
 render((time_t)1796814000,1); /* synthetic stable clock input */
 assert(pixels[0]!=0 && pixels[300*W+500]!=0);
 return 0;
}
''')
  subprocess.run([cc,'-std=c11','-O2','-Wall','-Wextra','-Werror',str(fixture),'-o',str(binary)],check=True)
  subprocess.run([str(binary)],check=True,env={**os.environ,'TZ':'UTC'})
  print('PASS: compiled native renderer; CPU alpha, endpoints, rounded mask and offline render')
else: print('SKIP: host compiler missing; ARM renderer compile remains mandatory in builder')
