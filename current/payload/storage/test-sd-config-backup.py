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
    for secret in ('nano-home.conf', 'pd10-smb-secret', 'pd10-wpa.conf', 'wpa-ram-profile.conf'):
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
  blockdev|mount|sync) return 0;;
  --list) printf 'awk\nblockdev\ncat\nhead\nmkdir\nmount\nmv\nreadlink\nrm\nsh\nsync\ntimeout\numount\n'; return 0;;
  *) command "$@"; return $?;;
 esac
}
find_sd() { printf '%s\n' "$card"; }
audio_devices_valid() { return 0; }
audio_lun_empty() { return 0; }
audio_disconnected() { [ "$mode" != usb_connected ]; }
not_mounted() { return 0; }
stop_local() { mounted=0; return 0; }
mount_local() { mounted=1; mounted_dev=/dev/mmcblk1p1; return 0; }
backup_sd_config_impl
''')

        # 1. USB connected -> must refuse and keep request pending, no SD writes.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'usb_connected'], check=True)
        assert 'WAIT: odłącz kabel USB' in (log / 'sd-config-backup.txt').read_text()
        assert (log / 'sd-config-backup-request').exists()
        assert not (mp / 'nano-home.conf').exists()

        # 2. Unmarked card -> must refuse and keep request pending.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'unmarked'], check=True)
        assert 'PD10-LOG.OK' in (log / 'sd-config-backup.txt').read_text()
        assert (log / 'sd-config-backup-request').exists()
        assert not (mp / 'nano-home.conf').exists()

        # 3. Happy path -> writes all 3 files, sanitizes WPA, re-locks write gate, clears snapshot & request.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(etc), str(sysfs), 'ok'], check=True)
        status = (log / 'sd-config-backup.txt').read_text()
        assert 'SD CONFIG BACKUP OK: zapisano nano-home.conf pd10-smb-secret pd10-wpa.conf' in status, status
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
    assert 'net_copy "$ROOT/pd10-wpa.conf" pd10-wpa.conf 8192' in media
    init_sh = (P / 'init').read_text()
    assert '/etc/pd10-build-tag' in init_sh and 'build-tag.txt' in init_sh
    nanonet = (P / 'nanonet/nano-net.c').read_text()
    assert 'Zainstalowany build:' in nanonet and 'sd_backup_config' in nanonet
    assert '"pd10-smb-secret"' in nanonet
    ota_h = (P / 'nanonet/ota-github.h').read_text()
    assert 'ota_update_build_tag' in ota_h
    print('PASS: build-tag and SD config restore/backup wiring verified across init, media-worker, nano-net and ota-github')


if __name__ == '__main__':
    test_wifi_sd_import()
    test_usb_storage_sd_backup()
    test_build_tag_and_media_wiring()
