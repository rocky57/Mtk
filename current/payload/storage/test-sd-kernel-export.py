#!/usr/bin/env python3
"""Host regression tests for per-boot SD kernel/pstore/runtime log export."""
from pathlib import Path
import os, shutil, subprocess, tempfile

SOURCE = Path(__file__).resolve().parents[1] / 'usb-storage.sh'
HARNESS = r'''script=$1; root=$2; scenario=$3
set -- --library
. "$script"
LOG=$root/run; MP=$root/card; LUN=$root/lun; PARAM=$root/allow_writes; CIDPARAM=$root/write_cid
mkdir -p "$LOG" "$MP" "$LUN"
: > "$LUN/file"; printf '0\n' > "$PARAM"; : > "$CIDPARAM"
card='mmcblk1 00112233445566778899aabbccddeeff'; mounted=1; mounted_dev=/dev/mmcblk1p1; marked=1; udc=mock; attached=''
state='not attached'; link='READY=1 VBUS=0 DEVICE=1'; klog_saved_signature=''; klog_next_attempt=0; stage=RO; count=0; fake_uptime=100
printf 'PD10-LOG-CARD\n' > "$MP/PD10-LOG.OK"
printf '40faea46\n' > "$LOG/boot-id.txt"
printf '[    0.000000] Linux 5.19 boot\n' > "$LOG/kernel-boot.log"
printf '=== console-ramoops-0 ===\nprevious panic\n' > "$LOG/pstore-previous.txt"
printf 'PD10-v32.6-unified: PID1 started\n' > "$LOG/stages.txt"
printf 'SMB LOGS OK: uploaded 5 files\n' > "$LOG/smb-log-status.txt"
printf 'SGX_PROBE_DT=PRESENT\nMMIO_READ=1\n' > "$LOG/sgx-probe.txt"
printf 'KMS_TEST=PASS CONFIRMED=300\n' > "$LOG/sgx-kms.txt"
printf 'MFV_REPORT=1\nFW_RESULT=PASS\n' > "$LOG/mfv-vdec.txt"
printf 'SECRET' > "$LOG/spotify-token"
printf 'SECRET' > "$LOG/nano-home.conf"
printf 'PRIVATE' > "$LOG/spotify-playlists.txt"
printf 'PRIVATE' > "$LOG/music-search.txt"
printf 'KEEP' > "$root/protected"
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
 host) state=configured; link='READY=1 VBUS=3 DEVICE=1';;
 marker) marked=0; rm "$MP/PD10-LOG.OK";;
 bad-boot-id) printf '../escape\n' > "$LOG/boot-id.txt";;
 symlink) rm "$LOG/kernel-boot.log"; ln -s "$LOG/spotify-token" "$LOG/kernel-boot.log";;
 boot-dest-link) mkdir -p "$MP/PD10-Logs" "$root/elsewhere"; ln -s "$root/elsewhere" "$MP/PD10-Logs/boot-40faea46";;
 bounded) head -c 300000 /dev/zero | tr '\000' k > "$LOG/kernel-boot.log";;
esac
BB=mock_bb
mock_bb() {
 case "$1" in
 --list)
     for applet in awk blockdev cat cut head mkdir mount mv readlink rm sh sleep sync tail timeout umount; do
      printf '%s\n' "$applet"
     done;;
 cat) case "$2" in /sys/class/udc/mock/state) printf '%s\n' "$state";; /sys/bus/platform/devices/c1210000.usb/usb_link) printf '%s\n' "$link";; *) command "$@";; esac;;
 timeout) shift 4; "$@";;
 blockdev) printf 'BLOCK %s %s\n' "$2" "$3" >> "$events";;
 mount) printf 'MOUNT_RW\n' >> "$events"; stage=RW;;
 sync) echo SYNC >> "$events";;
 sh)
     [ "$stage" = RW ] && [ "$(cat "$PARAM")" = 1 ] || return 1
     [ "$2" = -c ] && [ "$4" = pd10 ] || return 1
     printf 'COPY %s\n' "${5##*/}" >> "$events"
     copy_command=$(printf '%s\n' "$3" | sed 's@/bin/busybox@"$PD10_TEST_BUSYBOX"@g') || return 1
     PD10_TEST_BUSYBOX="$root/busybox" sh -c "$copy_command" "$4" "$5" "$6" "$7" || return 1
     count=$((count+1)); if [ "$scenario" = replug ] && [ "$count" = 1 ]; then state=configured; link='READY=1 VBUS=3 DEVICE=1'; fi;;
 awk|cut|head|mkdir|mv|readlink|rm|sleep|tail) command "$@";;
 *) printf '%s: applet not found\n' "$1" >&2; exit 127;;
 esac
}
find_sd() { printf '%s\n' "$card"; }
audio_devices_valid() { return 0; }
audio_uptime_seconds() { printf '%s\n' "$fake_uptime"; }
gate_locked() { [ "$(cat "$PARAM")" = 0 ]; }
lock_writes() { printf '0\n' > "$PARAM"; echo LOCK >> "$events"; }
lun_path() { cat "$LUN/file"; }
not_mounted() { [ "$mounted" = 0 ]; }
stop_local() { printf 'UNMOUNT_%s\n' "$stage" >> "$events"; mounted=0; mounted_dev=''; stage=NONE; }
mount_local() { echo MOUNT_RO >> "$events"; mounted=1; mounted_dev=/dev/mmcblk1p1; stage=RO; }
rc=0; export_kernel_logs || rc=$?
printf 'RC=%s\nGATE=%s\nMOUNT=%s\n' "$rc" "$(cat "$PARAM")" "$stage" >> "$events"
if [ "$scenario" = repeat ]; then fake_uptime=115; export_kernel_logs || exit 9; fi
if [ "$scenario" = growing ]; then printf '[   15.000000] SGX531 probe OK\n' >> "$LOG/kernel-boot.log"; fake_uptime=115; export_kernel_logs || exit 9; fi
'''

