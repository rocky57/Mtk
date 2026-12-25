#!/usr/bin/env python3
"""Host regression tests for current/payload/home/smb-log-ui.h (and nano-home.c on Linux)."""
import os
from pathlib import Path
import platform
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent

STANDALONE_STUBS = r'''
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define W 1024
#define H 600
static const char *music_run_dir = "/run/pd10";
static const char *key_rows[3][4] = {
 {"1234567890","qwertyuiop","asdfghjkl","zxcvbnm"},
 {"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
 {"!@#$%^&*()","-_=+[]{}\\|",";:'\",.<>?","`~/"}
};
static uint16_t rgb(unsigned r,unsigned g,unsigned b){return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));}
static void rect(int x,int y,int w,int h,uint16_t c){(void)x;(void)y;(void)w;(void)h;(void)c;}
static void text(int x,int y,const char *s,int sc,uint16_t c){(void)x;(void)y;(void)s;(void)sc;(void)c;}
static void text_clip(int x,int y,const char *s,int sc,uint16_t c,int x0,int y0,int x1,int y1){
 (void)x;(void)y;(void)s;(void)sc;(void)c;(void)x0;(void)y0;(void)x1;(void)y1;
}
static int text_wrap_clip(int x,int y,const char *s,int sc,uint16_t c,int cols,int rows,int x0,int y0,int x1,int y1){
 (void)x;(void)y;(void)s;(void)sc;(void)c;(void)cols;(void)rows;(void)x0;(void)y0;(void)x1;(void)y1;return 1;
}
static int hit(int x,int y,int bx,int by,int bw,int bh){return x>=bx&&x<bx+bw&&y>=by&&y<by+bh;}
static void wifi_button(int x,int y,int w,int h,const char *label,int active,int scale){
 (void)x;(void)y;(void)w;(void)h;(void)label;(void)active;(void)scale;
}
static void bento_sub_bg(void){}
static void wifi_clear(void *p,size_t n){volatile unsigned char *v=p;while(n--)*v++=0;}
static time_t music_now(void){struct timespec t;return clock_gettime(CLOCK_MONOTONIC,&t)?0:t.tv_sec;}
static int music_path(char *out,size_t cap,const char *name){
 int n=snprintf(out,cap,"%s/%s",music_run_dir,name);return n>0&&(size_t)n<cap;
}
static int music_read(const char *name,char *out,size_t cap,struct stat *st_out){
 char p[PATH_MAX];if(!music_path(p,sizeof p,name))return 0;
 int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return 0;
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uintmax_t)st.st_size>=cap){close(fd);return 0;}
 size_t used=0,want=(size_t)st.st_size;
 while(used<want){ssize_t r=read(fd,out+used,want-used);if(r<0&&errno==EINTR)continue;if(r<=0){close(fd);return 0;}used+=(size_t)r;}
 close(fd);
 for(size_t i=0;i<used;i++)if(((unsigned char)out[i]<32&&out[i]!='\n')||out[i]==127)out[i]=' ';
 out[used]=0;if(st_out)*st_out=st;return 1;
}
#include "smb-log-ui.h"
'''

LINUX_PREFIX = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#define TEST_FULL_NANO_HOME 1
'''

COMMON_TESTS = r'''
#include <assert.h>

static void fixture(const char *name,const char *body){
 char path[PATH_MAX];assert(music_path(path,sizeof path,name));
 int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);assert(fd>=0);
 size_t n=strlen(body),off=0;while(off<n){ssize_t z=write(fd,body+off,n-off);assert(z>0);off+=(size_t)z;}
 assert(!close(fd));
}
static void remove_fixture(const char *name){
 char path[PATH_MAX];assert(music_path(path,sizeof path,name));assert(!unlink(path));
}
static int is_all_zero(const char *buf,size_t n){
 for(size_t i=0;i<n;i++)if(buf[i]!=0)return 0;
 return 1;
}

