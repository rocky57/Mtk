#!/usr/bin/env python3
"""Actual SD export functions with fake hardware and a restricted BusyBox ABI.

The target lacks cksum. Do not silently let an unmodelled applet use a GNU
host command: that was why the previous regression suite missed the failure.
Only hardware operations and the copy subprocess's executable path are mocked.
"""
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
printf 'TEST=pcm\nSTATE=done\n' > "$LOG/audio-test-result.txt"
printf 'TEST=pcm\nRESULT=SILENT\n' > "$LOG/audio-observation.txt"
printf 'Spotify token endpoint HTTP 400.\n' > "$LOG/spotify-auth.log"
printf 'SECRET' > "$LOG/spotify-token"
printf 'SECRET' > "$LOG/nano-home.conf"
printf 'PRIVATE PLAYLIST' > "$LOG/spotify-playlists.txt"
printf 'PRIVATE SEARCH' > "$LOG/music-search.txt"
printf 'KEEP' > "$root/protected"
# Execute the production copy body, changing only the unavailable absolute
# BusyBox executable. The shim rejects every unmodelled applet.
cat > "$root/busybox" <<'PD10_TEST_BUSYBOX_EOF'
#!/bin/sh
case "$1" in
 head|mv) exec "$@";;
 *) printf '%s: applet not found (copy ABI)\n' "$1" >&2; exit 127;;
esac
PD10_TEST_BUSYBOX_EOF
chmod 700 "$root/busybox"
events=$root/events; : > "$events"
case "$scenario" in
 matrix) printf 'MATRIX_BEGIN DEVICE=D3 SIGNAL=SILENCE\n' > "$LOG/audio-test-matrix.txt"
         printf 'MATRIX_RESULT DEVICE=D4 SIGNAL=MONO_440 RC=0\n' > "$LOG/audio-matrix-results.txt";;
 variants) for variant in src2-late src2-settled left right; do printf "profile=%s\n" "$variant" > "$LOG/audio-test-$variant.txt"; done; printf 'SGX_PROBE_DT=PRESENT\nMMIO_READ=1\n' > "$LOG/sgx-probe.txt";;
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
 empty) rm "$LOG/audio-test.txt" "$LOG/audio-hardware-test.txt" "$LOG/audio-test-result.txt" "$LOG/audio-observation.txt" "$LOG/spotify-auth.log";;
 unmounted) mounted=0; stage=NONE;;
 symlink) rm "$LOG/audio-test.txt"; ln -s "$LOG/spotify-token" "$LOG/audio-test.txt";;
 sgx-symlink) ln -s "$LOG/spotify-token" "$LOG/sgx-probe.txt";;
 brokenlink) rm "$LOG/audio-test.txt"; ln -s "$root/absent" "$LOG/audio-test.txt";;
 fifo) rm "$LOG/audio-test.txt"; mkfifo "$LOG/audio-test.txt";;
 source-dir) rm "$LOG/audio-test.txt"; mkdir "$LOG/audio-test.txt";;
 snapshot-link) mkdir "$root/elsewhere"; ln -s "$root/elsewhere" "$LOG/.sd-audio-snapshot";;
 snapshot-file-link) mkdir "$LOG/.sd-audio-snapshot"; ln -s "$root/protected" "$LOG/.sd-audio-snapshot/audio-test.txt";;
 bounded|tail-change) head -c 70000 /dev/zero | tr '\000' x > "$LOG/audio-test.txt";;
 destination-link) mkdir "$root/elsewhere"; ln -s "$root/elsewhere" "$MP/PD10-Logs";;
 destination-file) printf 'KEEP' > "$MP/PD10-Logs";;
 file-link) mkdir "$MP/PD10-Logs"; ln -s "$root/protected" "$MP/PD10-Logs/audio-test.txt";;
 temporary-link) mkdir "$MP/PD10-Logs"; ln -s "$root/protected" "$MP/PD10-Logs/audio-test.txt.tmp";;
 file-dir) mkdir -p "$MP/PD10-Logs/audio-test.txt";;
