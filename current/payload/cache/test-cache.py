#!/usr/bin/env python3
import hashlib, importlib.util, os, pathlib, shutil, stat, subprocess, tempfile
p=pathlib.Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('cpio',p/'normalize-cpio.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
def record(name,body=b'',mtime=1,mode=stat.S_IFREG|0o644):
 n=name.encode()+b'\0';v=(1,mode,0,0,1,mtime,len(body),0,0,0,0,len(n),0)
 d=b'070701'+b''.join(f'{x:08x}'.encode() for x in v)+n;d+=b'\0'*(-len(d)%4)+body;return d+b'\0'*(-len(d)%4)
a=record('bin/sh',b'busybox\0',123,stat.S_IFLNK|0o777)+record('TRAILER!!!',mtime=456,mode=0)
b=record('bin/sh',b'busybox\0',999,stat.S_IFLNK|0o777)+record('TRAILER!!!',mtime=0,mode=0)
assert m.normalize(a)==m.normalize(b) and m.normalize(m.normalize(a))==m.normalize(a)
print('PASS: identical CPIO contents with different timestamps produce identical embedded data')
with tempfile.TemporaryDirectory() as td:
 t=pathlib.Path(td)
 # Test actual cache helper, including input change, output corruption, and failed build.
 src=t/'input';out=t/'binary';count=t/'count';src.write_text('v1')
 script='''set -Eeuo pipefail
source "$1/common.sh"
pd10_cached_binary "$2" identity "$3" -- bash -c 'printf x >> "$1"; cp "$2" "$3"' test "$4" "$3" "$2"
'''
 def run():subprocess.run(['bash','-c',script,'test',str(p),str(out),str(src),str(count)],check=True)
 run();mtime=out.stat().st_mtime_ns;run();assert count.read_text()=='x' and out.stat().st_mtime_ns==mtime
 src.write_text('v2');run();assert count.read_text()=='xx' and out.read_text()=='v2'
 out.write_text('damaged');run();assert count.read_text()=='xxx' and out.read_text()=='v2'
 cp=subprocess.run(['bash','-c','set -Eeuo pipefail; source "$1/common.sh"; pd10_cached_binary "$2" another "$3" -- false','test',str(p),str(out),str(src)])
 assert cp.returncode!=0 and not pathlib.Path(str(out)+'.pd10-cache').exists()
 run();assert count.read_text()=='xxxx'
 print('PASS: compiler cache hit, invalidation on input/output change, failed-command recovery')
 # Exercise exact clone/mount source path and isolation using a mocked git
 # command returning the pinned revision. cp/reflink, file hashes, and mtimes
 # are real; no Podman or target build is claimed.
 work=t/'work';(work/'linux').mkdir(parents=True);base=work/'out-v30.11';base.mkdir();(work/'linux/.config').write_text('base\n');(base/'kernel.config').write_text('base\n');(base/'SHA256SUMS').write_text('fixture\n');(work/'linux/test.o').write_text('original')
 bindir=t/'bin';bindir.mkdir();git=bindir/'git';git.write_text('#!/bin/sh\necho 9f81a055d2ba4b3d8d99e91f4cf8d2a0ba3c40ce\n');git.chmod(0o755)
 env=dict(os.environ,PATH=str(bindir)+':'+os.environ['PATH'],PD10_IMAGE_MODE='emmc')
 def cache(img):return pathlib.Path(subprocess.check_output(['bash',str(p/'prepare-cache.sh'),str(work),img],env=env,text=True).strip())
 first=cache('image-a');assert (first/'linux/test.o').read_text()=='original'
 (first/'linux/test.o').write_text('new object');(first/'linux/.config').write_text('new config')
 assert cache('image-a')==first and (first/'linux/test.o').read_text()=='new object' and (work/'linux/test.o').read_text()=='original' and (work/'linux/.config').read_text()=='base\n'
 second=cache('image-b');assert second!=first and (second/'linux/test.o').read_text()=='original' and (first/'linux/test.o').read_text()=='new object'
 rec=pathlib.Path(subprocess.check_output(['bash',str(p/'prepare-cache.sh'),str(work),'image-a'],env=dict(env,PD10_IMAGE_MODE='recovery'),text=True).strip())
 assert rec!=first and rec.name.startswith('.pd10-recovery-cache-') and (rec/'linux/test.o').read_text()=='original'
 assert cache('image-a')==first and (first/'linux/test.o').read_text()=='new object'
 print('PASS: persistent isolated cache, changed toolchain invalidation, independent Recovery target, original tree unchanged')
