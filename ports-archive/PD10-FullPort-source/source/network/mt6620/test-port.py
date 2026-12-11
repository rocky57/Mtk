#!/usr/bin/env python3
import pathlib, sys, re, subprocess
sys.dont_write_bytecode=True
from port import edit, sub, fn_span, body, REV
p=pathlib.Path(__file__).resolve().parents[2]
s='static int test(int n) { /* } */ if(n) { return 1; } return 0; }\n'
assert body(s,'test','    return 7;').strip()=='static int test(int n) {\n    return 7;\n}'
assert edit('a b','a','c')=='c b'
assert sub('a b',r'\ba\b','c')=='c b'
for f,args in [(edit,('a a','a','x')),(sub,('abc','zz','x')),(fn_span,('int fn(void);','fn'))]:
 try: f(*args)
 except SystemExit: pass
 else: raise AssertionError('unsafe transform accepted')
fetch=(p/'network/mt6620/fetch.sh').read_text(); build=(p/'network/mt6620/build.sh').read_text(); rebuild=(p/'rebuild.sh').read_text()
assert REV in fetch and 'git -C "$cache" archive' in fetch
assert 'KBUILD_MODPOST_WARN= modules' in build and 'Module.symvers' in build
assert rebuild.index('vmlinux modules') < rebuild.index('network/mt6620/build.sh') < rebuild.index('prepare.py') < rebuild.index('verify.py')
assert 'PD10_WLAN_NATIVE=1' in rebuild
for f in ('fetch.sh','build.sh'): subprocess.run(['bash','-n',str(p/'network/mt6620'/f)],check=True)
print('PASS: strict source edit helpers, pinned acquisition and real ARM build gate ordering (not an upstream source application or ARM compile)')
