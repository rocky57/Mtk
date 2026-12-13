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
    assert 'run_media 35 "$MEDIA" mp3-test' in media
    assert 'run_media 90 "$MEDIA" photo' in media
    assert 'photo_rc' in media and 'photo_state' in media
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
    else echo configured; fi; return 0;;
   /sys/bus/platform/devices/c1210000.usb/usb_link)
    if [ "$scenario" = unplug ] || { [ "$scenario" = replug-attach-failed ] && [ "$phase" = 1 ]; }; then echo 'READY=1 VBUS=0 LINK=0'; else echo 'READY=1 VBUS=3 LINK=1'; fi; return 0;;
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
lock_writes() { echo LOCK >> "$events"; }
mount_local() { echo MOUNT_RO >> "$events"; mounted=1; marked=1; }
stop_local() { echo STOP_AND_UNMOUNT >> "$events"; mounted=0; }
attach() {
 echo ATTACH >> "$events"; attaches=$((attaches+1))
 [ "$scenario" != attach-failed ] && [ "$scenario" != cleanup-pending ] || return 1
 if [ "$scenario" = replug-attach-failed ] && [ "$attaches" = 2 ]; then return 1; fi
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
    for scenario in ('eject','unplug','attach-failed','reclaim-failed','suspended','replug-attach-failed','cleanup-pending'):
        d=t/scenario;d.mkdir()
        result=subprocess.run(['sh',str(helper),str(p/'usb-storage.sh'),str(d),scenario],text=True,capture_output=True,timeout=5)
        assert result.returncode==0,(scenario,result.stdout,result.stderr,(d/'events').read_text() if (d/'events').exists() else '')
        events=(d/'events').read_text().splitlines()
        if scenario in ('eject','unplug'):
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
