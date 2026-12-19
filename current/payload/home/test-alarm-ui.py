#!/usr/bin/env python3
"""Exercise native alarm settings controls and the private save request."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent
HARNESS = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#include <assert.h>

static void fixture(const char *name,const char *body){
 char path[PATH_MAX];assert(music_path(path,sizeof path,name));
 int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);assert(fd>=0);
 size_t n=strlen(body),off=0;while(off<n){ssize_t z=write(fd,body+off,n-off);assert(z>0);off+=(size_t)z;}
 assert(!close(fd));
}
static void remove_fixture(const char *name){char path[PATH_MAX];assert(music_path(path,sizeof path,name));assert(!unlink(path));}
int main(int argc,char **argv){
 assert(argc==2);music_run_dir=argv[1];
 fixture("alarm-settings.txt","PD10ALARM 1 14 0 6 30 62 2 25\n");
 alarm_settings_open();assert(alarm_settings_screen&&alarm_settings_loaded&&!alarm_settings_dirty);
 assert(!alarm_enabled&&alarm_hour==6&&alarm_minute==30&&alarm_days==62&&alarm_source==2&&alarm_volume==25);
 alarm_settings_touch(40,140);assert(alarm_enabled&&alarm_settings_dirty);
 alarm_settings_touch(270,190);assert(alarm_hour==5);
 alarm_settings_touch(430,190);assert(alarm_hour==6);
 alarm_settings_touch(530,190);assert(alarm_minute==29);
 alarm_settings_touch(700,190);assert(alarm_minute==30);
 int days=alarm_days;alarm_settings_touch(45,280);assert(alarm_days==(days^1));
 days=alarm_days;alarm_settings_touch(0,280);alarm_settings_touch(160,280);assert(alarm_days==days);
 alarm_settings_touch(900,380);assert(alarm_source==3);
 alarm_settings_touch(500,475);assert(alarm_volume==26);
 for(int i=0;i<60;i++)alarm_settings_touch(500,475);assert(alarm_volume==70);
 for(int i=0;i<80;i++)alarm_settings_touch(300,475);assert(alarm_volume==1);
 assert(alarm_settings_send()&&alarm_settings_pending);
 char request[256];struct stat st;assert(music_read("alarm-settings-action",request,sizeof request,&st));
 assert((st.st_mode&07777)==0600&&strstr(request,"PD10ALARM 1 alarm_"));
 assert(strstr(request," 14 1 6 30 ")&&strstr(request," 63 3 1\n"));
 assert(!alarm_settings_send());
 alarm_settings_touch(900,40);assert(!alarm_settings_screen&&alarm_settings_pending);
 alarm_settings_open();assert(alarm_settings_screen&&alarm_settings_pending&&!alarm_settings_send());
 char response[96];snprintf(response,sizeof response,"PD10ALARM 1 %s SAVED\n",alarm_settings_id);
 remove_fixture("alarm-settings-action");fixture("alarm-settings-response.txt",response);
 fixture("alarm-settings.txt","PD10ALARM 1 15 1 6 30 63 3 1\n");
 assert(alarm_settings_poll());assert(!alarm_settings_pending&&!alarm_settings_dirty&&alarm_settings_generation==15);
 assert(alarm_enabled&&alarm_hour==6&&alarm_minute==30&&alarm_days==63&&alarm_source==3&&alarm_volume==1);
 alarm_settings_touch(40,140);assert(alarm_settings_dirty&&alarm_settings_send());
 char failed[96];snprintf(failed,sizeof failed,"PD10ALARM 1 %s FAILED\n",alarm_settings_id);
 remove_fixture("alarm-settings-action");fixture("alarm-settings-response.txt",failed);
 assert(alarm_settings_poll());assert(!alarm_settings_pending&&alarm_settings_dirty);
 alarm_settings_touch(40,140);assert(!alarm_settings_dirty);
 alarm_settings_open();alarm_settings_touch(45,280);alarm_settings_touch(45,280);
 assert(alarm_days==63&&!alarm_settings_dirty);
 alarm_settings_touch(40,140);assert(alarm_settings_dirty&&alarm_settings_send());
 alarm_settings_deadline=music_now()-1;assert(alarm_settings_poll());
 assert(!alarm_settings_pending&&alarm_settings_dirty&&strstr(alarm_settings_status,"Brak odpowiedzi"));
 char pending_path[PATH_MAX];assert(music_path(pending_path,sizeof pending_path,"alarm-settings-action"));
 assert(access(pending_path,F_OK)&&errno==ENOENT);
 alarm_settings_touch(900,40);assert(!alarm_settings_screen&&!alarm_settings_dirty);
 /* Home-screen clock alarm badge updates via poll (including web-panel updates) */
 char badge[96];
 fixture("alarm-settings.txt","PD10ALARM 1 16 0 7 15 62 2 25\n");
 assert(alarm_settings_poll());assert(!alarm_home_active()&&!alarm_home_badge(badge,sizeof badge,0));
 fixture("alarm-settings.txt","PD10ALARM 1 17 1 7 15 62 2 25\n");
 assert(alarm_settings_poll());assert(alarm_home_active()&&alarm_home_badge(badge,sizeof badge,0));
 assert(!strcmp(badge,"BUDZIK 07:15 (PN-PT)"));
 assert(alarm_home_badge(badge,sizeof badge,1)&&!strcmp(badge,"BUDZIK 07:15 (DRZEMKA)"));
 fixture("alarm-settings.txt","PD10ALARM 1 18 1 8 0 127 2 25\n");
 assert(alarm_settings_poll()&&alarm_home_badge(badge,sizeof badge,0)&&!strcmp(badge,"BUDZIK 08:00 (CODZIENNIE)"));
 fixture("alarm-settings.txt","PD10ALARM 1 19 1 9 45 65 2 25\n");
 assert(alarm_settings_poll()&&alarm_home_badge(badge,sizeof badge,0)&&!strcmp(badge,"BUDZIK 09:45 (WEEKEND)"));
 fixture("alarm-settings.txt","PD10ALARM 1 20 1 6 5 10 2 25\n");
 assert(alarm_settings_poll()&&alarm_home_badge(badge,sizeof badge,0)&&!strcmp(badge,"BUDZIK 06:05 (PN,ŚR)"));
 render(1797246000,1); /* Day mode with active alarm badge */
 render(1797289200,1); /* Night mode with active alarm badge */
 puts("PASS: native alarm settings touch, bounds, private mailbox, home badge, and ACK refresh");return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='pd10-alarm-ui-') as td:
    root = Path(td)
    source, binary = root / 'alarm-ui.c', root / 'alarm-ui'
    source.write_text(HARNESS, encoding='utf-8')
    cc = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    subprocess.run([*cc, '-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000',
                    '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                    '-I', str(P), str(source), '-o', str(binary)], check=True, timeout=60)
    subprocess.run([str(binary), str(root)], check=True, timeout=10)
