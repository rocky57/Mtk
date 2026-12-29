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
assert REV in fetch and 'repo_git archive' in fetch and 'git --git-dir="$cache"' in fetch
assert 'KBUILD_MODPOST_WARN= modules' in build and 'Module.symvers' in build
assert rebuild.index('vmlinux modules') < rebuild.index('bash "$p/network/mt6620/build.sh"') < rebuild.index('python3 "$p/prepare.py"') < rebuild.index('python3 "$p/verify.py"')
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

# Pinned upstream snippets: CONFIG_ANDROID is unrelated to the old wakelock API.
from port import port_wakelock_os, port_wakelock_kal, port_irq_wakeup_init, port_native_irq_wakeup, port_rx_timestamp
os_header='''#ifndef CONFIG_ANDROID
#define CONFIG_ANDROID      0
#endif
#if CONFIG_ANDROID
#include <linux/wakelock.h>
#endif
'''
kal_header=r'''#if CONFIG_ANDROID		/* Defined in Android kernel source */
typedef struct wake_lock KAL_WAKE_LOCK_T, *P_KAL_WAKE_LOCK_T;
#else
typedef UINT_32 KAL_WAKE_LOCK_T, *P_KAL_WAKE_LOCK_T;
#endif
#if CONFIG_ANDROID		/* Defined in Android kernel source */
#define KAL_WAKE_LOCK_INIT(_prAdapter, _prWakeLock, _pcName) \
wake_lock_init(_prWakeLock, WAKE_LOCK_SUSPEND, _pcName)
#define KAL_WAKE_LOCK_DESTROY(_prAdapter, _prWakeLock) \
wake_lock_destroy(_prWakeLock)
#define KAL_WAKE_LOCK(_prAdapter, _prWakeLock) \
wake_lock(_prWakeLock)
#define KAL_WAKE_LOCK_TIMEOUT(_prAdapter, _prWakeLock, _u4Timeout) \
wake_lock_timeout(_prWakeLock, _u4Timeout)
#define KAL_WAKE_UNLOCK(_prAdapter, _prWakeLock) \
wake_unlock(_prWakeLock)
#else
#define KAL_WAKE_LOCK_INIT(_prAdapter, _prWakeLock, _pcName)
#define KAL_WAKE_LOCK_DESTROY(_prAdapter, _prWakeLock)
#define KAL_WAKE_LOCK(_prAdapter, _prWakeLock)
#define KAL_WAKE_LOCK_TIMEOUT(_prAdapter, _prWakeLock, _u4Timeout)
#define KAL_WAKE_UNLOCK(_prAdapter, _prWakeLock)
#endif
'''
assert '<linux/wakelock.h>' not in port_wakelock_os(os_header)
assert 'CONFIG_ANDROID      0' in port_wakelock_os(os_header)
assert port_wakelock_kal(kal_header).count('#include "pd10-wakeup.h"')==1
assert 'wake_lock_init(' not in port_wakelock_kal(kal_header)
init='''static int __init initWlan(void)
{
	int ret = 0;
	kalInitIOBuffer();
	ret = glRegisterBus();
	if (ret == -EIO) {
		kalUninitIOBuffer();
		return ret;
	}
	KAL_WAKE_LOCK_INIT(NULL, &isr_wakelock, "WLAN TIME 2");
	return ret;
}
'''
new=port_irq_wakeup_init(init)
assert new.index('KAL_WAKE_LOCK_INIT') < new.index('glRegisterBus') < new.index('KAL_WAKE_LOCK_DESTROY')
irq='''static void mtk_sdio_interrupt(struct sdio_func *func)
{
	if (!prGlueInfo) return;
	if (prGlueInfo->u4Flag & GLUE_FLAG_HALT) return;
	set_bit(GLUE_FLAG_INT_BIT, &prGlueInfo->u4Flag);
	wake_up_interruptible(&prGlueInfo->waitq);
}
'''
new=port_native_irq_wakeup(irq)
assert new.index('GLUE_FLAG_HALT') < new.index('KAL_WAKE_LOCK_TIMEOUT') < new.index('set_bit')
assert port_rx_timestamp('\t\tprNetDev->last_rx = jiffies;\n\t\tprSkb->protocol = eth_type_trans(prSkb, prNetDev);\n') == '\t\tprSkb->protocol = eth_type_trans(prSkb, prNetDev);\n'
header=(p/'network/mt6620/pd10-wakeup.h').read_text()
assert 'wakeup_source_register(NULL, name)' in header and '__pm_wakeup_event(lock->ws, max_t(unsigned int, 1, ms))' in header
assert 'jiffies_to_msecs' not in header # KAL time unit is milliseconds.
assert ' -k ' in build
print('PASS: Android wakelock source transforms, IRQ lifecycle, KAL millisecond units, RX timestamp removal and failure-preserving keep-going build')

# Reproduce the five failing translation units from the Manjaro ARM build.
# These are isolated source fragments, not a full vendor or ARM build.
from port import (port_kernel_stddef, port_bow_guard, port_sta_testmode,
                  port_sta_testmode_header, port_sta_init, port_assoc_p2p_guard,
                  port_reproducible_build)