with tempfile.TemporaryDirectory(prefix='pd10-klog-export-') as tmp:
    t = Path(tmp)
    helper = t / 'run.sh'
    helper.write_text(HARNESS)
    bb = shutil.which('busybox')
    shell = [os.environ['PD10_TEST_SHELL']] if os.environ.get('PD10_TEST_SHELL') else ([bb, 'sh'] if bb else ['sh'])
    for scenario in ('normal', 'repeat', 'growing', 'bad-boot-id', 'bounded', 'host', 'marker', 'symlink', 'boot-dest-link', 'replug'):
        d = t / scenario
        d.mkdir()
        r = subprocess.run(shell + [str(helper), str(SOURCE), str(d), scenario], text=True, capture_output=True, timeout=10)
        assert r.returncode == 0, (scenario, r.stdout, r.stderr)
        events = (d / 'events').read_text().splitlines()
        status = (d / 'run/sd-kernel-export.txt').read_text()
        assert 'GATE=0' in events, (scenario, events)
        assert (d / 'protected').read_text() == 'KEEP'
        if scenario in ('normal', 'repeat', 'growing', 'bad-boot-id', 'bounded'):
            tag = 'unknown' if scenario == 'bad-boot-id' else '40faea46'
            dest = d / 'card/PD10-Logs' / f'boot-{tag}'
            assert events.count('MOUNT_RW') == (2 if scenario == 'growing' else 1), (scenario, events, status)
            copy_events = [e for e in events if e.startswith('COPY ')]
            assert events.index('UNMOUNT_RO') < events.index('MOUNT_RW') < events.index(copy_events[0]) < events.index('SYNC') < events.index('UNMOUNT_RW') < events.index('LOCK') < events.index('MOUNT_RO'), events
            assert copy_events.index('COPY sgx-probe.txt') < copy_events.index('COPY kernel-boot.log'), copy_events
            assert copy_events.index('COPY smb-log-status.txt') < copy_events.index('COPY kernel-boot.log'), copy_events
            assert f'SAVED SD/PD10-Logs/boot-{tag}' in status, status
            assert {x.name for x in dest.iterdir()} == {'kernel-boot.log', 'pstore-previous.txt', 'stages.txt', 'smb-log-status.txt', 'sgx-probe.txt', 'sgx-kms.txt', 'mfv-vdec.txt'}
            assert (dest / 'sgx-kms.txt').read_text() == 'KMS_TEST=PASS CONFIRMED=300\n'
            assert (dest / 'pstore-previous.txt').read_text() == '=== console-ramoops-0 ===\nprevious panic\n'
            if scenario == 'bounded':
                assert (dest / 'kernel-boot.log').read_bytes() == b'k' * 262144
            elif scenario == 'growing':
                assert 'SGX531 probe OK' in (dest / 'kernel-boot.log').read_text()
            snapshot = d / 'run/.sd-klog-snapshot'
            assert snapshot.stat().st_mode & 0o777 == 0o700
            assert all(x.stat().st_mode & 0o777 == 0o600 for x in snapshot.iterdir())
        elif scenario == 'replug':
            assert any(e.startswith('COPY ') for e in events) and 'UNMOUNT_RW' in events and 'LOCK' in events and 'MOUNT_RO' not in events, events
            assert 'RETRY' in status, status
        else:
            assert 'MOUNT_RW' not in events or scenario == 'boot-dest-link', (scenario, events, status)
            if scenario == 'boot-dest-link':
                assert not list((d / 'elsewhere').iterdir()), 'followed boot destination symlink'
            else:
                assert not (d / 'card/PD10-Logs').exists(), (scenario, status)
        print('PASS: SD kernel export', scenario)