int main(int argc,char **argv){
 assert(argc==2);
 music_run_dir=argv[1];

 /* Verify late-start recovery: open before smb-settings.txt exists, tap reports clear status,
  * then smb-settings.txt appears and smb_ui_poll() auto-loads it cleanly. */
 smb_log_open();
 assert(smb_log_screen && !smb_ui_loaded);
 smb_log_touch(450,335);
 assert(!smb_ui_edit && strstr(smb_ui_status,"Czekam na usługę nano-net"));
 fixture("smb-settings.txt","PD10SMB 2 7 1 0\n\\\\pliki\\Dane\\PD10\\Logs\n\n");
 fixture("smb-log-status.txt","SMB LOGS OK: 5 files -> \\\\pliki\\Dane\\PD10\\Logs\\boot-deadbeef\n");
 assert(smb_ui_poll());
 assert(smb_ui_loaded && strstr(smb_ui_status,"gotowe"));
 smb_log_close();

#ifdef TEST_FULL_NANO_HOME
 photo_settings_screen=1;
 photo_settings_touch(750,240,100,time(NULL));
 assert(!photo_settings_screen && smb_log_screen && smb_ui_loaded);
 char pstate[PATH_MAX];assert(music_path(pstate,sizeof pstate,"photo-display.txt"));
 have_photo=1;force_day=1;photo_display_state(pstate,1797202800);
 char pd[256];assert(music_read("photo-display.txt",pd,sizeof pd,NULL));
 assert(strstr(pd,"VISIBLE=0 REASON=other-screen"));
#else
 smb_log_open();
 assert(smb_log_screen && smb_ui_loaded);
#endif

 (void)smb_ui_poll();
 assert(strstr(smb_live_status,"SMB LOGS OK: 5 files"));
 assert(smb_ui_enabled==1 && smb_ui_has_pass==0 && !strcmp(smb_ui_share,SMB_UI_DEFAULT_SHARE) && smb_ui_user[0]==0);
 smb_log_render();

 /* Direct tap on User and Password display rows opens editor focused on that field */
 smb_log_touch(100,235);
 assert(smb_ui_edit==1 && smb_field==1);
 smb_log_touch(900,30); /* WRÓĆ */
 assert(smb_ui_edit==0);
 smb_log_touch(600,235);
 assert(smb_ui_edit==1 && smb_field==2);
 smb_log_touch(900,30); /* WRÓĆ */
 assert(smb_ui_edit==0);

 /* Toggle auto-upload off -> dirty */
 smb_log_touch(100,335);
 assert(smb_ui_enabled==0 && smb_ui_dirty==1);

 /* Open touch keyboard editor */
 smb_log_touch(450,335);
 assert(smb_ui_edit==1 && smb_field==0);
 smb_log_render();

 /* Clear share, insert \\, type host\share via keyboard */
 smb_log_touch(900,520); /* CLEAR */
 assert(smb_edit_share[0]==0);
 smb_log_touch(100,210); /* WSTAW \\ */
 assert(!strcmp(smb_edit_share,"\\\\"));
 /* Type 'n','a','s' on layer 0: row 3 idx 5='n', row 2 idx 0='a', row 2 idx 1='s' */
 /* row 3 ("zxcvbnm", len=7): start=(1024-88*7)/2=204 -> idx 5 ('n') at x=204+5*88+20=664, y=310+3*46+10=458 */
 smb_log_touch(664,458);
 /* row 2 ("asdfghjkl", len=9): start=(1024-88*9)/2=116 -> idx 0 ('a') x=136, idx 1 ('s') x=224, y=310+2*46+10=412 */
 smb_log_touch(136,412);
 smb_log_touch(224,412);
 /* Switch to layer 2 (123/#) and type '\' (row 1 "-_=+[]{}\\|", len=10, start=72, idx 8 -> x=72+8*88+20=796, y=310+46+10=366) */
 smb_log_touch(240,520); /* 123 / # */
 assert(smb_keys==2);
 smb_log_touch(796,366);
 smb_log_touch(240,520); /* back to ABC */
 /* Type 'd' (row 2 idx 2: x=116+2*88+20=312, y=412) */
 smb_log_touch(312,412);
 assert(!strcmp(smb_edit_share,"\\\\nas\\d"));

 /* Select user field, type 'a' */
 smb_log_touch(100,150);
 assert(smb_field==1);
 smb_log_touch(136,412);
 assert(!strcmp(smb_edit_user,"a"));

 /* Select password field, type 's', test show/hide toggle, confirm fields */
 smb_log_touch(600,150);
 assert(smb_field==2);
 smb_log_touch(224,412);
 assert(!strcmp(smb_edit_pass,"s"));
 smb_log_touch(900,150); assert(smb_reveal==1);
 smb_log_render();
 smb_log_touch(900,150); assert(smb_reveal==0);

 /* Confirm fields (ZATWIERDŹ POLA) */
 smb_log_touch(550,210);
 assert(smb_ui_edit==0 && smb_ui_dirty==1 && smb_pass_mode==1);
 assert(!strcmp(smb_ui_share,"\\\\nas\\d") && !strcmp(smb_ui_user,"a") && !strcmp(smb_ui_pass,"s"));
 assert(is_all_zero(smb_edit_pass,sizeof smb_edit_pass));

 /* Save settings -> private 0600 mailbox */
 smb_log_touch(500,540);
 assert(smb_ui_pending==1 && smb_ui_pending_upload==0);
 char req[512];struct stat st;
 assert(music_read("smb-settings-action",req,sizeof req,&st));
 assert((st.st_mode&07777)==0600);
 assert(strstr(req,"PD10SMB 2 smb_") && strstr(req," SAVE 7 0 1\n\\\\nas\\d\na\ns\n"));

 /* Daemon acknowledges SAVED -> secrets zeroed in memory */
 char resp[128];snprintf(resp,sizeof resp,"PD10SMB 2 %s SAVED\n",smb_ui_id);
 remove_fixture("smb-settings-action");
 fixture("smb-settings-response.txt",resp);
 fixture("smb-settings.txt","PD10SMB 2 8 0 1\n\\\\nas\\d\na\n");
 assert(smb_ui_poll());
 assert(!smb_ui_pending && !smb_ui_dirty && smb_ui_generation==8 && smb_ui_has_pass==1);
 assert(is_all_zero(smb_ui_pass,sizeof smb_ui_pass));

 /* Test UPLOAD button */
 smb_log_touch(800,340);
 assert(smb_ui_pending==1 && smb_ui_pending_upload==1);
 assert(music_read("smb-settings-action",req,sizeof req,&st));
 assert((st.st_mode&07777)==0600 && strstr(req,"PD10SMB 2 smbu_") && strstr(req," UPLOAD\n"));
 snprintf(resp,sizeof resp,"PD10SMB 2 %s QUEUED\n",smb_ui_id);
 remove_fixture("smb-settings-action");
 fixture("smb-settings-response.txt",resp);
 assert(smb_ui_poll());
 assert(!smb_ui_pending && strstr(smb_ui_status,"Uruchomiono"));

 /* Test clear password + default reset + timeout cleanup */
 smb_log_touch(100,400); /* default share */
 assert(!strcmp(smb_ui_share,SMB_UI_DEFAULT_SHARE) && smb_ui_dirty==1);
 smb_log_touch(600,400); /* USUŃ HASŁO SMB */
 assert(smb_pass_mode==2);
 smb_log_touch(500,540); /* SAVE */
 assert(smb_ui_pending==1);
 assert(music_read("smb-settings-action",req,sizeof req,&st));
 assert(strstr(req," SAVE 8 0 2\n\\\\pliki\\Dane\\PD10\\Logs\na\n\n"));
 smb_ui_deadline=music_now()-1;
 assert(smb_ui_poll());
 assert(!smb_ui_pending && smb_ui_dirty && strstr(smb_ui_status,"Brak odpowiedzi"));
 char p[PATH_MAX];assert(music_path(p,sizeof p,"smb-settings-action"));
 assert(access(p,F_OK) && errno==ENOENT);

 /* Close screen clears state */
 smb_log_touch(900,30);
 assert(!smb_log_screen && !smb_ui_dirty && is_all_zero(smb_ui_pass,sizeof smb_ui_pass));

 puts("PASS: native SMB log settings UI, touch keyboard, secret zeroing, and private mailbox");
 return 0;
}
'''


def main():
    full_linux = platform.system() == 'Linux'
    code = (LINUX_PREFIX if full_linux else STANDALONE_STUBS) + COMMON_TESTS
    cc = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    with tempfile.TemporaryDirectory(prefix='pd10-smb-ui-') as td:
        root = Path(td)
        src = root / 'smb-ui.c'
        exe = root / 'smb-ui'
        src.write_text(code, encoding='utf-8')
        flags = ['-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-I', str(P)]
        if full_linux:
            flags = ['-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000'] + flags
        subprocess.run([*cc, *flags, str(src), '-o', str(exe)], check=True, timeout=60)
        subprocess.run([str(exe), str(root)], check=True, timeout=10)


if __name__ == '__main__':
    main()
