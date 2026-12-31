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
 for(unsigned int cap=1000000;cap<=26000000;cap+=50000){
  unsigned int rate=PD10_SAFE_HZ, steps=0;
  assert(pd10_read_cap(cap,26000000U)==cap);
  while(rate<cap){unsigned int next=pd10_read_step(rate,cap);assert(next>rate&&next<=cap);rate=next;assert(++steps<=6);tested++;}
  assert(rate==cap);
 }
 assert(pd10_read_cap(0,26000000)==PD10_SAFE_HZ);
 assert(pd10_read_cap(99999999,26000000)==26000000);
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
    assert 'run_media 35 "$MEDIA" mp3-test' in media
    assert 'run_media 90 "$MEDIA" photo' in media
    assert 'photo_rc' in media and 'photo_state' in media
    # Exercise exactly the target shell functions, not a rewrite in Python.
    helper=t/'helper.sh'; helper.write_text(prefix+'\nBB=command; stopfile=$1; shift; run_media "$@"\n')
    assert subprocess.run(['sh',str(helper),str(t/'stop'),'5','true'],timeout=5).returncode==0
    assert subprocess.run(['sh',str(helper),str(t/'stop'),'5','false'],timeout=5).returncode==1
    child=t/'child.py';child.write_text('import os,sys,time\ntmp=sys.argv[1]+".tmp"\nwith open(tmp,"w") as f:\n f.write(str(os.getpid()))\nos.replace(tmp,sys.argv[1])\ntime.sleep(90)\n')
    pidfile=t/'child.pid'
    proc=subprocess.Popen(['sh',str(helper),str(t/'stop'),'90','python3',str(child),str(pidfile)])
    try:
        until=time.monotonic()+3
        while not (pidfile.exists() and pidfile.read_text().strip().isdigit()) and time.monotonic()<until:time.sleep(.02)
        assert pidfile.exists() and pidfile.read_text().strip().isdigit()
        pid=int(pidfile.read_text().strip());(t/'stop').touch()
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
assert 'h->sdio||h->dma_poisoned||h->read_qualified' in em
assert 'c->opcode!=MMC_READ_MULTIPLE_BLOCK' in em and 'probe.blocks=1' in em
assert 'pd10_read_cap(emmc_max_hz,26000000U)' in em and 'h->dma_buf||h->emmc_wide?PD10_SAFE_HZ' not in em
assert 'if(h->dma_poisoned)return; /* quarantined DMA must not be reset */' in em
assert 'if(h->sdio||!d)return 0;' in em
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

