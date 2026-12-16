#!/usr/bin/env python3
import os, subprocess, sys
from pathlib import Path
root=Path(__file__).resolve().parents[1]
os.chdir(root)
checks=[('git diff', ['git','diff','--check']),('staged diff',['git','diff','--cached','--check'])]
for compiler in ('gcc','clang'):
 for test in ('nanonet/test-net.py','nanonet/test-rtc-sync.py','media/test-pcm-owner.py','media/test-pcm-io.py','home/test-wifi-persist.py','home/test-music-ui.py','home/test-music-integration.py','module/test-ncp1851-health.py','native/test-audio-source-profile.py','native/test-audio-clocks.py','native/test-audio-driver.py','native/test-audio-control.py'):
  checks.append((compiler+' '+test,['env','CC='+compiler,'HOSTCC='+compiler,sys.executable,'current/payload/'+test]))
for test in ('network/test-network.py','storage/test-storage.py','storage/test-sd-audio-export.py','media/test-media.py','media/test-media-preflight.py','gpu/test-stock-evidence.py','native/test-audio-profile.py','native/test-resolve-audio.py'):
 checks.append((test,[sys.executable,'current/payload/'+test]))
failed=[]
for name,cmd in checks:
 print('RUN',name,flush=True)
 try: rc=subprocess.run(cmd,timeout=300).returncode
 except (OSError,subprocess.TimeoutExpired) as e: print(e);rc=1
 print('PASS' if rc==0 else 'FAIL',name,flush=True)
 if rc: failed.append(name)
print('Failed:',failed,flush=True)
sys.exit(bool(failed))
