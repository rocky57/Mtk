#!/usr/bin/env python3
"""Local packaging and workflow integration checks; not an ARM/Podman run."""
import json, hashlib, subprocess, tempfile, os, sys, importlib.util, shutil
from pathlib import Path
r=Path(__file__).resolve().parents[1];p=r/'current/payload'
subprocess.run([sys.executable,str(p/'media/test-media-preflight.py')],check=True)
subprocess.run([sys.executable,str(r/'tools/test-import.py')],check=True)
subprocess.run([sys.executable,str(r/'tools/test-bootstrap.py')],check=True)
for f in (r/'tools').glob('*.sh'):subprocess.run(['bash','-n',str(f)],check=True)
for f in ('build-pd10.yml','build-recovery.yml'):
 s=(r/'.github/workflows'/f).read_text()
 assert 'actions/cache/restore@v4' in s and 'actions/cache/save@v4' in s and 'actions/upload-artifact@v4' in s
 assert 'mtk-base-v3-' in s and 'mtk-old-image-v1-' in s and 'mtk-images-v2-' in s
 assert 'steps.cache-ready.outputs.ready' in s and 'cancel-in-progress: false' in s
 assert 'PD10_AUDIO_NATIVE: source' in s, 'ARM CI must compile the active audio branch'
rec=(r/'.github/workflows/build-recovery.yml').read_text();normal=(r/'.github/workflows/build-pd10.yml').read_text()
assert 'recovery-artifact/*.img' in rec and 'PD10_IMAGE_MODE: recovery' in rec and '.pd10-recovery-cache-*' in rec
assert 'PD10_BUILD_TAG=' in rec and 'PD10_BUILD_TAG=' in normal
assert 'PD10_SGX_PROBE:' in rec and 'PD10_SGX_PROBE:' in normal
assert 'PD10_VCODEC_PROBE:' in rec and 'PD10_VCODEC_PROBE:' in normal
assert '.pd10-v32-cache-*' in normal and 'out-v32.6-unified/' in normal
for a in json.loads((r/'build-assets/manifest.json').read_text()):
 data=(r/'build-assets'/a['sha256']).read_bytes();assert len(data)==a['size'] and hashlib.sha256(data).hexdigest()==a['sha256']
# Exercise real verifier and the CI Recovery artifact staging with the actual
# original PD10 boot template as a fixture. The real ARM binary is built in CI.
base=r/'history/Build-PD10-v29.2-Manjaro/payload/boot_format.py'
image=r/'build-assets/024b36ceebb9281a0d6c52a251216192818246e934f53698d306dfd0bfcf2b95'
subprocess.run([sys.executable,str(r/'tools/verify-recovery.py'),str(image),str(base)],check=True)
with tempfile.TemporaryDirectory() as d:
 t=Path(d);work=t/'base/work';out=work/'out-v30.11';out.mkdir(parents=True);(t/'base/READY').write_text('fixture')
 name='recovery-pd10-nano-v30.11-home-cpu-EXPERIMENTAL.img';shutil.copy2(image,out/name)
 (out/'SHA256SUMS').write_text(hashlib.sha256(image.read_bytes()).hexdigest()+'  '+name+'\n')
 env=dict(os.environ,MTK_CI_ROOT=d,PD10_RECOVERY_PROFILE='baseline')
 env.pop('PD10_BUILD_TAG',None)
 subprocess.run(['bash',str(r/'tools/ci-recovery.sh')],env=env,check=True)
 assert [f.name for f in (t/'recovery-artifact').glob('*.img')]==[name]
 env_tag=dict(env,PD10_BUILD_TAG='b99-abcdef1')
 subprocess.run(['bash',str(r/'tools/ci-recovery.sh')],env=env_tag,check=True)
 tagged=name[:-4]+'-b99-abcdef1.img'
 assert [f.name for f in (t/'recovery-artifact').glob('*.img')]==[tagged]
 assert tagged in (t/'recovery-artifact/SHA256SUMS').read_text()
 bad=t/'bad.img';bad.write_bytes(b'wrong');assert subprocess.run([sys.executable,str(r/'tools/verify-recovery.py'),str(bad),str(base)],capture_output=True).returncode
 with bad.open('wb') as f:f.truncate(6291457)
 assert subprocess.run([sys.executable,str(r/'tools/verify-recovery.py'),str(bad),str(base)],capture_output=True).returncode
print('PASS: CI routing, public build assets, true MTK header and single-file Recovery artifact fixture; corrupt/oversize image rejected')

# Exercise the exact image-reuse predicate. A tag alone does not establish
# that a previously cached toolchain includes PNG or the real WPA parser gate.
wrapper=(r/'current/wrapper.sh.in').read_text()
assert '--env "PD10_SGX_PROBE=$PD10_SGX_PROBE"' in wrapper
assert 'PD10_SGX_PROBE=1 requires PD10_IMAGE_MODE=recovery' not in wrapper
assert 'PD10_VCODEC_PROBE=1 requires PD10_IMAGE_MODE=recovery' not in wrapper
assert 'module/test-sgx-policy.py' in wrapper
start=wrapper.index('pd10_image_has_revision() {\n')
end=wrapper.index('\n}\n',start)+3
predicate=wrapper[start:end]
with tempfile.TemporaryDirectory() as td:
 t=Path(td); helper=t/'image-policy.sh'
 helper.write_text('''podman() {
 case "$1 $2" in
  'image exists') return "$PD10_IMAGE_EXISTS_STATUS";;
  'image inspect')
   [ "$PD10_IMAGE_INSPECT_STATUS" = 0 ] || return "$PD10_IMAGE_INSPECT_STATUS"
   printf '%s\\n' "$PD10_IMAGE_LABEL";;
  *) return 99;;
 esac
}
'''+predicate+'\npd10_image_has_revision fixture org.tabletos.pd10.media-revision 6\n')
 for exists,inspect,label,expected in [(0,0,'6',0),(0,0,'5',1),(0,0,'4',1),
                                       (0,0,'',1),(0,1,'5',1),(1,0,'5',1)]:
  env=dict(os.environ,PD10_IMAGE_EXISTS_STATUS=str(exists),
           PD10_IMAGE_INSPECT_STATUS=str(inspect),PD10_IMAGE_LABEL=label)
  result=subprocess.run(['bash',str(helper)],env=env,capture_output=True,text=True)
  assert result.returncode==expected,(exists,inspect,label,result)
print('PASS: actual toolchain reuse predicate rejects absent, outdated, unlabeled or unreadable cached images')
