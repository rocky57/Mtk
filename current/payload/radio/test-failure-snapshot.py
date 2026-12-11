#!/usr/bin/env python3
"""Exercise the init failure reporter without mounting or touching devices."""
from pathlib import Path
import shlex
import subprocess
import tempfile

init = Path(__file__).resolve().parents[1] / 'init'
source = init.read_text()
start = source.index('radio_failure_snapshot() {\n')
end = source.index('\n}\n', start) + 3
function = source[start:end]

with tempfile.TemporaryDirectory(prefix='pd10-radio-report-') as directory:
    root = Path(directory)
    kernel = ('Oops: fixture fault header\nPC is at fixture_memcpy\n' +
              ''.join('stack fixture line %03d\n' % i for i in range(160)))
    (root / 'kernel.txt').write_text(kernel)
    (root / 'radio-load.txt').write_text('insmod fixture: terminated\n')
    script = r'''
set -eu
LOG=$1
bb() {
 case "$1" in
  dmesg) cat "$LOG/kernel.txt";;
  cat) shift
       if [ "$1" = /proc/uptime ]; then printf '15.60 4.12\n'; else cat "$@"; fi;;
  mv) shift; mv "$@";;
  *) printf 'Unexpected command: %s\n' "$*" >&2; return 90;;
 esac
}
BB=bb
driver_status_snapshot() {
 test "$1" = radio
 test -r "$LOG/radio-failure.txt"
 test ! -e "$LOG/radio-failure.tmp"
 printf 'fresh post-failure status\n' > "$LOG/driver-status.txt"
}
'''
    subprocess.run(['sh', '-c', script + function + '\nradio_failure_snapshot module-load\n',
                    'test', str(root)], check=True)
    output = (root / 'radio-failure.txt').read_text()
    assert output.startswith('RADIO_FAILURE_PHASE=module-load\nCAPTURE_UPTIME=15.60 4.12\n')
    assert 'insmod fixture: terminated\n' in output
    assert kernel in output, 'first Oops header was truncated from the captured kernel log'
    assert (root / 'driver-status.txt').read_text() == 'fresh post-failure status\n'
    assert 'radio-failure.txt' in (root / 'radio-hif.txt').read_text()
    assert not (root / 'radio-failure.tmp').exists()

# Verify the actual command passed to the bounded CDC writer includes the saved
# trace in full reports, before its shortened rolling dmesg tail.
worker = source[source.index('usb_serial_worker() {'):source.index('\nusb_status_worker &')]
line = next(line for line in worker.splitlines() if '$BB sh -c ' in line)
args = shlex.split(line)
command = args[args.index('-c') + 1]
assert command.index('/run/pd10/radio-failure.txt') < command.index('dmesg |')
assert '/run/pd10/runtime-revision.txt' in command
for phase in ('module-load', 'no-wireless-interface'):
    call = source.index('radio_failure_snapshot ' + phase)
    assert call < source.index('radio_quiesce; return 1', call)
print('PASS: full first fault, loader output and fresh status captured before detach; CDC exports the saved trace')
