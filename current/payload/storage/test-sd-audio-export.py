#!/usr/bin/env python3
"""Exercise the actual SD export functions with fake USB, mount and block hardware."""
from pathlib import Path
import subprocess, tempfile, shutil, os

# Source the production worker without starting its infinite loop.
SOURCE=Path(__file__).resolve().parents[1]/'usb-storage.sh'
HARNESS=r'''script=$1; root=$2; scenario=$3
set -- --library
. "$script"
LOG=$root/run; MP=$root/card; LUN=$root/lun; PARAM=$root/allow_writes; CIDPARAM=$root/write_cid
mkdir -p "$LOG" "$MP" "$LUN"
: > "$LUN/file"; printf '0\n' > "$PARAM"; : > "$CIDPARAM"
card='mmcblk1 00112233445566778899aabbccddeeff'; mounted=1; mounted_dev=/dev/mmcblk1p1; marked=1; udc=mock; attached=''
state='not attached'; link='READY=1 VBUS=0 DEVICE=1'; audio_saved_signature=''; audio_next_attempt=0; stage=RO; count=0; fake_uptime=100; retry_phase=0
printf 'PD10-LOG-CARD\n' > "$MP/PD10-LOG.OK"
printf 'pcm errno=19\n' > "$LOG/audio-test.txt"
printf 'amplifier errno=5\n' > "$LOG/audio-hardware-test.txt"
printf 'Spotify token endpoint HTTP 400.\n' > "$LOG/spotify-auth.log"
printf 'SECRET' > "$LOG/spotify-token"
printf 'SECRET' > "$LOG/nano-home.conf"
events=$root/events; : > "$events"
case "$scenario" in
 vbus1) link='READY=1 VBUS=1 DEVICE=1';;
 vbus2) link='READY=1 VBUS=2 DEVICE=1';;
 host) state=configured; link='READY=1 VBUS=3 DEVICE=1';;
 vbus3) link='READY=1 VBUS=3 DEVICE=1';;
 suspended) state=suspended;;
 unknown) link='READY=0 VBUS=0 DEVICE=1';;
 enum) state=addressed;;
 lun) printf '/dev/mmcblk1\n' > "$LUN/file";;
 attached) attached=$card;;
 marker) marked=0; rm "$MP/PD10-LOG.OK";;
 empty) rm "$LOG/audio-test.txt" "$LOG/audio-hardware-test.txt" "$LOG/spotify-auth.log";;
 unmounted) mounted=0; stage=NONE;;
esac
BB=mock_bb
mock_bb() {
 case "$1" in
 cat) case "$2" in /sys/class/udc/mock/state) printf '%s\n' "$state";; /sys/bus/platform/devices/c1210000.usb/usb_link) printf '%s\n' "$link";; *) command "$@";; esac;;
 timeout) shift 4; "$@";;
 blockdev) printf 'BLOCK %s %s\n' "$2" "$3" >> "$events"; if [ "$2" = --flushbufs ] && [ "$scenario" = flushfail ]; then return 1; fi;;
 mount) printf 'MOUNT_RW\n' >> "$events"; [ "$scenario" != mountfail ] || return 1; if [ "$scenario" = retry ] && [ "$retry_phase" = 0 ]; then return 1; fi; stage=RW;;
 sync) echo SYNC >> "$events"; [ "$scenario" != syncfail ];;
 sh) # The production bounded copy command has fixed arguments; simulate only
     # the executable name (Termux lacks /bin/busybox), not its data or paths.
     [ "$stage" = RW ] && [ "$(cat "$PARAM")" = 1 ] || return 1
     [ "$2" = -c ] && [ "$4" = pd10 ] || return 1
     echo COPY >> "$events"
     [ "$scenario" != copyfail ] || return 1
     command head -c 65536 "$5" > "$6.tmp" && command mv -f "$6.tmp" "$6" || return 1
     count=$((count+1)); if [ "$scenario" = replug ] && [ "$count" = 1 ]; then state=configured; link='READY=1 VBUS=3 DEVICE=1'; fi;;
 *) command "$@";;
 esac
}
find_sd() { printf '%s\n' "$card"; }
audio_devices_valid() { return 0; }
# Do not read the Android host /proc filesystem. Real target uptime is
# covered by the explicit production function; this mock controls all time.
audio_uptime_seconds() {
 case "$scenario" in
  clockfail) return 1;;
  clockinvalid) printf 'not-a-number\n';;
  *) printf '%s\n' "$fake_uptime";;
 esac
}
gate_locked() { [ "$(cat "$PARAM")" = 0 ]; }
lock_writes() { printf '0\n' > "$PARAM"; echo LOCK >> "$events"; }
lun_path() { cat "$LUN/file"; }
not_mounted() { [ "$mounted" = 0 ]; }
stop_local() {
 if [ "$scenario" = busy ] && [ "$stage" = RO ]; then echo BUSY >> "$events"; return 1; fi
 if [ "$scenario" = unmountfail ] && [ "$stage" = RW ]; then echo UNMOUNT_FAILED >> "$events"; return 1; fi
 printf 'UNMOUNT_%s\n' "$stage" >> "$events"; mounted=0; mounted_dev=''; stage=NONE
}
mount_local() { echo MOUNT_RO >> "$events"; mounted=1; mounted_dev=/dev/mmcblk1p1; stage=RO; }
rc=0; export_audio_logs || rc=$?
printf 'RC=%s\nGATE=%s\nMOUNT=%s\n' "$rc" "$(cat "$PARAM")" "$stage" >> "$events"
if [ "$scenario" = repeat ]; then fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = newlog ]; then printf 'new log\n' > "$LOG/audio-test.txt"; fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = retry ]; then
 retry_phase=1; fake_uptime=114
 export_audio_logs || exit 9
 printf 'BEFORE_RETRY=%s\n' "$(grep -c '^MOUNT_RW$' "$events")" >> "$events"
 fake_uptime=115; export_audio_logs || exit 9
 printf 'FINAL_GATE=%s\nFINAL_MOUNT=%s\n' "$(cat "$PARAM")" "$stage" >> "$events"
fi
'''

