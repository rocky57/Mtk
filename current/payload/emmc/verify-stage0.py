#!/usr/bin/env python3
from pathlib import Path
import importlib.util,sys,stat
p=Path(sys.argv[1]);c=Path(sys.argv[2]);s=importlib.util.spec_from_file_location('system',p/'emmc/make-system.py');m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
e=m.parse_cpio(c.read_bytes()); expected={}
for line in (p/'emmc/stage0.list').read_text().splitlines():
 a=line.split()
 if a[0]=='file':expected[a[1].lstrip('/')]=Path(a[2]).read_bytes()
assert {n for n,(mode,_,_) in e.items() if stat.S_ISREG(mode)}==set(expected),'unexpected files in bootstrap'
assert all(e[n][1]==v for n,v in expected.items()),'stage0 CPIO data mismatch'
assert 'bin/nano-home' not in e and 'lib/pd10/wlan_mt6620.ko' not in e
print('PASS: actual embedded bootstrap contents match; full runtime outside BOOTIMG')
