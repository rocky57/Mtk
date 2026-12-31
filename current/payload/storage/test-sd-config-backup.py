#!/usr/bin/env python3
"""Host behavioral regression tests for SD Wi-Fi/SMB backup & restore and build-tag wiring."""
from pathlib import Path
import os
import subprocess
import tempfile

P = Path(__file__).resolve().parent.parent


def test_wifi_sd_import() -> None:
    wifi_sh = P / 'network/wifi-service.sh'
    with tempfile.TemporaryDirectory(prefix='pd10-sd-wpa-') as td:
        t = Path(td)
        run = t / 'run'
        cache = t / 'cache'
        run.mkdir()
        cache.mkdir()
        wpa_conf = run / 'wpa.conf'
        wpa_conf.write_text('ctrl_interface=/run/wpa_supplicant\nap_scan=1\nupdate_config=0\n')

        # 1. Valid + malicious directives mixed: only whitelisted network={} lines survive.
        (cache / 'pd10-wpa.conf').write_text(
            'ctrl_interface=/tmp/evil\n'
            'opensc_engine_path=/tmp/evil.so\n'
            'network={\n'
            '\tssid=486f6d6557694669\n'
            '\tkey_mgmt=WPA-PSK\n'
            '\tscan_ssid=1\n'
            '\tpsk="SuperSecret123"\n'
            '\topensc_engine_path=/evil\n'
            '\teap=TLS\n'
            '\tca_cert="/etc/evil"\n'
            '}\n'
            'network={\n'
            '\tpsk="NoSsidIgnored123"\n'
            '}\n'
            'network={\n'
            '\tssid="GuestNet"\n'
            '\tkey_mgmt=NONE\n'
            '}\n'
        )
        cmd = (
            'script=$1; run=$2; cache=$3; set -- --library; . "$script"; '
            'BB=command; RUN=$run; NET_CACHE=$cache; WPA_CONFIG=$run/wpa.conf; '
            'import_sd_wpa'
        )
        subprocess.run(['sh', '-c', cmd, 'test', str(wifi_sh), str(run), str(cache)], check=True)
        out = wpa_conf.read_text()
        assert 'ctrl_interface=/run/wpa_supplicant\n' in out
        assert 'update_config=0\n' in out
        assert 'ssid=486f6d6557694669\n' in out
        assert 'psk="SuperSecret123"\n' in out
        assert 'scan_ssid=1\n' in out
        assert 'ssid="GuestNet"\n' in out
        assert 'key_mgmt=NONE\n' in out
        assert 'evil' not in out and 'eap=' not in out and 'ca_cert' not in out and 'NoSsidIgnored123' not in out
        assert (wpa_conf.stat().st_mode & 0o777) == 0o600

        # 2. Must NOT overwrite existing configured network={}.
        (cache / 'pd10-wpa.conf').write_text('network={\n\tssid="OverwriteAttempt"\n\tkey_mgmt=NONE\n}\n')
        subprocess.run(['sh', '-c', cmd, 'test', str(wifi_sh), str(run), str(cache)], check=True)
        assert 'OverwriteAttempt' not in wpa_conf.read_text()

        # 3. Reject symlink source.
        wpa_conf.write_text('ctrl_interface=/run/wpa_supplicant\nap_scan=1\nupdate_config=0\n')
        real_f = t / 'real.conf'
        real_f.write_text('network={\n\tssid="SymNet"\n\tkey_mgmt=NONE\n}\n')
        (cache / 'pd10-wpa.conf').unlink()
        (cache / 'pd10-wpa.conf').symlink_to(real_f)
        rc = subprocess.run(['sh', '-c', cmd, 'test', str(wifi_sh), str(run), str(cache)]).returncode
        assert rc != 0 and 'SymNet' not in wpa_conf.read_text()

        # 4. Reject oversize (> 8192 bytes).
        (cache / 'pd10-wpa.conf').unlink()
        (cache / 'pd10-wpa.conf').write_text('# ' + ('A' * 9000) + '\nnetwork={\n\tssid="BigNet"\n\tkey_mgmt=NONE\n}\n')
        rc = subprocess.run(['sh', '-c', cmd, 'test', str(wifi_sh), str(run), str(cache)]).returncode
        assert rc != 0 and 'BigNet' not in wpa_conf.read_text()
    print('PASS: wifi-service.sh SD WPA import sanitizes directives, keeps 0600, rejects symlinks/oversize/overwrite')