def run(source=SOURCE):
    with tempfile.TemporaryDirectory(prefix='pd10-sd-export-') as tmp:
        t=Path(tmp); helper=t/'run.sh';helper.write_text(HARNESS)
        bb=shutil.which('busybox')
        # Optional explicit host shell for portability regression runs.
        shell=[os.environ['PD10_TEST_SHELL']] if os.environ.get('PD10_TEST_SHELL') else ([bb,'sh'] if bb else ['sh'])
        for scenario in ('vbus0','vbus1','vbus2','host','vbus3','suspended','unknown','enum','lun','attached','marker','empty','busy','mountfail','copyfail','syncfail','flushfail','unmountfail','replug','repeat','newlog','clockfail','clockinvalid','unmounted','retry'):
            d=t/scenario;d.mkdir()
            r=subprocess.run(shell+[str(helper),str(source),str(d),scenario],text=True,capture_output=True,timeout=10)
            assert r.returncode==0,(scenario,r.stdout,r.stderr)
            events=(d/'events').read_text().splitlines(); dest=d/'card/PD10-Logs'; status_path=d/'run/sd-audio-export.txt'
            assert status_path.is_file(),(scenario,'no export status',events,r.stdout,r.stderr)
            status=status_path.read_text()
            assert 'GATE=0' in events,(scenario,events)
            if scenario in ('vbus0','vbus1','vbus2','repeat','newlog'):
                assert events.count('MOUNT_RW')==(2 if scenario=='newlog' else 1),(scenario,events,status)
                assert events.index('UNMOUNT_RO')<events.index('MOUNT_RW')<events.index('COPY')<events.index('SYNC')<events.index('UNMOUNT_RW')<events.index('LOCK')<events.index('MOUNT_RO'),events
                assert 'SAVED' in status,status
                assert (dest/'audio-test.txt').read_text()==('new log\n' if scenario=='newlog' else 'pcm errno=19\n')
                assert (dest/'audio-hardware-test.txt').read_text()=='amplifier errno=5\n'
                assert (dest/'spotify-auth.log').read_text()=='Spotify token endpoint HTTP 400.\n'
                assert not (dest/'spotify-token').exists() and not (dest/'nano-home.conf').exists()
            elif scenario=='retry':
                assert events.count('MOUNT_RW')==2 and 'BEFORE_RETRY=1' in events,(events,status)
                assert 'FINAL_GATE=0' in events and 'FINAL_MOUNT=RO' in events and 'SAVED' in status,(events,status)
                assert (dest/'audio-test.txt').read_text()=='pcm errno=19\n'
            elif scenario in ('clockfail','clockinvalid','unmounted'):
                expected={'clockfail':'UPTIME UNAVAILABLE','clockinvalid':'INVALID UPTIME','unmounted':'SD NOT MOUNTED'}[scenario]
                assert expected in status and 'MOUNT_RW' not in events and not dest.exists(),(scenario,events,status)
            elif scenario=='unmountfail':
                assert 'RC=1' in events and 'USB NOT EXPORTED' in status and 'MOUNT_RO' not in events,(events,status)
            elif scenario=='replug':
                assert events.count('COPY')==1 and 'UNMOUNT_RW' in events and 'LOCK' in events and 'MOUNT_RO' not in events,(events,status)
                assert 'RETRY' in status,status
            elif scenario in ('mountfail','copyfail','syncfail','flushfail'):
                assert 'RETRY' in status and 'MOUNT_RO' in events,(events,status)
            else:
                assert 'MOUNT_RW' not in events and not dest.exists() and 'WAIT' in status,(scenario,events,status)
            print('PASS: SD audio export',scenario)

if __name__=='__main__':
    import sys
    run(Path(sys.argv[1]) if len(sys.argv)>1 else SOURCE)