# Drive the actual ownership main loop with fake hardware operations. The
# decisions, ordering and `local_after_eject` state are production shell code.
with tempfile.TemporaryDirectory(prefix='pd10-eject-') as td:
    t=Path(td)
    helper=t/'ownership.sh'
    helper.write_text(r'''script=$1; testroot=$2; scenario=$3
set -- --library
. "$script"
LOG=$testroot; SLIDES=$LOG/slides; MP=$LOG/mount; events=$LOG/events; count=0; exported=0; reclaimed=0; attaches=0; phase=0; media_started=0
mkdir -p "$SLIDES" "$MP"
printf 'mock-udc 1\n' > "$LOG/usb-gadget-ready"
BB=mock_bb
mock_bb() {
 if [ "$1" = cat ]; then
  case "$2" in
    /sys/class/udc/mock-udc/state)
     if { [ "$scenario" = unplug ] && [ "$exported" = 1 ]; } || { [ "$scenario" = replug-attach-failed ] && [ "$phase" = 1 ]; }; then echo 'not attached'
     elif [ "$scenario" = suspended ] && [ "$exported" = 1 ]; then echo suspended
     elif [ "$scenario" = wall-charger-powered ]; then echo powered
     else echo configured; fi; return 0;;
    /sys/bus/platform/devices/c1210000.usb/usb_link)
     if [ "$scenario" = unplug ] || { [ "$scenario" = replug-attach-failed ] && [ "$phase" = 1 ]; }; then echo 'READY=1 VBUS=0 LINK=0'
     elif [ "$scenario" = wall-charger-powered ]; then echo 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=2 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=1 DEVCTL=99 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000'
     else echo 'READY=1 VBUS=3 LINK=1'; fi; return 0;;
  esac
 fi
 if [ "$1" = sleep ]; then
  count=$((count+1)); [ "$count" -le 8 ] || { echo TOO_MANY_LOOPS >> "$events"; exit 3; }
  if { [ "$scenario" = attach-failed ] || [ "$scenario" = replug-attach-failed ] || [ "$scenario" = cleanup-pending ]; } && [ "$(cat "$LOG/sd-stage.txt")" = 'PC WAIT / NO LOCAL SCAN' ]; then echo EXPECTED_WAIT >> "$events"; exit 0; fi
  if [ "$scenario" = reclaim-failed ] && [ "$reclaimed" = 1 ]; then echo EXPECTED_RECLAIM_WAIT >> "$events"; exit 0; fi
  if [ "$scenario" = suspended ] && [ "$count" -ge 2 ]; then echo EXPECTED_SUSPEND_WAIT >> "$events"; exit 0; fi
  return 0
 fi
 command "$@"
}
find_sd() { echo 'mmcblk1 00112233445566778899aabbccddeeff'; }
find_udc() { echo mock-udc; }
audio_uptime_seconds() { echo 100; }
lock_writes() { echo LOCK >> "$events"; }
mount_local() { echo MOUNT_RO >> "$events"; mounted=1; marked=1; }
stop_local() { echo STOP_AND_UNMOUNT >> "$events"; mounted=0; }
attach() {
 echo ATTACH >> "$events"; attaches=$((attaches+1))
 [ "$scenario" != attach-failed ] && [ "$scenario" != cleanup-pending ] || return 1
 if [ "$scenario" = replug-attach-failed ] && [ "$attaches" = 2 ]; then return 1; fi
 audio_saved_signature='old exported logs'; audio_next_attempt=999999
 exported=1
}
lun_path() { [ "$scenario" != suspended ] || echo /dev/mmcblk1; }
reclaim() {
 echo RECLAIM >> "$events"; reclaimed=$((reclaimed+1))
 [ "$scenario" != reclaim-failed ] || return 1
 if [ "$scenario" = cleanup-pending ] && [ "$reclaimed" = 1 ]; then return 1; fi
 return 0
}
start_local() {
 # PC ownership can change/delete the old SD copies without changing RAM.
 # Reclaim must invalidate both the signature and the retry deadline.
 [ -z "$audio_saved_signature" ] && [ "$audio_next_attempt" -le 115 ] || { echo STALE_EXPORT_CACHE >> "$events"; exit 4; }
 if [ "$scenario" = replug-attach-failed ]; then
  if [ "$media_started" = 1 ]; then
   printf 'UNPLUG_SESSION=%s\n' "$local_after_eject" >> "$events"; phase=2; return 0
  fi
  echo START_MEDIA >> "$events"; printf 'EJECT_SESSION=%s\n' "$local_after_eject" >> "$events"; media_started=1; phase=1; return 0
 fi
 echo START_MEDIA >> "$events"; printf 'EJECT_SESSION=%s\n' "$local_after_eject" >> "$events"; exit 0
}
main
''')
    for scenario in ('eject','unplug','attach-failed','reclaim-failed','suspended','replug-attach-failed','cleanup-pending','wall-charger-powered'):
        d=t/scenario;d.mkdir()
        result=subprocess.run(['sh',str(helper),str(p/'usb-storage.sh'),str(d),scenario],text=True,capture_output=True,timeout=5)
        assert result.returncode==0,(scenario,result.stdout,result.stderr,(d/'events').read_text() if (d/'events').exists() else '')
        events=(d/'events').read_text().splitlines()
        if scenario=='wall-charger-powered':
            assert 'ATTACH' not in events and events[-3:]==['MOUNT_RO','START_MEDIA','EJECT_SESSION=0'],events
        elif scenario in ('eject','unplug'):
            assert events.count('ATTACH')==1,events
            assert events.index('RECLAIM')<len(events)-1,events
            assert events[-3:]==['MOUNT_RO','START_MEDIA','EJECT_SESSION='+('1' if scenario=='eject' else '0')],events
            assert events.index('STOP_AND_UNMOUNT')<events.index('ATTACH')<events.index('RECLAIM'),events
        elif scenario=='replug-attach-failed':
            assert events.count('ATTACH')==2 and events.count('RECLAIM')==2,events
            assert events.count('START_MEDIA')==1 and events.count('MOUNT_RO')==2,events
            assert 'EJECT_SESSION=1' in events and 'UNPLUG_SESSION=0' in events,events
            assert events[-1]=='EXPECTED_WAIT',events
        else:
            assert 'START_MEDIA' not in events,events
            assert events.count('MOUNT_RO')==1,events
            if scenario=='suspended': assert 'RECLAIM' not in events,events
            if scenario=='cleanup-pending': assert events.count('RECLAIM')==2 and events[-1]=='EXPECTED_WAIT',events
        print('PASS: actual storage owner loop:',scenario,'(mock hardware; exclusive mount/LUN decisions)')

# Execute the actual eMMC qualification and data-clock functions with mock MMIO.
# This is a host logic test, not a physical read at 8 MHz.
def emmc_function(source,name):
    m=re.search(r'^static [^\n]*\b'+re.escape(name)+r'\([^\n]*\)\n\{',source,re.M)
    assert m,name
    start=m.start();end=source.index('\n}',m.end())+2
    return source[start:end]+'\n'