def test_usb_storage_sd_backup() -> None:
    usb_sh = P / 'usb-storage.sh'
    text = usb_sh.read_text()
    for secret in ('nano-home.conf', 'pd10-smb-secret', 'pd10-smb-photo-secret', 'pd10-ha-token', 'pd10-spotify-token', 'pd10-web-pass', 'pd10-vault.db', 'pd10-wpa.conf', 'wpa-ram-profile.conf'):
        for line in text.splitlines():
            if line.startswith('audio_log_files=') or line.startswith('klog_diag_files='):
                assert secret not in line, f'secret {secret} leaked into diagnostic export list'

    with tempfile.TemporaryDirectory(prefix='pd10-sd-cfg-backup-') as td:
        t = Path(td)
        log = t / 'log'
        mp = t / 'mp'
        etc = t / 'etc'
        sysfs = t / 'sysfs'
        for d in (log, mp, etc, sysfs):
            d.mkdir()
        (mp / 'PD10-LOG.OK').write_text('PD10-LOG-CARD\n')
        (etc / 'nano-home.conf').write_text('smb_enabled=1\nsmb_share=\\\\pliki\\Dane\\PD10\\Logs\nsmb_user=pd10\n')
        (etc / 'pd10-smb-secret').write_text('pass=TopSecretSMB\n')
        (etc / 'pd10-smb-photo-secret').write_text('pass=PhotoSecret42\n')
        (etc / 'pd10-ha-token').write_text('token=HaLongLivedToken123\n')
        (etc / 'nano-home.spotify-token').write_text('access=acc1\nrefresh=ref1\nclient=cli1\nexpires=1999999999\n')
        (etc / 'pd10-web-pass').write_text('sha256$0123456789abcdef$' + 'a' * 64 + '\n')
        (log / 'wpa-ram-profile.conf').write_text(
            'ctrl_interface=/tmp/bad\n'
            'network={\n'
            '\tssid=4d794e6574\n'
            '\tkey_mgmt=WPA-PSK\n'
            '\tpsk="MyWifiPass99"\n'
            '\topensc_engine_path=/bad\n'
            '}\n'
        )
        (log / 'sd-config-backup-request').write_text('1\n')
        allow_writes = sysfs / 'allow_writes'
        write_cid = sysfs / 'write_cid'
        allow_writes.write_text('0\n')
        write_cid.write_text('')

        driver = t / 'run_backup.sh'
        driver.write_text(r'''
script=$1; log=$2; mp=$3; etc=$4; sysfs=$5; mode=$6
set -- --library
. "$script"
LOG=$log; MP=$mp; PARAM=$sysfs/allow_writes; CIDPARAM=$sysfs/write_cid
PD10_ETC_SETTINGS=$etc/nano-home.conf
PD10_ETC_SMB_SECRET=$etc/pd10-smb-secret
PD10_ETC_SMB_PHOTO_SECRET=$etc/pd10-smb-photo-secret
PD10_ETC_HA_TOKEN=$etc/pd10-ha-token
PD10_ETC_SPOTIFY_TOKEN=$etc/nano-home.spotify-token
PD10_ETC_WEB_PASS=$etc/pd10-web-pass
PD10_ETC_WPA_CONF=$etc/pd10-wpa.conf
card='mmcblk1 00112233445566778899aabbccddeeff'
mounted=1; mounted_dev=/dev/mmcblk1p1; udc=mock-udc; attached=''
marked=1; [ "$mode" != unmarked ] || marked=0
BB=mock_bb
mock_bb() {
 case "$1" in
  mock_bb) shift; mock_bb "$@"; return $?;;
  timeout) shift; [ "$1" = -s ] && shift 2; shift; mock_bb "$@"; return $?;;
  sh) shift; sh "$@"; return $?;;
  cat)
   case "$2" in
    /sys/class/udc/mock-udc/state)
     if [ "$mode" = usb_connected ]; then printf 'configured\n'
     elif [ "$mode" = wall_charger_powered ]; then printf 'powered\n'
     else printf 'not attached\n'; fi; return 0;;
    /sys/bus/platform/devices/c1210000.usb/usb_link)
     if [ "$mode" = usb_connected ]; then
      printf 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=7 BOUND=1 IRQ=5 RESET=1 CONNECT=1 DISCONNECT=0 RETRY=0 DEVCTL=99 POWER=60 FADDR=05 L1MASK=00000000 L1STATUS=00000000\n'
     elif [ "$mode" = wall_charger ]; then
      printf 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=0 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=0 DEVCTL=99 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000\n'
     elif [ "$mode" = wall_charger_powered ]; then
      printf 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=2 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=1 DEVCTL=99 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000\n'
     else
      printf 'READY=1 VBUS=0 DEVICE=1 PULLUP=0 STATE=0 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=0 DEVCTL=80 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000\n'
     fi; return 0;;
   esac
   command "$@"; return $?;;
  blockdev|mount|sync) return 0;;
  --list) printf 'awk\nblockdev\ncat\nhead\nmkdir\nmount\nmv\nreadlink\nrm\nsh\nsync\ntimeout\numount\n'; return 0;;
  *) command "$@"; return $?;;
 esac
}
find_sd() { printf '%s\n' "$card"; }
audio_devices_valid() { return 0; }
audio_lun_empty() { return 0; }
not_mounted() { return 0; }
stop_local() { mounted=0; return 0; }
mount_local() { mounted=1; mounted_dev=/dev/mmcblk1p1; return 0; }
backup_sd_config_impl
''')

        # 1. PC USB host connected -> must refuse and keep request pending, no SD writes.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'usb_connected'], check=True)
        assert 'WAIT: odłącz kabel USB od PC' in (log / 'sd-config-backup.txt').read_text()
        assert (log / 'sd-config-backup-request').exists()
        assert not (mp / 'nano-home.conf').exists()

        # 2. Unmarked card -> must refuse and keep request pending.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'unmarked'], check=True)
        assert 'PD10-LOG.OK' in (log / 'sd-config-backup.txt').read_text()
        assert (log / 'sd-config-backup-request').exists()
        assert not (mp / 'nano-home.conf').exists()

        # 3. Wall charger (VBUS=3, UDC 'not attached', STATE=0, FADDR=00, empty LUN) -> MUST succeed!
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'wall_charger'], check=True)
        status = (log / 'sd-config-backup.txt').read_text()
        assert 'SD CONFIG BACKUP OK: zapisano ' in status and 'pd10-vault.db' in status, status
        assert not (log / 'sd-config-backup-request').exists()
        assert allow_writes.read_text().strip() == '0'
        assert (mp / 'pd10-smb-secret').read_text() == 'pass=TopSecretSMB\n'
        assert (mp / 'pd10-smb-photo-secret').read_text() == 'pass=PhotoSecret42\n'
        assert (mp / 'pd10-ha-token').read_text() == 'token=HaLongLivedToken123\n'
        assert 'refresh=ref1' in (mp / 'pd10-spotify-token').read_text()
        assert (mp / 'pd10-web-pass').read_text().startswith('sha256$')
        vault = (mp / 'pd10-vault.db').read_text()
        assert 'PD10_VAULT=1' in vault and 'pd10-ha-token' in vault and 'pd10-web-pass' in vault

        # 3b. Wall charger with UDC 'powered' (VBUS=3, STATE=2, FADDR=00, empty LUN) -> MUST succeed!
        for fn in ('nano-home.conf', 'pd10-smb-secret', 'pd10-smb-photo-secret', 'pd10-ha-token', 'pd10-spotify-token', 'pd10-web-pass', 'pd10-wpa.conf', 'pd10-vault.db'):
            (mp / fn).unlink()
        (log / 'sd-config-backup-request').write_text('1\n')
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'wall_charger_powered'], check=True)
        status = (log / 'sd-config-backup.txt').read_text()
        assert 'SD CONFIG BACKUP OK: zapisano ' in status and 'pd10-vault.db' in status, status
        assert not (log / 'sd-config-backup-request').exists()

        # 4. Battery / unplugged (VBUS=0) -> writes vault files, sanitizes WPA, re-locks write gate, clears snapshot & request.
        for fn in ('nano-home.conf', 'pd10-smb-secret', 'pd10-smb-photo-secret', 'pd10-ha-token', 'pd10-spotify-token', 'pd10-web-pass', 'pd10-wpa.conf', 'pd10-vault.db'):
            (mp / fn).unlink()
        (log / 'sd-config-backup-request').write_text('1\n')
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'ok'], check=True)
        status = (log / 'sd-config-backup.txt').read_text()
        assert 'SD CONFIG BACKUP OK: zapisano ' in status and 'pd10-vault.db' in status, status
        assert not (log / 'sd-config-backup-request').exists()
        assert not (log / '.sd-cfg-snapshot').exists()
        assert allow_writes.read_text().strip() == '0'
        assert write_cid.read_text().strip() == '00112233445566778899aabbccddeeff'
        assert 'smb_share=\\\\pliki\\Dane\\PD10\\Logs' in (mp / 'nano-home.conf').read_text()
        assert (mp / 'pd10-smb-secret').read_text() == 'pass=TopSecretSMB\n'
        wpa_saved = (mp / 'pd10-wpa.conf').read_text()
        assert 'ssid=4d794e6574' in wpa_saved and 'psk="MyWifiPass99"' in wpa_saved
        assert 'ctrl_interface' not in wpa_saved and 'opensc_engine_path' not in wpa_saved
    print('PASS: usb-storage.sh SD config backup enforces USB/marker/gate checks, sanitizes WPA and cleans snapshot')