esac
BB=mock_bb
mock_bb() {
 case "$1" in
 --list)
     [ "$scenario" != applet-list-fail ] || return 1
     for applet in awk blockdev cat cut head mkdir mount mv readlink rm sh sleep sync tail timeout umount; do
      [ "$scenario" = "missing-$applet" ] || printf '%s\n' "$applet"
     done;;
 cat) case "$2" in /sys/class/udc/mock/state) printf '%s\n' "$state";; /sys/bus/platform/devices/c1210000.usb/usb_link) printf '%s\n' "$link";; *) command "$@";; esac;;
 head)
     case "$4" in "$LOG"/*)
      printf 'RAM_READ %s %s\n' "$3" "${4##*/}" >> "$events"
      if [ "$scenario" = readfail ] && [ "$4" = "$LOG/audio-test.txt" ]; then printf 'partial'; return 1; fi;;
     esac
     command "$@";;
 timeout) shift 4; "$@";;
 blockdev) printf 'BLOCK %s %s\n' "$2" "$3" >> "$events"; if [ "$2" = --flushbufs ] && [ "$scenario" = flushfail ]; then return 1; fi;;
 mount)
     printf 'MOUNT_RW\n' >> "$events"; [ "$scenario" != mountfail ] || return 1
     if [ "$scenario" = retry ] && [ "$retry_phase" = 0 ]; then return 1; fi
     if [ "$scenario" = source-changed ]; then printf 'changed during copy\n' > "$LOG/audio-test.txt"; fi
     if [ "$scenario" = source-aba ]; then : > "$LOG/audio-test.txt"; fi
     stage=RW;;
 sync) echo SYNC >> "$events"; [ "$scenario" != syncfail ];;
 sh) # The production bounded copy command has fixed arguments; simulate only
     # the executable name (Termux lacks /bin/busybox), not its data or paths.
     [ "$stage" = RW ] && [ "$(cat "$PARAM")" = 1 ] || return 1
     [ "$2" = -c ] && [ "$4" = pd10 ] || return 1
     echo COPY >> "$events"
     [ "$scenario" != copyfail ] || return 1
     copy_command=$(printf '%s\n' "$3" | sed 's@/bin/busybox@"$PD10_TEST_BUSYBOX"@g') || return 1
     PD10_TEST_BUSYBOX="$root/busybox" sh -c "$copy_command" "$4" "$5" "$6" || return 1
     if [ "$scenario" = source-aba ] && [ "${5##*/}" = audio-test.txt ]; then printf 'pcm errno=19\n' > "$LOG/audio-test.txt"; fi
     count=$((count+1)); if [ "$scenario" = replug ] && [ "$count" = 1 ]; then state=configured; link='READY=1 VBUS=3 DEVICE=1'; fi;;
 awk|cut|mkdir|mv|readlink|rm|sleep|tail) command "$@";;
 *) printf '%s: applet not found (restricted target ABI)\n' "$1" >&2; return 127;;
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
if [ "$scenario" = same-size ]; then printf 'pcm errno=20\n' > "$LOG/audio-test.txt"; fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = newline ]; then printf 'pcm errno=19\n\n' > "$LOG/audio-test.txt"; fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = tail-change ]; then printf 'beyond the exported limit\n' >> "$LOG/audio-test.txt"; fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = source-changed ]; then fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = source-aba ]; then fake_uptime=115; export_audio_logs || exit 9; fi
if [ "$scenario" = readfail ]; then fake_uptime=114; export_audio_logs || exit 9; fi
if [ "$scenario" = retry ]; then
 retry_phase=1; fake_uptime=114
 export_audio_logs || exit 9
 printf 'BEFORE_RETRY=%s\n' "$(grep -c '^MOUNT_RW$' "$events")" >> "$events"
 fake_uptime=115; export_audio_logs || exit 9
 printf 'FINAL_GATE=%s\nFINAL_MOUNT=%s\n' "$(cat "$PARAM")" "$stage" >> "$events"