with tempfile.TemporaryDirectory() as td:
    t=Path(td);c=t/'emmc-clock.c';exe=t/'emmc-clock'
    common=r"""
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "pd10-read-policy.h"
#define MMC_READ_SINGLE_BLOCK 17
#define MMC_READ_MULTIPLE_BLOCK 18
#define MMC_DATA_WRITE 1
#define MMC_DATA_READ 2
#define min(a,b) ((a)<(b)?(a):(b))
#define READ_ONCE(x) (x)
#define dev_info(...) ((void)0)
#define dev_warn_ratelimited(...) ((void)0)
struct mmc_host { struct { unsigned clock; } ios; unsigned f_max,actual_clock,max_blk_count; void *card; };
struct scatterlist { unsigned char *buf; };
struct mmc_command { unsigned opcode,arg,flags; int error; };
struct mmc_data { unsigned blksz,blocks,flags,bytes_xfered,sg_len; int error; struct scatterlist *sg; };
struct pd10_host { struct mmc_host *mmc; bool sdio,emmc_wide,dma_poisoned,read_qualified,read_multi,ota_recovery_unlocked,ota_full_unlocked,state_rw; void *dma_buf; unsigned io_limit,hz; int ios_err; unsigned char reference[512],probe_buf[512],buf[16384]; };
static unsigned fail_at,steps,clock_calls,reset_calls,poison_at;
static void sg_init_one(struct scatterlist *s,void *b,unsigned n){assert(n==512);s->buf=b;}
static int clock_set(struct pd10_host*h,unsigned hz){clock_calls++;h->hz=hz;h->mmc->actual_clock=hz;return 0;}
static int recover_host(struct pd10_host*h){(void)h;reset_calls++;return 0;}
static int exec_cmd(struct pd10_host*h,struct mmc_command*c,struct mmc_data*d){
 assert(c->opcode==17&&d->blocks==1&&d->blksz==512&&d->sg_len==1);
 steps++;memset(d->sg->buf,0x5a,512);d->bytes_xfered=512;
 if(h->hz==poison_at){h->dma_poisoned=true;h->ios_err=-EIO;return -EIO;}
 if(h->hz==fail_at)d->sg->buf[0]=0;
 return 0;
}
"""
    main=r"""
int main(void){
 for(int dma=0;dma<2;dma++)for(int wide=0;wide<2;wide++)for(int multi=0;multi<2;multi++){
  struct mmc_host mmc={.ios={8000000},.f_max=8000000,.card=&mmc,.max_blk_count=32};
  struct pd10_host h={.mmc=&mmc,.dma_buf=dma?&mmc:0,.emmc_wide=wide,.hz=1000000,.io_limit=1000000};
  struct mmc_command cmd={.opcode=multi?18:17};struct mmc_data d={.blksz=512,.blocks=multi?8:1,.flags=MMC_DATA_READ};d.bytes_xfered=d.blocks*512;
  memset(h.buf,0x5a,sizeof h.buf);steps=0;fail_at=0;poison_at=0;
  pd10_qualify_reads(&h,&cmd,&d);assert(steps==3&&h.hz==8000000&&h.read_qualified&&h.read_multi);
  d.flags=MMC_DATA_WRITE;assert(!pd10_data_clock(&h,&d)&&h.hz==1000000);
  h.ota_recovery_unlocked=true;assert(!pd10_data_clock(&h,&d)&&h.hz==8000000);
  h.ota_recovery_unlocked=false;assert(!pd10_data_clock(&h,&d)&&h.hz==1000000);
  h.state_rw=true;assert(!pd10_data_clock(&h,&d)&&h.hz==8000000);
  h.state_rw=false;assert(!pd10_data_clock(&h,&d)&&h.hz==1000000);
  d.flags=MMC_DATA_READ;assert(!pd10_data_clock(&h,&d)&&h.hz==8000000);
  h.hz=h.io_limit=1000000;h.read_qualified=h.read_multi=false;fail_at=4000000;steps=0;
  pd10_qualify_reads(&h,&cmd,&d);assert(steps==2&&h.hz==1000000&&h.read_qualified&&!h.read_multi);
  h.hz=h.io_limit=1000000;h.read_qualified=h.read_multi=false;fail_at=0;poison_at=2000000;reset_calls=0;clock_calls=0;
  pd10_qualify_reads(&h,&cmd,&d);assert(h.dma_poisoned&&!reset_calls&&clock_calls==1&&!h.read_multi);
 }
 puts("PASS: actual eMMC read qualification (PIO/DMA, narrow/wide, CMD17/CMD18), mismatch fallback, 1MHz writes and poisoned DMA quarantine");return 0;
}
"""
    c.write_text(common+emmc_function(em,'pd10_downgrade')+emmc_function(em,'pd10_qualify_reads')+emmc_function(em,'pd10_data_clock')+main)
    subprocess.run(['cc','-std=gnu99','-Wall','-Wextra','-Werror','-I',str(p/'module'),str(c),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
