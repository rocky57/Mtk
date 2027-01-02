#!/usr/bin/env python3
import argparse, os, subprocess, sys
from pathlib import Path
parser=argparse.ArgumentParser(description='PD10 host regression gate; CI defaults to both GCC and Clang.')
parser.add_argument('--compiler',action='append',choices=('gcc','clang'),
                    help='Run the compiler-specific tests with this compiler (repeatable). Termux: --compiler clang.')
parser.add_argument('--timeout',type=int,default=300,
                    help='Maximum seconds per test command (30..3600); CI default: 300, Termux updater: 1200.')
args=parser.parse_args()
if not 30 <= args.timeout <= 3600:
 parser.error('--timeout must be between 30 and 3600 seconds')
compilers=list(dict.fromkeys(args.compiler or ('gcc','clang')))
omitted=[name for name in ('gcc','clang') if name not in compilers]
if omitted:
 print('NOT RUN (compiler not selected on this host): '+', '.join(omitted)+
       '; both compilers remain required in CI before merge.',flush=True)
root=Path(__file__).resolve().parents[1]
os.chdir(root)
checks=[('git diff', ['git','diff','--check']),('staged diff',['git','diff','--cached','--check'])]
for compiler in compilers:
 checks.append((compiler+' M12',['env','CC='+compiler,sys.executable,'tools/test-pd10-mesa-perf.py']))
 for test in ('gpu/test-renderer.py','nanonet/test-net.py','nanonet/test-rtc-sync.py','nanonet/test-smb-upload.py','nanonet/test-web-vault-smb-photo.py','nanonet/test-ota-github.py','nanonet/test-smb-ota.py','nanonet/test-yt-client.py','nanonet/test-yt-session.py','mesa/test-mesa-build-policy.py','mesa/test-sgx-winsys.py','media/test-pcm-owner.py','media/test-pcm-io.py','home/test-wifi-persist.py','home/test-hardware-keys.py','home/test-alarm-ui.py','home/test-bento-clock.py','home/test-bento-reorg.py','home/test-touch-cal.py','home/test-smb-ui.py','home/test-ota-ui.py','home/test-sgx-ui.py','home/test-gpu-dl.py','home/test-sd-ui.py','home/test-music-ui.py','home/test-music-integration.py','module/test-ncp1851-health.py','module/test-rgu-restart.py','module/test-vcodec-policy.py','module/test-vcodec-drv.py','media/test-vcodec-media.py','native/test-audio-source-profile.py','native/test-audio-clocks.py','native/test-audio-driver.py','native/test-audio-control.py'):
  checks.append((compiler+' '+test,['env','CC='+compiler,'HOSTCC='+compiler,sys.executable,'current/payload/'+test]))
for test in ('network/test-network.py','storage/test-storage.py','storage/test-sd-audio-export.py','storage/test-sd-config-backup.py','media/test-media.py','media/test-media-preflight.py','gpu/test-stock-evidence.py','native/test-audio-profile.py','native/test-resolve-audio.py'):
 checks.append((test,[sys.executable,'current/payload/'+test]))
failed=[]
for name,cmd in checks:
 print('RUN',name,flush=True)
 try: rc=subprocess.run(cmd,timeout=args.timeout).returncode
 except (OSError,subprocess.TimeoutExpired) as e: print(e);rc=1
 print('PASS' if rc==0 else 'FAIL',name,flush=True)
 if rc: failed.append(name)
print('Failed:',failed,flush=True)
sys.exit(bool(failed))