fi
'''

def run(source=SOURCE):
    with tempfile.TemporaryDirectory(prefix='pd10 sd export-') as tmp:
        t=Path(tmp); helper=t/'run.sh';helper.write_text(HARNESS)
        bb=shutil.which('busybox')
        # Optional explicit host shell for portability regression runs.
        shell=[os.environ['PD10_TEST_SHELL']] if os.environ.get('PD10_TEST_SHELL') else ([bb,'sh'] if bb else ['sh'])
        successful={'matrix','variants','vbus0','vbus1','vbus2','repeat','newlog','same-size','newline','bounded','tail-change','source-changed','source-aba'}
        double_write={'newlog','same-size','newline','source-changed'}
        unsafe_sources={'symlink','sgx-symlink','brokenlink','fifo','source-dir'}
        unsafe_destinations={'destination-link','destination-file','file-link','temporary-link','file-dir'}
        missing_tools={'missing-head','missing-timeout','missing-blockdev','applet-list-fail'}
        scenarios=('matrix','variants','vbus0','vbus1','vbus2','host','vbus3','suspended','unknown','enum','lun','attached','marker','empty','busy','mountfail','copyfail','syncfail','flushfail','unmountfail','replug','repeat','newlog','clockfail','clockinvalid','unmounted','retry','same-size','newline','bounded','tail-change','source-changed','source-aba','readfail','snapshot-link','snapshot-file-link',*sorted(unsafe_sources),*sorted(unsafe_destinations),*sorted(missing_tools))
        for scenario in scenarios:
            d=t/scenario;d.mkdir()
            r=subprocess.run(shell+[str(helper),str(source),str(d),scenario],text=True,capture_output=True,timeout=10)
            assert r.returncode==0,(scenario,r.stdout,r.stderr)
            events=(d/'events').read_text().splitlines(); dest=d/'card/PD10-Logs'; status_path=d/'run/sd-audio-export.txt'
            assert status_path.is_file(),(scenario,'no export status',events,r.stdout,r.stderr)
            status=status_path.read_text()
            assert 'GATE=0' in events,(scenario,events)
            assert 'applet not found' not in r.stderr,(scenario,r.stderr,status)
            assert (d/'protected').read_text()=='KEEP',(scenario,'destination escaped')
            assert all(e.startswith('RAM_READ 65536 ') for e in events if e.startswith('RAM_READ ')),(scenario,events)
            if scenario in successful:
                assert events.count('MOUNT_RW')==(2 if scenario in double_write else 1),(scenario,events,status)
                assert events.index('UNMOUNT_RO')<events.index('MOUNT_RW')<events.index('COPY')<events.index('SYNC')<events.index('UNMOUNT_RW')<events.index('LOCK')<events.index('MOUNT_RO'),events
                assert 'SAVED' in status,status
                expected={'newlog':'new log\n','same-size':'pcm errno=20\n','newline':'pcm errno=19\n\n','source-changed':'changed during copy\n'}
                if scenario in ('bounded','tail-change'):
                    assert (dest/'audio-test.txt').read_bytes()==b'x'*65536
                else:
                    assert (dest/'audio-test.txt').read_text()==expected.get(scenario,'pcm errno=19\n')
                assert (dest/'audio-hardware-test.txt').read_text()=='amplifier errno=5\n'
                assert (dest/'audio-test-result.txt').read_text()=='TEST=pcm\nSTATE=done\n'
                assert (dest/'audio-observation.txt').read_text()=='TEST=pcm\nRESULT=SILENT\n'
                assert (dest/'spotify-auth.log').read_text()=='Spotify token endpoint HTTP 400.\n'
                expected_names={'audio-test.txt','audio-hardware-test.txt','audio-test-result.txt','audio-observation.txt','spotify-auth.log'}
                if scenario=='matrix':
                    expected_names.update({'audio-test-matrix.txt','audio-matrix-results.txt'})
                    assert (dest/'audio-matrix-results.txt').read_text()=='MATRIX_RESULT DEVICE=D4 SIGNAL=MONO_440 RC=0\n'
                    assert (dest/'audio-test-matrix.txt').read_text()=='MATRIX_BEGIN DEVICE=D3 SIGNAL=SILENCE\n'
                    print('PASS: SD snapshot includes a partial audio matrix log')
                if scenario=='variants':
                    for variant in ('src2-late','src2-settled','left','right'):
                        name='audio-test-'+variant+'.txt';expected_names.add(name)
                        assert (dest/name).read_text()=='profile='+variant+'\n'
                    expected_names.add('sgx-probe.txt')
                    assert (dest/'sgx-probe.txt').read_text()=='SGX_PROBE_DT=PRESENT\nMMIO_READ=1\n'
                assert {x.name for x in dest.iterdir()}==expected_names
                snapshot=d/'run/.sd-audio-snapshot'
                assert snapshot.stat().st_mode & 0o777==0o700
                assert all(x.stat().st_mode & 0o777==0o600 for x in snapshot.iterdir())
            elif scenario=='retry':
                assert events.count('MOUNT_RW')==2 and 'BEFORE_RETRY=1' in events,(events,status)
                assert 'FINAL_GATE=0' in events and 'FINAL_MOUNT=RO' in events and 'SAVED' in status,(events,status)
                assert (dest/'audio-test.txt').read_text()=='pcm errno=19\n'
            elif scenario in ('clockfail','clockinvalid','unmounted'):
                expected={'clockfail':'UPTIME UNAVAILABLE','clockinvalid':'INVALID UPTIME','unmounted':'SD NOT MOUNTED'}[scenario]
                assert expected in status and 'MOUNT_RW' not in events and not dest.exists(),(scenario,events,status)
            elif scenario in unsafe_sources:
                bad_name='sgx-probe.txt' if scenario=='sgx-symlink' else 'audio-test.txt'
                assert ('INVALID RAM LOG '+bad_name) in status and 'MOUNT_RW' not in events and not dest.exists(),(scenario,events,status)
            elif scenario.startswith('snapshot-'):
                assert 'WAIT' in status and 'SNAPSHOT' in status and 'MOUNT_RW' not in events and not dest.exists(),(scenario,events,status)
                if scenario=='snapshot-link':
                    assert not list((d/'elsewhere').iterdir()),'followed RAM directory link'
            elif scenario in missing_tools:
                assert 'BUSYBOX APPLET' in status and 'MOUNT_RW' not in events and not dest.exists(),(scenario,events,status)
                if scenario.startswith('missing-'):
                    assert scenario.removeprefix('missing-') in status,(scenario,status)
            elif scenario=='readfail':
                assert 'RAM LOG READ OR TIMEOUT audio-test.txt' in status and 'MOUNT_RW' not in events and not dest.exists(),(events,status)
                assert events.count('RAM_READ 65536 audio-test.txt')==1,(events,'failed RAM read bypassed retry backoff')
            elif scenario in unsafe_destinations:
                assert 'RETRY' in status and 'MOUNT_RO' in events and 'COPY' not in events,(scenario,events,status)
                if scenario=='destination-link':
                    assert not list((d/'elsewhere').iterdir()),'followed destination directory link'
                if scenario=='destination-file':
                    assert dest.read_text()=='KEEP','overwrote unexpected directory file'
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
