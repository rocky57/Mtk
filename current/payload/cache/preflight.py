#!/usr/bin/env python3
"""Exercise real host packaging tools before expensive ARM compilation."""
import hashlib, importlib.util, os, stat, sys, tempfile, subprocess
from pathlib import Path
p=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('system',p/'emmc/make-system.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
if len(sys.argv)==3 and sys.argv[1]=='--archive':
    archive=Path(sys.argv[2]);data=archive.read_bytes();entries=m.expected_tree(data,hashlib.sha256(data).hexdigest(),allow_slim_sgx=(os.environ.get('PD10_SGX_RECOVERY_SLIM')=='1'))
    with tempfile.TemporaryDirectory(prefix='.pd10-tree-',dir=archive.parent) as tmp:
        root=Path(tmp)/'root';root.mkdir();m.materialize(entries,root);m.verify_tree(entries,root)
    print('PASS: full rootfs CPIO is packable before zImage build');sys.exit(0)
if len(sys.argv)!=2:sys.exit('Usage: preflight.py WORK')
work=Path(sys.argv[1]);marker='1234567890abcdef'*4
with tempfile.TemporaryDirectory(prefix='.pd10-pack-test-',dir=work) as d:
    t=Path(d);root=t/'root';root.mkdir()
    entries={'.':(stat.S_IFDIR|0o755,b'',None),'bin':(stat.S_IFDIR|0o755,b'',None),'bin/tool':(stat.S_IFREG|0o755,b'test',None),'bin/sh':(stat.S_IFLNK|0o777,b'tool',None),'bin/hard1':(stat.S_IFREG|0o644,b'linked',(1,2,3)),'bin/hard2':(stat.S_IFREG|0o644,b'linked',(1,2,3)), 'tmp':(stat.S_IFDIR|0o1777,b'',None), 'bin/readonly':(stat.S_IFREG|0o444,b'readonly',None)}
    m.materialize(entries,root);m.verify_tree(entries,root)
    sq=t/'test.squashfs';extract=t/'extract'
    subprocess.run(['mksquashfs',str(root),str(sq),'-noappend','-all-root','-no-xattrs','-comp','gzip','-b','131072','-processors','2','-no-progress'],check=True)
    m.check_squashfs(sq)
    m.extract_squashfs(sq,extract)
    m.verify_tree(entries,extract)
    m.make_state(t/'state.ext4',marker)
print('PASS: actual host SquashFS + ext4 tools, extraction, modes, links and filesystem check')
