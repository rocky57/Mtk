#!/usr/bin/env python3
"""Exercise extraction child process mask, including under non-root execution.
The simulated executable models regular-file creation by unsquashfs; real
filesystem-tool roundtrip is tested separately by cache/preflight.py.
"""
import importlib.util, os, stat, subprocess, sys, tempfile
from pathlib import Path
p=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('system',p/'make-system.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
oldmask=os.umask(0o077)
try:
    with tempfile.TemporaryDirectory() as td:
        t=Path(td);bindir=t/'bin';bindir.mkdir();tool=bindir/'unsquashfs'
        tool.write_text('#!/usr/bin/env python3\n'+"""import os, sys
from pathlib import Path
root=Path(sys.argv[sys.argv.index('-d')+1]);root.mkdir(mode=0o755)
(root/'bin').mkdir(mode=0o755)
for name,mode,body in [('busybox',0o755,b'busy'),('readonly',0o444,b'data'),('hard1',0o644,b'linked')]:
    fd=os.open(root/'bin'/name,os.O_WRONLY|os.O_CREAT|os.O_EXCL,mode)
    os.write(fd,body);os.close(fd)
os.link(root/'bin/hard1',root/'bin/hard2');os.symlink('busybox',root/'bin/sh')
(root/'tmp').mkdir();(root/'tmp').chmod(0o1777)
""")
        tool.chmod(0o700)
        oldpath=os.environ['PATH'];os.environ['PATH']=str(bindir)+':'+oldpath
        try:
            entries={'.':(stat.S_IFDIR|0o755,b'',None),'bin':(stat.S_IFDIR|0o755,b'',None),
              'bin/busybox':(stat.S_IFREG|0o755,b'busy',None),'bin/readonly':(stat.S_IFREG|0o444,b'data',None),
              'bin/sh':(stat.S_IFLNK|0o777,b'busybox',None),
              'bin/hard1':(stat.S_IFREG|0o644,b'linked',(0,0,1)),
              'bin/hard2':(stat.S_IFREG|0o644,b'linked',(0,0,1)),
              'tmp':(stat.S_IFDIR|0o1777,b'',None)}
            image=t/'placeholder';image.touch()
            bad=t/'bad'
            subprocess.run(['unsquashfs','-d',str(bad),str(image)],check=True)
            assert stat.S_IMODE((bad/'bin/busybox').stat().st_mode)==0o700
            try:m.verify_tree(entries,bad)
            except ValueError as e:assert 'mode mismatch' in str(e)
            else:raise AssertionError('old masked extraction passed')
            good=t/'good';m.extract_squashfs(image,good);m.verify_tree(entries,good)
            assert stat.S_IMODE((good/'bin/busybox').stat().st_mode)==0o755
            assert stat.S_IMODE(t.stat().st_mode)==0o700
            probe=t/'parent-mask';probe.touch();assert stat.S_IMODE(probe.stat().st_mode)==0o600
            (good/'bin/busybox').chmod(0o700)
            try:m.verify_tree(entries,good)
            except ValueError as e:assert 'expected 0755, got 0700' in str(e)
            else:raise AssertionError('strict mode verification was bypassed')
        finally:os.environ['PATH']=oldpath
    print('PASS: reproduces masked 0700 extraction, preserves 0755/0444/0644/1777, links, parent umask and strict mode checks (simulated extractor)')
finally:os.umask(oldmask)