def test_build_tag_and_media_wiring() -> None:
    media = (P / 'media-worker.sh').read_text()
    assert 'net_copy "$ROOT/pd10-smb-secret" pd10-smb-secret 512' in media
    assert 'net_copy "$ROOT/pd10-smb-photo-secret" pd10-smb-photo-secret 512' in media
    assert 'net_copy "$ROOT/pd10-ha-token" pd10-ha-token 512' in media
    assert 'net_copy "$ROOT/pd10-spotify-token" pd10-spotify-token 8192' in media
    assert 'net_copy "$ROOT/pd10-web-pass" pd10-web-pass 512' in media
    assert 'net_copy "$ROOT/pd10-vault.db" pd10-vault.db 2048' in media
    assert 'net_copy "$ROOT/pd10-wpa.conf" pd10-wpa.conf 8192' in media
    assert 'smb-photo-active' in media
    init_sh = (P / 'init').read_text()
    assert '/etc/pd10-build-tag' in init_sh and 'build-tag.txt' in init_sh
    nanonet = (P / 'nanonet/nano-net.c').read_text()
    assert 'Zainstalowany build:' in nanonet and 'sd_backup_config' in nanonet
    assert '"pd10-smb-secret"' in nanonet
    assert 'ota_reboot' in nanonet and 'ota_reboot_recovery' in nanonet and 'rtc_reboot_mode' in nanonet
    clk_src = (P / 'module/clk-mt6575-pd10.c').read_text()
    assert 'rtc_reboot_mode' in clk_src and '0x0010U' in clk_src and '0x0030U' in clk_src
    ota_h = (P / 'nanonet/ota-github.h').read_text()
    assert 'ota_update_build_tag' in ota_h
    print('PASS: build-tag and SD config restore/backup wiring verified across init, media-worker, nano-net and ota-github')