assert port_kernel_stddef('#include <stddef.h>\n') == '#include <linux/stddef.h>\n'
bow = '''void *get_bss(struct adapter *prAdapter, int net)
{
    switch (net) {
    case 0: return prAdapter->rWifiVar.rAisFsmInfo.prTargetBssDesc;
\tcase NETWORK_TYPE_BOW_INDEX:
\t\treturn prAdapter->rWifiVar.rBowFsmInfo.prTargetBssDesc;
    default: return NULL;
    }
}
'''
bow_decls = '''#include <stddef.h>
#define NETWORK_TYPE_BOW_INDEX 2
struct fsm { void *prTargetBssDesc; };
struct wifi {
    struct fsm rAisFsmInfo;
#if CFG_ENABLE_BT_OVER_WIFI
    struct fsm rBowFsmInfo;
#endif
};
struct adapter { struct wifi rWifiVar; };
'''
mode = '''#if CONFIG_NL80211_TESTMODE
void mtk_cfg80211_testmode_cmd(void);
#else
#error \\
"Please ENABLE kernel config (CONFIG_NL80211_TESTMODE) to support Wi-Fi Direct"
#endif
'''
# Original rates from pinned gl_init.c and the exact former P2P macro.
rates = [(10,0x1000),(20,0x1001),(55,0x1002),(110,0x1003),(60,0x2000),
         (90,0x2001),(120,0x2002),(180,0x2003),(240,0x2004),(360,0x2005),
         (480,0x2006),(540,0x2007)]
init = 'static struct ieee80211_rate mtk_rates[] = {\n' + ''.join(
    f'\tRATETAB_ENT({rate}, 0x{hw:04x}, 0),\n' for rate,hw in rates) + '''};
static struct ops callbacks = {
    .scan = 1,
#ifdef CONFIG_NL80211_TESTMODE
\t.testmode_cmd = mtk_cfg80211_testmode_cmd,
#endif
};
void error(long i4Status) { pr_err("PD10 MT6620: WLAN probe failed %d\\n", i4Status); }
'''
init_decls = '''#include <stdint.h>
#include <stdio.h>
struct ieee80211_rate { uint32_t flags; uint16_t bitrate, hw_value, hw_value_short; };
struct ops { int scan; };
#define pr_err printf
'''
check_rates = '\nint main(void) {\n' + ''.join(
    f'if (mtk_rates[{i}].bitrate != {rate} || mtk_rates[{i}].hw_value != {hw} || mtk_rates[{i}].flags != 0 || mtk_rates[{i}].hw_value_short != 0) return {i+1};\n'
    for i,(rate,hw) in enumerate(rates)) + 'return callbacks.scan != 1;\n}\n'
assoc = '''struct entry { int n; void (*len)(void); void (*gen)(void); };
void wmm(void) {}
#if CFG_ENABLE_WIFI_DIRECT
void p2pFuncCalculateWSC_IELenForAssocRsp(void) {}
void p2pFuncGenerateWSC_IEForAssocRsp(void) {}
#endif
struct entry txAssocRespIETable[] = {
    {1, 0, wmm},
\t{(0),
\t p2pFuncCalculateWSC_IELenForAssocRsp,
\t p2pFuncGenerateWSC_IEForAssocRsp}\t/* 221 */
};
'''
repro = '''#include <stdio.h>
#define DBGLOG(a, b, tuple) printf tuple
void build(void) { DBGLOG(SW4, INFO, ("BUILD TIME: %s %s\\n", __DATE__, __TIME__)); }
'''
with tempfile.TemporaryDirectory() as td:
    src=pathlib.Path(td)/'test.c'; exe=pathlib.Path(td)/'rate-test'
    def cc(s, *flags, ok=True, link=False):
        src.write_text(s)
        opts=['cc','-Wall','-Wextra','-Werror=date-time','-Werror=implicit-function-declaration','-Werror=undef',*flags]
        opts+=['-o',str(exe)] if link else ['-fsyntax-only']
        proc=subprocess.run(opts+[str(src)],capture_output=True,text=True)
        assert (proc.returncode==0)==ok, proc.stderr
    cc(bow_decls+bow,'-DCFG_ENABLE_BT_OVER_WIFI=0',ok=False)
    for f in (0,1):
        cc(bow_decls+port_bow_guard(bow),f'-DCFG_ENABLE_BT_OVER_WIFI={f}')
    cc(mode,'-DCFG_ENABLE_WIFI_DIRECT=0',ok=False)
    cc(port_sta_testmode_header(mode),'-DCFG_ENABLE_WIFI_DIRECT=0')
    cc(port_sta_testmode_header(mode),'-DCFG_ENABLE_WIFI_DIRECT=0','-DCONFIG_NL80211_TESTMODE=1')
    cc(port_sta_testmode_header(mode),'-DCFG_ENABLE_WIFI_DIRECT=1',ok=False)
    cc(port_sta_testmode_header(mode),'-DCFG_ENABLE_WIFI_DIRECT=1','-DCONFIG_NL80211_TESTMODE=1')
    cc(port_sta_testmode('#if CONFIG_NL80211_TESTMODE\nint legacy;\n#endif\n'),'-DCFG_ENABLE_WIFI_DIRECT=0')
    cc(init_decls+init,'-DCFG_ENABLE_WIFI_DIRECT=0',ok=False)
    cc(init_decls+port_sta_init(init)+check_rates,'-DCFG_ENABLE_WIFI_DIRECT=0',link=True)
    subprocess.run([str(exe)],check=True)
    cc(init_decls+port_sta_init(init)+check_rates,'-DCFG_ENABLE_WIFI_DIRECT=0','-DCONFIG_NL80211_TESTMODE=1',link=True)
    subprocess.run([str(exe)],check=True)
    cc(assoc,'-DCFG_ENABLE_WIFI_DIRECT=0',ok=False)
    for f in (0,1): cc(port_assoc_p2p_guard(assoc),f'-DCFG_ENABLE_WIFI_DIRECT={f}')
    cc(repro,ok=False)
    cc(port_reproducible_build(repro))
    assert REV in port_reproducible_build(repro)
