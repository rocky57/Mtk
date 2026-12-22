"""b158 host tests. Does not require a render node or emulate hardware timing."""
from pathlib import Path
import tempfile, subprocess, os
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d = Path(td)
    exe = d/'test'
    cc = [os.getenv('CC','cc'), '-std=c99','-Wall','-Wextra','-Werror','-Os']
    subprocess.run([*cc, str(root/'gpu/pd10-sgx-test.c'), '-o',exe],check=True)
    assert 'CPU_REFERENCE=PASS' in subprocess.check_output([exe,'--reference'],text=True)
    init = (root/'init').read_text()
    fragment = init[init.index(' sgx_record()'):init.index(' sgx_summary COMPLETE')+len(' sgx_summary COMPLETE')]
    fragment = fragment.replace('/sys/firmware/devicetree/base/gpu@c2060000',str(d/'gpu'))
    fragment = fragment.replace('/bin/pd10-sgx-test',str(d/'probe'))
    fragment = fragment.replace('/lib/pd10/',str(d)+'/')
    fragment = fragment.replace('/sys/bus/platform/devices/',str(d)+'/')
    script = d/'worker'
    script.write_text('''set -e
note() { :; }
lab_load() { :; }
bb() {
 case "$1" in
  dmesg) return 0 ;;
  timeout) shift 4; "$@" ;;
  *) "$@" ;;
 esac
}
BB=bb
BUILD_TAG=b158-test
'''+fragment)
    probe = d/'probe'
    probe.write_text('''#!/bin/sh
case "$1" in
 --stage6) echo STAGE6_RENDER_TEST=$STATE; [ "$STATE" = PASS ] ;;
 --stage7) echo DYNAMIC_TRIANGLES=PASS ;;
 --reference) echo CPU_REFERENCE=PASS ;;
esac
''')
    probe.chmod(0o700)
    for state in ('BLOCKED','FAIL','PASS'):
        if state=='FAIL': (d/'gpu').mkdir()
        logs=d/state
        logs.mkdir()
        subprocess.run(['sh',script],env=dict(os.environ,STATE=state, LOG=str(logs)),check=True)
        for name in ('probe','stage6','stage7','stage8','stage9','performance','memory','summary'):
            assert 'BUILD_TAG=b158-test' in (logs/('sgx-'+name+'.txt')).read_text()
        summary=(logs/'sgx-summary.txt').read_text()
        assert 'STAGE6='+state in summary and 'RENDERER=CPU' in summary,summary
        assert ('DYNAMIC_TRIANGLES=PASS' in (logs/'sgx-stage7.txt').read_text()) == (state=='PASS')
print('PASS: CPU texture reference and GPU report transitions')
