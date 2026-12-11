#!/usr/bin/env python3
"""Regression for the reported WLAN configuration loss.
The fixture models the relevant dependencies of the pinned 5.19 tree;
when a host Kconfig conf executable is available, use the real solver.
This is not a full target tree or an ARM kernel build.
"""
import glob
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

p = Path(__file__).resolve().parent
helper = p / 'kernel-network.sh'
# Keep the reduced WLAN fixture independent of an outer build's BT option;
# the optional BT helper/gate is exercised explicitly below with both values.
os.environ['PD10_BT_ENABLE'] = '0'
# Verify the actual production helper and gate are wired in the right order.
rebuild = (p.parent / 'rebuild.sh').read_text()
assert rebuild.index('PD10_CONFIG_FILE="$desired" bash "$p/network/kernel-network.sh" /work/linux') < rebuild.index('make -C linux KCONFIG_CONFIG="$desired" olddefconfig') < rebuild.index('pd10_copy_changed "$desired" linux/.config') < rebuild.index('network/kernel-network.sh" --check /work/linux') < rebuild.index('vmlinux modules')
with tempfile.TemporaryDirectory() as td:
    root = Path(td)
    config = root / '.config'
    (root/'scripts').mkdir()
    # Model the scripts/config interface; use the actual shell helper.
    editor = root/'scripts/config'
    editor.write_text('''#!/usr/bin/env python3
import pathlib, re, sys
_, flag, name, op, sym = sys.argv
assert flag == '--file' and op in ('--enable','--disable')
p=pathlib.Path(name)
s=p.read_text()
s=re.sub(r'(?m)^(?:# )?CONFIG_'+re.escape(sym)+r'(?:=.*| is not set)\\n?', '', s)
p.write_text(s+('CONFIG_'+sym+'=y' if op=='--enable' else '# CONFIG_'+sym+' is not set')+'\\n')
''')
    editor.chmod(0o755)
    config.write_text('# CONFIG_NETDEVICES is not set\nCONFIG_RFKILL=m\n')
    original=config.read_bytes(); desired=root/'desired.config'; desired.write_bytes(original)
    subprocess.run(['bash', str(helper), str(root)], env=dict(os.environ,PD10_CONFIG_FILE=str(desired)), check=True)
    assert config.read_bytes()==original and 'CONFIG_NETDEVICES=y\n' in desired.read_text()
    subprocess.run(['bash', str(helper), str(root)], check=True)
    assert 'CONFIG_NETDEVICES=y\n' in config.read_text()
    assert 'CONFIG_RFKILL=y\n' in config.read_text()
    assert 'CONFIG_WEXT_PRIV=y' not in config.read_text()
    failed = subprocess.run(['bash', str(helper), '--check', str(root)], capture_output=True, text=True)
    assert failed.returncode and 'WEXT_CORE' in failed.stderr
    # Exercise optional Bluetooth using the real helper and its final-config
    # gate. BT is opt-in; a missing VHCI must fail a requested BT build.
    config.write_text(config.read_text()+'CONFIG_WEXT_CORE=y\n')
    subprocess.run(['bash',str(helper),'--check',str(root)],check=True,stdout=subprocess.DEVNULL)
    env_bt=dict(os.environ,PD10_BT_ENABLE='1')
    missing_bt=subprocess.run(['bash',str(helper),'--check',str(root)],env=env_bt,capture_output=True,text=True)
    assert missing_bt.returncode and 'BT_HCIVHCI' in missing_bt.stderr
    subprocess.run(['bash',str(helper),str(root)],env=env_bt,check=True)
    subprocess.run(['bash',str(helper),'--check',str(root)],env=env_bt,check=True,stdout=subprocess.DEVNULL)
    subprocess.run(['bash',str(helper),str(root)],env=dict(os.environ,PD10_BT_ENABLE='0'),check=True)
    assert '# CONFIG_BT_HCIVHCI is not set\n' in config.read_text()
    invalid=subprocess.run(['bash',str(helper),str(root)],env=dict(os.environ,PD10_BT_ENABLE='true'),capture_output=True,text=True)
    assert invalid.returncode==2 and 'must be 0 or 1' in invalid.stderr
    candidates = [os.getenv('PD10_KCONFIG_CONF'), shutil.which('conf')] + sorted(glob.glob('/usr/lib/linux-kbuild-*/scripts/kconfig/conf'),reverse=True)
    conf = next((x for x in candidates if x and os.access(x,os.X_OK)),None)
    if conf:
        kconfig = root/'Kconfig'
        # Reduced dependency fixture from the relevant v5.19 definitions.
        kconfig.write_text('''mainmenu "PD10 network dependency fixture"
config MODULES
 bool "Modules"
 modules
 default y
config NET
 bool "Networking"
if NET
config PACKET
 bool "Packet socket"
config UNIX
 bool "Unix sockets"
config INET
 bool "IPv4"
config IPV6
 tristate "IPv6"
 depends on INET
config WIRELESS
 bool "Wireless"
config RFKILL
 tristate "RF switch"
if WIRELESS
config WIRELESS_EXT
 bool
config WEXT_PRIV
 bool
config WEXT_SPY
 bool
config WEXT_CORE
 def_bool y
 depends on CFG80211_WEXT || WIRELESS_EXT
config CFG80211
 tristate "cfg80211"
 depends on RFKILL || !RFKILL
 select FW_LOADER
if CFG80211
config CFG80211_WEXT
 bool "WEXT compatibility"
 select WEXT_CORE
config NL80211_TESTMODE
 bool "testmode"
endif
endif
endif
config FW_LOADER
 tristate "Firmware loader"
menuconfig NETDEVICES
 bool "Network device support"
 depends on NET
if NETDEVICES
menuconfig WLAN
 bool "Wireless LAN"
 depends on NET
 select WIRELESS
 default y
endif
''')
        env = os.environ | {'KCONFIG_CONFIG': str(config)}
        def solve(): subprocess.run([conf,'--olddefconfig',str(kconfig)],cwd=root,env=env,check=True,stdout=subprocess.DEVNULL)
        for rfkill in ('n','m'):
            config.write_text('CONFIG_MODULES=y\n# CONFIG_NETDEVICES is not set\n'+('CONFIG_RFKILL='+rfkill+'\n' if rfkill!='n' else '# CONFIG_RFKILL is not set\n'))
            subprocess.run(['bash',str(helper),str(root)],check=True)
            if rfkill=='n':
                corrected=config.read_text()
                # Recreate the old bug on the same otherwise-enabled config.
                config.write_text(corrected.replace('CONFIG_NETDEVICES=y','# CONFIG_NETDEVICES is not set'))
                solve()
                assert 'CONFIG_WLAN=y\n' not in config.read_text(),config.read_text()
                assert subprocess.run(['bash',str(helper),'--check',str(root)],capture_output=True).returncode != 0
                config.write_text(corrected)
            solve()
            subprocess.run(['bash',str(helper),'--check',str(root)],check=True)
            assert 'CONFIG_WEXT_PRIV=y' not in config.read_text()
            assert 'CONFIG_RFKILL=m' not in config.read_text()
        print('PASS: real Kconfig solver on reduced Linux 5.19 dependency fixture reproduces original failure and validates correction for RFKILL n/m')
    else:
        print('SKIP: host Kconfig conf not available; target olddefconfig gate still mandatory')
print('PASS: WLAN config helper/gate integration')