def test_c_helpers() -> None:
    import shlex
    cc = shlex.split(os.environ.get('CC', 'cc'))
    wifi_src = (P / 'home/wifi-backend.h').read_text()
    a = wifi_src.index('static void wifi_stage_ram_profile(')
    b = wifi_src.index('\nstatic int wifi_decode_ssid(', a)
    wifi_snippet = wifi_src[a:b]

    ota_src = (P / 'nanonet/ota-github.h').read_text()
    oa = ota_src.index('static int ota_join2(')
    ob = ota_src.index('\nstatic void ota_refresh_sgx_probe_log(', oa)
    ota_join = ota_src[oa:ob]
    ua = ota_src.index('static void ota_update_build_tag(')
    ub = ota_src.index('\n}\n', ua) + 2
    ota_tag = ota_src[ua:ub]

    code = r'''
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
enum { W_OPEN, W_PSK };
struct wifi_credentials { char ssid[33], pass[65]; int security, hidden; };
static void wifi_clear(void *ptr, size_t n){ volatile unsigned char *p=ptr; while(n--)*p++=0; }
static int wifi_hex_digit(unsigned char c){ if(c>='0'&&c<='9')return c-'0'; if(c>='a'&&c<='f')return c-'a'+10; if(c>='A'&&c<='F')return c-'A'+10; return -1; }
static int wifi_psk_valid(const char *s){ size_t n=strlen(s); if(n==64){ for(size_t i=0;i<n;i++)if(wifi_hex_digit((unsigned char)s[i])<0)return 0; return 1; } if(n<8||n>63)return 0; for(size_t i=0;i<n;i++)if((unsigned char)s[i]<32||(unsigned char)s[i]>126)return 0; return 1; }
''' + wifi_snippet + '\n' + ota_join + '\n' + ota_tag + r'''
int main(int argc, char **argv) {
 assert(argc == 2);
 struct wifi_credentials c = {.ssid="MyWiFi", .pass="SecretPass99", .security=W_PSK, .hidden=1};
 wifi_stage_ram_profile(argv[1], &c);
 char p[PATH_MAX];
 snprintf(p, sizeof p, "%s/wpa-ram-profile.conf", argv[1]);
 struct stat st;
 assert(lstat(p, &st) == 0 && (st.st_mode & 07777) == 0600);
 FILE *f = fopen(p, "r"); assert(f);
 char buf[256] = {0}; size_t nr = fread(buf, 1, sizeof buf - 1, f); fclose(f);
 assert(nr > 0);
 assert(strstr(buf, "ssid=4d7957694669") != NULL);
 assert(strstr(buf, "scan_ssid=1") != NULL);
 assert(strstr(buf, "psk=\"SecretPass99\"") != NULL);

 ota_update_build_tag(argv[1], "b125-abcdef0");
 snprintf(p, sizeof p, "%s/build-tag.txt", argv[1]);
 f = fopen(p, "r"); assert(f);
 memset(buf, 0, sizeof buf); nr = fread(buf, 1, sizeof buf - 1, f); fclose(f);
 assert(nr > 0 && strcmp(buf, "b125-abcdef0 (RAM)\n") == 0);
 return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-c-helpers-') as td:
        t = Path(td)
        cfile = t / 'helpers.c'
        exe = t / 'helpers'
        cfile.write_text(code)
        subprocess.run([*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', str(cfile), '-o', str(exe)], check=True)
        subprocess.run([str(exe), str(t)], check=True)
    print('PASS: wifi_stage_ram_profile and ota_update_build_tag C helpers compiled and verified')


if __name__ == '__main__':
    test_wifi_sd_import()
    test_usb_storage_sd_backup()
    test_build_tag_and_media_wiring()
    test_c_helpers()