print('PASS: v31.2.5 reproduces compiler errors and verifies BOW/P2P/testmode guards, all 12 rate entries and reproducible build macros (isolated host C fragments)')


# v31.2.6: reproduce the exact reset dependency in the ownership timeout
# predicate from the pinned nic/nic_pwr_mgt.c. Compile and link both modes.
from port import port_reset_guard
reset_fragment = """/* vendor public data
*/ extern BOOLEAN fgIsResetting;
int owner_failed(int removed, int bus_failed, unsigned elapsed)
{
    if (removed == TRUE
\t\t\t   || bus_failed == TRUE
\t\t\t   || elapsed >
\t\t\t   LP_OWN_BACK_TOTAL_DELAY_MS
\t\t\t   || fgIsResetting == TRUE) {
        return TRUE;
    }
    return FALSE;
}
"""
reset_types = """typedef unsigned char BOOLEAN;
#define TRUE 1
#define FALSE 0
#define READ_ONCE(x) (x)
#define LP_OWN_BACK_TOTAL_DELAY_MS 100u
"""
reset_main = """
#if CFG_CHIP_RESET_SUPPORT
BOOLEAN fgIsResetting = FALSE;
#endif
int main(void)
{
    unsigned t;
    int removed, bus_failed, reset;
    for (removed = 0; removed <= 1; removed++) {
        for (bus_failed = 0; bus_failed <= 1; bus_failed++) {
            for (reset = 0; reset <= 1; reset++) {
#if CFG_CHIP_RESET_SUPPORT
                fgIsResetting = reset;
#endif
                for (t = 0; t <= 101; t++) {
                    int expected = removed || bus_failed || t > LP_OWN_BACK_TOTAL_DELAY_MS;
#if CFG_CHIP_RESET_SUPPORT
                    expected = expected || reset;
#endif
                    if (owner_failed(removed, bus_failed, t) != expected)
                        return 1;
                }
            }
        }
    }
    return 0;
}
"""
with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / 'ownership.c'
    obj = pathlib.Path(td) / 'ownership.o'
    exe = pathlib.Path(td) / 'ownership-test'
    flags = ['cc','-O2','-Wall','-Wextra','-Werror','-DCFG_CHIP_RESET_SUPPORT=0']
    src.write_text(reset_types + reset_fragment + reset_main)
    old = subprocess.run(flags + [str(src),'-o',str(exe)],capture_output=True,text=True)
    assert old.returncode != 0 and 'fgIsResetting' in old.stderr, old.stderr
    src.write_text(reset_types + port_reset_guard(reset_fragment) + reset_main)
    for mode in (0,1):
        flags = ['cc','-O2','-Wall','-Wextra','-Werror',f'-DCFG_CHIP_RESET_SUPPORT={mode}']
        subprocess.run(flags + [str(src),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        # Inspect the ownership function separately, before the state
        # provider (enabled mode only) is linked in.
        unit = pathlib.Path(td) / 'unit.c'
        unit.write_text(reset_types + port_reset_guard(reset_fragment))
        subprocess.run(flags + ['-c',str(unit),'-o',str(obj)],check=True)
        symbols = subprocess.check_output(['nm','-u',str(obj)],text=True)
        assert ('fgIsResetting' in symbols) == bool(mode), symbols
print('PASS: v31.2.6 reset dependency reproduced at link time; no missing WMT symbol in STA; 1632 ownership failure cases (host C fixture)')

nv_def = p / 'network/mt6620/pd10-wifi-nvram-default.bin'
nv_bytes = nv_def.read_bytes()
assert len(nv_bytes) == 512, len(nv_bytes)
assert nv_bytes[0:2] == b'\x03\x01' and nv_bytes[4:10] == b'\x00' * 6 and nv_bytes[0xc4] == 1
assert 'pd10-wifi-nvram-default.bin' in fetch
print('PASS: stock PD10 board-default WLAN NVRAM (stWifiCfgDefault, 512 B, zero MAC -> embedded eFuse MAC) verified')
