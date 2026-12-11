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

# Pinned gl_wext.c initializer, matching the relevant Linux 5.19 fields.
from port import guard_wext_private_fields
import tempfile
initializer = '''const struct iw_handler_def wext_handler_def = {
\t.num_standard = 0,
\t.num_private = (__u16) sizeof(rIwPrivHandler) / sizeof(iw_handler),
\t.num_private_args = (__u16) sizeof(rIwPrivTable) /
\t    sizeof(struct iw_priv_args),
\t.standard = (iw_handler *) NULL,
\t.private = rIwPrivHandler,
\t.private_args = rIwPrivTable,
\t.get_wireless_stats = wext_get_wireless_stats,
};
'''
fixture = '''#include <stddef.h>
typedef unsigned short __u16;
typedef void (*iw_handler)(void);
struct iw_priv_args { int x; };
struct iw_handler_def {
    const iw_handler *standard;
    __u16 num_standard;
#ifdef CONFIG_WEXT_PRIV
    __u16 num_private, num_private_args;
    const iw_handler *private;
    const struct iw_priv_args *private_args;
#endif
    void (*get_wireless_stats)(void);
};
static const iw_handler rIwPrivHandler[] = { NULL };
static const struct iw_priv_args rIwPrivTable[] = { {0} };
static void wext_get_wireless_stats(void) {}
'''
with tempfile.TemporaryDirectory() as td:
    src=pathlib.Path(td)/'wext.c'
    src.write_text(fixture+initializer)
    assert subprocess.run(['cc','-fsyntax-only',str(src)],capture_output=True).returncode!=0
    src.write_text(fixture+guard_wext_private_fields(initializer))
    for flags in ([],['-DCONFIG_WEXT_PRIV=1']):
        subprocess.run(['cc','-Wall','-Wextra','-Werror','-Wno-unused-const-variable','-fsyntax-only',*flags,str(src)],check=True)
print('PASS: legacy WEXT initializer compiles with and without CONFIG_WEXT_PRIV (isolated C fixture)')
