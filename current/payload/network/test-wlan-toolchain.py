#!/usr/bin/env python3
"""Offline regression for Dockerfile.wlan shell wiring, not an ARM/container build."""
import os, shlex, shutil, subprocess, tempfile
from pathlib import Path
p=Path(__file__).resolve().parents[1]
bash=shutil.which('bash')
assert bash, 'bash is required'
header='#!'+os.path.abspath(bash)+'\n'
build_source=(p/'network/build-wifi.sh').read_text()
assert build_source.index('python3 \"$tools/test-wpa-config.py\"') < build_source.index('make -j')
assert 'COPY network/test-wpa-config.py network/wifi-service.sh /tmp/pd10-wifi-tests/' in (p/'Dockerfile.wlan').read_text()
run_lines=[s[4:] for s in (p/'Dockerfile.wlan').read_text().splitlines() if s.startswith('RUN ')]
assert len(run_lines)==1
run=run_lines[0]
assert 'bash /tmp/pd10-enable-debian-sources.sh /etc/apt &&' in run
assert 'bash /tmp/pd10-build-wifi.sh /opt/pd10-wlan-armhf &&' in run
for bad in (True, False):
 with tempfile.TemporaryDirectory() as td:
  root=Path(td)
  for name in ('etc/apt/sources.list.d','tmp','opt','lib/firmware','var/lib/apt/lists','bin'):
   (root/name).mkdir(parents=True,exist_ok=True)
  apt=root/'etc/apt/sources.list.d/debian.sources'
  orig='Types: deb\nURIs: http://deb.debian.org/debian\nSuites: bookworm\nComponents: main\nSigned-By: /usr/share/keyrings/debian-archive-keyring.gpg\n'
  apt.write_text(orig)
  shutil.copyfile(p/'enable-debian-sources.sh',root/'tmp/pd10-enable-debian-sources.sh')
  # The apt and ARM-build commands are replaced by strict offline stubs.
  apt_stub=root/'bin/apt-get'
  apt_stub.write_text(header+'''set -euo pipefail\ngrep -qx 'Types: deb deb-src' "$TEST_APT"\ncase "$*" in 'update -qq'|'install -y --no-install-recommends libnl-3-dev:armhf libnl-genl-3-dev:armhf wireless-regdb') ;; *) exit 88;; esac\n''')
  apt_stub.chmod(0o755)
  build=root/'tmp/pd10-build-wifi.sh'
  build.write_text(header+'''set -euo pipefail\n[[ $# == 1 && "$1" == "$TEST_OUT" ]]\nmkdir -p "$1"\ncd "$1"\nprintf 'fixture only\\n' > wpa_supplicant\nsha256sum wpa_supplicant > SHA256SUMS-wifi\n''')
  for name in ('regulatory.db','regulatory.db.p7s'):
   (root/'lib/firmware'/name).write_text('fixture '+name)
  (root/'var/lib/apt/lists/fixture').touch()
  cmd=run
  if bad: cmd=cmd.replace('enable-debian-sources.sh /etc/apt &&','enable-debian-sources.sh &&')
  import re
  paths=('/tmp/pd10-enable-debian-sources.sh','/tmp/pd10-build-wifi.sh','/etc/apt','/opt/pd10-wlan-armhf','/lib/firmware/regulatory.db.p7s','/lib/firmware/regulatory.db','/var/lib/apt/lists')
  cmd=re.sub('|'.join(map(re.escape,paths)),lambda m:str(root/m.group(0).lstrip('/')),cmd)
  env=dict(os.environ,PATH=str(root/'bin')+':'+os.environ['PATH'],TEST_APT=str(apt),TEST_OUT=str(root/'opt/pd10-wlan-armhf'))
  proc=subprocess.run(['sh','-c',cmd],env=env,text=True,capture_output=True)
  if bad:
   assert proc.returncode==2 and 'Usage: enable-debian-sources.sh APT_DIRECTORY' in proc.stderr,(proc.returncode,proc.stdout,proc.stderr)
   assert not (root/'opt/pd10-wlan-armhf').exists()
  else:
   assert proc.returncode==0,(proc.returncode,proc.stdout,proc.stderr)
   assert apt.read_text()==orig.replace('Types: deb\n','Types: deb deb-src\n')
   subprocess.run(['sha256sum','-c','SHA256SUMS-wifi'],cwd=root/'opt/pd10-wlan-armhf',check=True)
   assert not (root/'var/lib/apt/lists/fixture').exists()
   assert not (root/'tmp/pd10-enable-debian-sources.sh').exists()
print('PASS: reproduced missing APT_DIRECTORY failure; corrected Dockerfile WLAN RUN completes with real source helper, offline apt/build stubs, and checksums')
