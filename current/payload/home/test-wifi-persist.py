#!/usr/bin/env python3
"""Exercise production Wi-Fi profile persistence decisions without a radio."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
source = (ROOT / 'wifi-backend.h').read_text()

def extract(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]

production = (
    extract('static void wifi_clear(', '\n')
    + extract('static int wifi_persistent_storage(', '\n')
    + extract('static int wifi_hex_digit(', '\n')
    + extract('static int wifi_psk_valid(', '\n')
    + extract('static int wifi_connect(', '\nstatic struct wifi_result')
)
sync_production = extract('static int wifi_sync_profile_at(', '\nstatic int wifi_sync_profile(')
prefix = r'''
#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W_OPEN, W_PSK };
struct wifi_ctrl { int fd; };
struct wifi_result { char message[80]; };
struct wifi_credentials { char ssid[33], pass[65]; int security, hidden; };
static char commands[1024];
static int fail_save;
static int sync_ok=1;
static void wifi_msg(struct wifi_result *r,const char *s)
{ snprintf(r->message,sizeof(r->message),"%s",s); }
static int wifi_cmd(struct wifi_ctrl *c,const char *cmd,char *buf,size_t cap)
{
 (void)c;
 size_t n=strlen(commands);
 snprintf(commands+n,sizeof(commands)-n,"%s%s\n",n?"|":"",cmd);
 if(!strcmp(cmd,"ADD_NETWORK")){snprintf(buf,cap,"7\n");return 1;}
 snprintf(buf,cap,"OK\n");return 1;
}
static int wifi_ok(struct wifi_ctrl *c,const char *cmd)
{
 char b[128];
 return wifi_cmd(c,cmd,b,sizeof(b)) &&
        (!strcmp(cmd,"SAVE_CONFIG") ? !fail_save :
         !strcmp(b,"OK\n") || !strcmp(b,"OK"));
}
static int wifi_sync_profile(void){return sync_ok;}
'''
main = r'''
int main(int argc,char **argv)
{
 struct wifi_ctrl c={0};struct wifi_result r={0};
 struct wifi_credentials cred={.ssid="Test SSID",.pass="secret-passphrase",
                               .security=W_PSK,.hidden=1};
 if(argc!=2)return 64;
 if(!strcmp(argv[1],"persistent")||!strcmp(argv[1],"ram-fallback"))setenv("PD10_EMMC_STATE","rw",1);
 else unsetenv("PD10_EMMC_STATE");
 if(!strcmp(argv[1],"save-failure")){setenv("PD10_EMMC_STATE","rw",1);fail_save=1;}
 if(!strcmp(argv[1],"sync-failure")){setenv("PD10_EMMC_STATE","rw",1);sync_ok=0;}
 int rc=wifi_connect(&c,&cred,&r);
 printf("rc=%d\nmessage=%s\ncommands=%s\n",rc,r.message,commands);
 return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='pd10-wifi-persist-') as td:
    binary = Path(td) / 'test'
    compiler = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    (Path(td) / 'test.c').write_text(prefix + production + main)
    subprocess.run([*compiler, '-std=c99', '-O2', '-Wall', '-Wextra',
                    '-Werror', '-o', str(binary), str(Path(td) / 'test.c')],
                   check=True, timeout=30)
    mode = Path(td) / 'mode'
    mode.write_text('persistent\n')
    env = os.environ | {'PD10_WIFI_PROFILE_MODE_FILE': str(mode)}
    persistent = subprocess.check_output([binary, 'persistent'], text=True, env=env)
    assert 'rc=1\n' in persistent and 'profile saved root-only on eMMC' in persistent
    assert 'SAVE_CONFIG' in persistent
    assert 'secret-passphrase' not in persistent.split('message=', 1)[1].splitlines()[0]

    ram = subprocess.check_output([binary, 'ram'], text=True)
    assert 'profile is RAM-only and will be lost on restart' in ram and 'SAVE_CONFIG' not in ram

    failed = subprocess.check_output([binary, 'save-failure'], text=True, env=env)
    assert 'rc=1\n' in failed and 'profile was not saved' in failed
    assert 'SAVE_CONFIG' in failed
    mode.write_text('ram\n')
    fallback = subprocess.check_output([binary, 'ram-fallback'], text=True, env=env)
    assert 'profile is RAM-only' in fallback and 'SAVE_CONFIG' not in fallback
    mode.unlink()
    missing = subprocess.check_output([binary, 'persistent'], text=True, env=env)
    assert 'profile is RAM-only' in missing and 'SAVE_CONFIG' not in missing

print('PASS: persistent Wi-Fi profiles request SAVE_CONFIG; RAM mode does not; failures are explicit')

sync_harness = r'''
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
''' + sync_production + r'''
int main(int argc,char **argv){return argc==2&&wifi_sync_profile_at(argv[1])?0:1;}
'''
with tempfile.TemporaryDirectory(prefix='pd10-wifi-sync-') as td:
    directory = Path(td)
    binary = directory / 'sync-test'
    source_path = directory / 'sync-test.c'
    profile = directory / 'profile'
    profile.write_text('root-only profile\n')
    profile.chmod(0o600)
    source_path.write_text(sync_harness)
    subprocess.run([*compiler, '-std=c99', '-O2', '-Wall', '-Wextra',
                    '-Werror', '-o', str(binary), str(source_path)],
                   check=True, timeout=30)
    subprocess.run([binary, profile], check=True, timeout=5)
    profile.chmod(0o644)
    assert subprocess.run([binary, profile], timeout=5).returncode != 0
    profile.chmod(0o600)
    link = directory / 'profile-link'
    link.symlink_to(profile)
    assert subprocess.run([binary, link], timeout=5).returncode != 0

print('PASS: Wi-Fi config sync requires a regular root-only file and rejects symlinks')
