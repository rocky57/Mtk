#!/usr/bin/env python3
"""Exercise the init reporters and their actual CDC command on a fake filesystem."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

PAYLOAD = Path(__file__).resolve().parents[1]
source = (PAYLOAD / 'init').read_text()


def function(name):
    start = source.index(name + '() {\n')
    end = source.index('\n}\n', start) + 3
    return source[start:end]


with tempfile.TemporaryDirectory(prefix='pd10-live-diagnostics-') as directory:
    root = Path(directory)
    logs = root / 'run/pd10'
    logs.mkdir(parents=True)
    kernel = root / 'kernel.txt'
    early = ('WARNING: fixture cfg80211 probe warning\n'
             'Call trace: fixture wiphy_new_nm\n' +
             ''.join('early stack fixture %03d\n' % i for i in range(160)))
    kernel.write_text(early)
    uptime = root / 'proc/uptime'
    uptime.parent.mkdir()
    uptime.write_text('20.35 9.00\n')
    module_state = root / 'sys/module/wlan_mt6620/initstate'
    module_state.parent.mkdir(parents=True)
    module_state.write_text('coming\n')
    for path, data in {
        'runtime-revision.txt': 'RUNTIME_REVISION=v32.6-r3\n',
        'driver-status.txt': 'WLAN_MODULE_INITSTATE=ABSENT\n',
        'wlan-status.txt': 'WLAN failed, attempt=5 exit=19\n',
        'wlan-first-failure.txt': 'first-sanitized-error attempt=1 exit=19\n',
        'wlan-supplicant.txt': 'last-sanitized-error attempt=5 exit=19\n',
        'wlan-supplicant.previous.txt': 'previous-sanitized-error attempt=4\n',
        'wlan-events.txt': 'event=retry-limit failures=5\n',
        'wlan-worker.txt': 'worker-fixture-diagnostic\n',
        'radio-failure.txt': 'retained-radio-failure-fixture\n',
        'audio-state.txt': 'AUDIO FILES=2 PCM=absent\n',
        'photo-status.txt': 'Photo ready in RAM\n',
        'photo-state.txt': 'PHOTO SEEN=2 DECODED=1 FAILED=1\n',
        'photo-display.txt': 'PHOTO DISPLAY MODE=day VISIBLE=1\n',
        'photo-copy.txt': 'PHOTO DECODE reason=invalid-header\n',
        'wpa.conf': 'ssid="private-ssid"\npsk="private-password"\n',
        'unrelated-secret.txt': 'must-not-export\n',
    }.items():
        (logs / path).write_text(data)

    # This shim provides dmesg and stty, without any real device access.
    # The inventory itself is the production script with its fixture root.
    shim = root / 'busybox-fixture'
    shell = shutil.which('sh')
    assert shell, 'Host sh is required for reporter fixtures'
    shim.write_text('#!' + shell + '\n' + '''
case "$1" in
 dmesg) cat "$PD10_TEST_ROOT/kernel.txt"; exit;;
 stty) exit 0;;
 cat) shift
      if [ "${1:-}" = /proc/uptime ]; then cat "$PD10_TEST_ROOT/proc/uptime"; else cat "$@"; fi
      exit;;
 timeout) shift 4; exec "$@";;
 sh) shift
     if [ "${1:-}" = /bin/pd10-driver-status.sh ]; then
      shift; exec sh "$PD10_TEST_PAYLOAD/gpu/pd10-driver-status.sh" "$@"
     fi
     exec sh "$@";;
esac
exec "$@"
''')
    shim.chmod(0o755)
    env = os.environ | {'PD10_TEST_ROOT': str(root),
                       'PD10_TEST_PAYLOAD': str(PAYLOAD),
                       'PD10_STATUS_ROOT': str(root)}
    harness = 'set -eu\nLOG=$1\nBB=$2\n'
    reporters = function('kernel_radio_probe_snapshot') + '\n' + function('driver_status_snapshot')
    subprocess.run(['sh', '-c', harness + reporters +
                    '\nkernel_radio_probe_snapshot module-loaded\ndriver_status_snapshot usb\n',
                    'test', str(logs), str(shim)], env=env, check=True)
    assert early in (logs / 'kernel-radio-probe.txt').read_text()
    assert 'WLAN_MODULE_INITSTATE=coming' in (logs / 'driver-status.txt').read_text()

    # Hundreds of later CMD53 lines used to hide the original WARN. A newer
    # live snapshot must also replace the pre-radio module state.
    kernel.write_text(''.join('later CMD53 fixture %03d\n' % i for i in range(500)))
    uptime.write_text('380.00 90.00\n')
    module_state.write_text('live\n')
    subprocess.run(['sh', '-c', harness + function('driver_status_snapshot') +
                    '\ndriver_status_snapshot usb\n', 'test', str(logs), str(shim)],
                   env=env, check=True)
    live = (logs / 'driver-status.txt').read_text()
    assert 'WLAN_MODULE_INITSTATE=live' in live
    assert 'SNAPSHOT_UPTIME_SECONDS=380.00' in live
    assert not list(logs.glob('*.tmp'))

    worker = function('usb_serial_worker')
    command_line = next(line for line in worker.splitlines() if '$BB sh -c ' in line)
    args = shlex.split(command_line)
    command = args[args.index('-c') + 1]
    capture = root / 'cdc.txt'
    command = (command.replace('/bin/busybox', shlex.quote(str(shim)))
               .replace('/run/pd10', str(logs))
               .replace('/sys/', str(root / 'sys') + '/')
               .replace('/dev/ttyGS0', str(capture)))
    subprocess.run(['sh', '-c', command, 'pd10', 'full'], env=env, check=True)
    output = capture.read_text()
    for expected in ('RUNTIME_REVISION=v32.6-r3', early, 'later CMD53 fixture 499',
                     'WLAN_MODULE_INITSTATE=live', 'SNAPSHOT_UPTIME_SECONDS=380.00',
                     'first-sanitized-error', 'last-sanitized-error',
                     'previous-sanitized-error', 'event=retry-limit failures=5',
                     'worker-fixture-diagnostic', 'retained-radio-failure-fixture',
                     'AUDIO FILES=2 PCM=absent', 'Photo ready in RAM',
                     'PHOTO SEEN=2 DECODED=1 FAILED=1',
                     'PHOTO DISPLAY MODE=day VISIBLE=1',
                     'PHOTO DECODE reason=invalid-header'):
        assert expected in output, expected
    for forbidden in ('private-ssid', 'private-password', 'must-not-export'):
        assert forbidden not in output
    subprocess.run(['sh', '-c', command, 'pd10', 'brief'], env=env, check=True)
    brief = capture.read_text()
    assert 'WLAN failed, attempt=5 exit=19' in brief
    assert 'PHOTO DISPLAY MODE=day VISIBLE=1' in brief
    assert 'AUDIO FILES=2 PCM=absent' in brief
    assert 'PHOTO DECODE reason=invalid-header' not in brief
    assert 'first-sanitized-error' not in brief
    assert early not in brief

# The worker inherits functions at fork time, so refresh must be defined first.
assert source.index('driver_status_snapshot() {') < source.index('\nusb_serial_worker &')
assert worker.index('driver_status_snapshot usb') < worker.index('$BB timeout')
assert 'Historical startup hardware report' in function('unified_snapshot')
assert 'CAPTURE_UPTIME=' in function('unified_snapshot')
print('PASS: live inventory refresh, complete retained probe warning, actual CDC full/brief command, sanitized WLAN files, no config export, historical startup label')
