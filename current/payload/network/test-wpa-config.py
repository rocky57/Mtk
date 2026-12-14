#!/usr/bin/env python3
"""Compile and run the actual upstream WPA configuration parser and writer.

No radio, network interface, control socket or root privilege is required. The
upstream Makefile supplies the parser/crypto options from the production .config;
only the drivers and main() are replaced in a private host build. Runtime tests
with fake supplicants do not substitute for this toolchain publication gate.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


MAIN = r'''
#include "utils/includes.h"
#include "utils/common.h"
#include "utils/wpa_debug.h"
#include "config.h"
#include "config_ssid.h"
#include <sys/stat.h>

int main(int argc, char **argv)
{
    struct wpa_config *config;
    struct wpa_ssid *ssid;
    unsigned int networks = 0;
    int ret = 0;

    if (argc != 4)
        return 64;
    wpa_debug_level = MSG_ERROR;
    config = wpa_config_read(argv[1], NULL);
    if (!config)
        return 2;
    if (config->ap_scan != 1 || !config->ctrl_interface ||
        os_strcmp(config->ctrl_interface, argv[2]))
        ret = 3;
    for (ssid = config->ssid; ssid; ssid = ssid->next)
        networks++;
    umask(077);
    if (wpa_config_write(argv[3], config) != 0)
        ret = 4;
    if (!ret)
        printf("PD10_CONFIG_OK networks=%u ap_scan=1 write=enabled\n", networks);
    wpa_config_free(config);
    return ret;
}
'''


def native_config(production):
    lines = production.splitlines()
    if 'CONFIG_NO_CONFIG_WRITE=y' in lines:
        raise ValueError('Production WPA build must support persistent profiles')
    # These are transport/architecture settings, not configuration parser
    # feature switches. Everything else remains exactly as in the ARM build.
    lines = [line for line in lines if not (
        line.startswith('CONFIG_DRIVER_') or line.startswith('CONFIG_LIBNL') or
        re.match(r'^CFLAGS\s*\+=\s*-I/usr/include/libnl3\s*$', line) or
        line.startswith('LDFLAGS') or line.startswith('CONFIG_MAIN='))]
    lines += ['CONFIG_DRIVER_NONE=y', 'CONFIG_MAIN=pd10_config_check',
              'LDFLAGS += -Wl,--gc-sections']
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path,
                        help='unmodified wpa_supplicant source directory')
    parser.add_argument('--service', type=Path,
                        default=Path(__file__).with_name('wifi-service.sh'))
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    source = args.source.resolve()
    service = args.service.resolve()
    if args.jobs < 1 or args.jobs > 64:
        parser.error('--jobs must be between 1 and 64')
    for path in (source/'Makefile', source/'.config', source/'config.c',
                 source/'config_file.c', service):
        if not path.is_file():
            parser.error('Required source is missing: ' + str(path))
    production = (source/'.config').read_text()
    host_config = native_config(production)
    shell = shutil.which('sh')
    if shell is None:
        parser.error('sh is required to exercise the runtime config generator')

    with tempfile.TemporaryDirectory(prefix='pd10-wpa-parser-') as name:
        root = Path(name)
        copy = root/'source'
        # A separate tree prevents host objects from poisoning the ARM cache.
        shutil.copytree(source.parent, copy,
                        ignore=shutil.ignore_patterns('*.o', '*.d', 'build', '.git'))
        wpa = copy/source.name
        (wpa/'.config').write_text(host_config)
        (wpa/'pd10_config_check.c').write_text(MAIN)
        env = os.environ | {'LC_ALL': 'C'}
        compiler = os.environ.get('HOSTCC', 'cc')
        build = subprocess.run(['make', '-j'+str(args.jobs), 'CC='+compiler,
                                'wpa_supplicant'], cwd=wpa, env=env,
                               capture_output=True, text=True, timeout=240)
        if build.returncode:
            raise SystemExit('Actual WPA parser build failed:\n' +
                             (build.stdout + build.stderr)[-20000:])
        binary = wpa/'wpa_supplicant'
        control = str(root/'ctrl')
        generated = subprocess.check_output(
            [shell, str(service), '--print-config'], text=True,
            env=env | {'PD10_CTRL': control}, timeout=5)
        if not generated:
            raise SystemExit('Runtime service returned an empty config')
        fixture_network = ('network={\nssid="pd10-parser-fixture"\n'
                           'psk=' + '12'*32 + '\nproto=RSN\n'
                           'key_mgmt=WPA-PSK\npairwise=CCMP\ngroup=CCMP\n}\n')
        persistent = generated.replace('update_config=0', 'update_config=1') + fixture_network
        cases = [
            ('runtime', generated, 0, 'networks=0'),
            ('persistent-wpa2', persistent, 0, 'networks=1'),
            ('invalid', generated+'pd10_unknown_field=1\n',
             2, 'unknown global field'),
        ]
        for label, content, status, message in cases:
            config = root/(label+'.conf')
            config.write_text(content)
            written = root/(label+'-written.conf')
            result = subprocess.run([str(binary), str(config), control,
                                     str(written)], env=env,
                                    capture_output=True, text=True, timeout=5)
            output = result.stdout + result.stderr
            if result.returncode != status or message not in output:
                raise SystemExit('Actual WPA parser case failed: '+label+'\n'+output)
            if (status == 0) != written.exists():
                raise SystemExit('Actual WPA config writer case failed: '+label)
            if label == 'persistent-wpa2':
                if 'ssid="pd10-parser-fixture"' not in written.read_text():
                    raise SystemExit('Persistent WPA profile was not serialized')
                if written.stat().st_mode & 0o777 != 0o600:
                    raise SystemExit('Persistent WPA profile mode is not 0600')
            print('PASS: actual upstream WPA parser '+label)
    print('PASS: runtime and persistent WPA configs parse and serialize with '
          'root-only permissions; parser only, no RF/association claim.')


if __name__ == '__main__':
    main()
