#!/usr/bin/env python3
"""Host policy and real media child-cancellation tests; no MMIO emulation."""
from pathlib import Path
import subprocess, tempfile, shutil, time, os, re
p=Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory() as td:
    t=Path(td)
    code=t/'policy.c'
    code.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include "pd10-read-policy.h"
int main(void){
 unsigned long tested=0;
 for(unsigned int cap=1000000;cap<=12000000;cap+=10000){
  unsigned int rate=PD10_SAFE_HZ, steps=0;
  assert(pd10_read_cap(cap,12000000U)==cap);
  while(rate<cap){unsigned int next=pd10_read_step(rate,cap);assert(next>rate&&next<=cap);rate=next;assert(++steps<=4);tested++;}
  assert(rate==cap);
 }
 assert(pd10_read_cap(0,8000000)==PD10_SAFE_HZ);
 assert(pd10_emmc_pio_blocks(0,0)==1);
 assert(pd10_emmc_pio_blocks(PD10_SAFE_HZ,0)==1);
 assert(pd10_emmc_pio_blocks(PD10_SAFE_HZ+1,0)==16);
 assert(pd10_emmc_pio_blocks(8000000,1)==1);
 assert(pd10_read_cap(99999999,8000000)==8000000);
 for(int ready=0;ready<2;ready++)for(int read=0;read<2;read++)for(int n=1;n<=1024;n++){
  int count=pd10_read_multi_count(ready,read,n);
  assert(count==(ready&&read?(n>16?16:n):1));tested++;
 }
 printf("PASS: %lu clock ramp / read-only batching cases\n",tested);
}
''')
    subprocess.run(['cc','-std=c99','-Wall','-Wextra','-Werror','-O2','-I',str(p/'module'),str(code),'-o',str(t/'test')],check=True)
    subprocess.run([str(t/'test')],check=True)
    media=(p/'media-worker.sh').read_text()
    prefix=media.split("trap 'stop_active; stop_audio; exit 0' TERM INT",1)[0]
    assert 'run_media 35 /bin/pd10-media mp3-test' in media
    assert 'run_media 90 /bin/pd10-media jpeg' in media
    assert 'run_media 60 $BB dd' in media
    # Exercise exactly the target shell functions, not a rewrite in Python.
    helper=t/'helper.sh'; helper.write_text(prefix+'\nBB=command; stopfile=$1; shift; run_media "$@"\n')
    assert subprocess.run(['sh',str(helper),str(t/'stop'),'5','true'],timeout=5).returncode==0
    assert subprocess.run(['sh',str(helper),str(t/'stop'),'5','false'],timeout=5).returncode==1
    child=t/'child.py';child.write_text('import os,sys,time\nopen(sys.argv[1],"w").write(str(os.getpid()))\ntime.sleep(90)\n')
    pidfile=t/'child.pid'
    proc=subprocess.Popen(['sh',str(helper),str(t/'stop'),'90','python3',str(child),str(pidfile)])
    try:
        until=time.monotonic()+3
        while not pidfile.exists() and time.monotonic()<until:time.sleep(.02)
        assert pidfile.exists()
        pid=int(pidfile.read_text());(t/'stop').touch()
        assert proc.wait(timeout=5)==125
        try:os.kill(pid,0)
        except ProcessLookupError:pass
        else:raise AssertionError('cancelled media child survived')
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
    (t/'stop').unlink()
    assert subprocess.run(['sh',str(helper),str(t/'stop'),'1','sleep','90'],timeout=5).returncode==124
    print('PASS: real media command success/failure, cancellation and timeout; no surviving decoder child')
# Integration: new reads cannot grant writes, safe fallback is applied after errors.
for name in ('pd10-msdc-pio.c','pd10-extra-mmc.c'):
    s=(p/'module'/name).read_text()
    assert 'pd10_qualify_reads' in s and 'memcmp(h->reference,h->probe_buf,512)' in s
    assert 'PD10_SAFE_HZ):min(h->mmc->ios.clock,h->io_limit)' in s
    assert 'h->read_qualified=true;h->read_multi=false' in s
    assert 'm->stop->error=exec_cmd(h,m->stop,NULL)' in s
    assert '.multi_io_quirk=pd10_read_quirk' in s
    assert 'if(m->data)m->data->bytes_xfered=0' in s
sd=(p/'module/pd10-msdc-pio.c').read_text()
assert 'c->opcode!=MMC_WRITE_BLOCK' in sd and 'write_card_allowed(h)' in sd
em=(p/'module/pd10-extra-mmc.c').read_text()
assert 'pd10_emmc_write_ok' in em and 'if(h->sdio||h->dma_buf)return blocks;' in em
assert 'h->sdio||h->dma_buf||h->emmc_wide||h->read_qualified' in em
musb=(p/'storage/pd10-musb.c').read_text()
assert '.maximum_speed=USB_SPEED_FULL' in musb and '.maximum_speed=USB_SPEED_HIGH' in musb
assert 'of_property_read_string(dev->of_node,"maximum-speed",&speed)' in musb and 'pdata.config=&cfg_high' in musb
b=(p/'rebuild.sh').read_text()
assert 'restore_musb' not in b and 'pd10_copy_changed "$p/storage/pd10-musb.c" "$musb"' in b
assert 'cmp -s "$musb" "$p/storage/pd10-musb.original.c"' in b
u=(p/'usb-storage.sh').read_text()
assert u.index("storage_status 'PC REQUEST / HANDOVER'")<u.index('mount_local "$card" 4')<u.index('if attach "$card" "$mode"')<u.index('start_local\n  fi')
assert 'mode=RO; [ "$marked" = 0 ] || mode=RW' in u and 'stop_local ||' in u
assert 'umount -l' not in u and 'umount -f' not in u and 'sd-timing.txt' in u
print('PASS: source wiring for read qualification, CMD12, protected writes, USB DT policy, PC-first ownership and isolated MUSB source')
