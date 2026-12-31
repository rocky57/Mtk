#!/usr/bin/env python3
"""Host regression tests for current/payload/home/ota-ui.h (and nano-home.c on Linux)."""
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
static uint16_t rgb(unsigned r,unsigned g,unsigned b){return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));}
static void rect(int x,int y,int w,int h,uint16_t c){(void)x;(void)y;(void)w;(void)h;(void)c;}
static void text(int x,int y,const char *s,int sc,uint16_t c){(void)x;(void)y;(void)s;(void)sc;(void)c;}
static int text_wrap_clip(int x,int y,const char *s,int sc,uint16_t c,int cols,int rows,int x0,int y0,int x1,int y1){
 (void)x;(void)y;(void)s;(void)sc;(void)c;(void)cols;(void)rows;(void)x0;(void)y0;(void)x1;(void)y1;return 1;
}
static int hit(int x,int y,int bx,int by,int bw,int bh){return x>=bx&&x<bx+bw&&y>=by&&y<by+bh;}
static int stub_active_btn_count;
static char stub_active_btn_label[64];
static void wifi_button(int x,int y,int w,int h,const char *label,int active,int scale){
 (void)x;(void)y;(void)w;(void)h;(void)scale;
 if(active){stub_active_btn_count++;snprintf(stub_active_btn_label,sizeof stub_active_btn_label,"%s",label?label:"");}
}
static void bento_sub_bg(void){}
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
 close(fd);out[used]=0;if(st_out)*st_out=st;return 1;
}
#include "ota-ui.h"
'''

LINUX_PREFIX = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#define TEST_FULL_NANO_HOME 1
'''

COMMON_TESTS = r'''
#include <assert.h>
#include <ctype.h>

static void write_file(const char *name, const char *body) {
 char p[PATH_MAX]; assert(music_path(p, sizeof p, name));
 int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); assert(fd >= 0);
 size_t n = strlen(body), off = 0;
 while (off < n) { ssize_t w = write(fd, body + off, n - off); assert(w > 0); off += (size_t)w; }
 assert(close(fd) == 0);
}

int main(int argc, char **argv) {
 assert(argc == 2);
 music_run_dir = argv[1];

 /* 0. Installed build tag + runtime revision loaded on open and refreshed on poll. */
 write_file("build-tag.txt", "b123-fdd39d1\n");
 write_file("runtime-revision.txt", "RUNTIME_REVISION=v32.21\n");
#ifdef TEST_FULL_NANO_HOME
 photo_settings_screen = 1;
 photo_settings_touch(120, 480, 100, 1000);
 assert(!photo_settings_screen && ota_screen);
#else
 ota_ui_open();
 assert(ota_screen);
#endif
 assert(!strcmp(ota_build_info, "Zainstalowany build: b123-fdd39d1 (v32.21)"));
 ota_ui_render();

 /* Build tag updates live (e.g. after RAM Hot-OTA). */
 write_file("build-tag.txt", "b124-9999999 (RAM)\n");
 assert(ota_ui_poll() == 1);
 assert(!strcmp(ota_build_info, "Zainstalowany build: b124-9999999 (RAM) (v32.21)"));

 /* Tap SD config backup button -> writes 0600 sd-config-backup-request and polls live status. */
 ota_ui_touch(700, 410);
 {
  char breq[32] = "";
  struct stat bst;
  assert(music_read("sd-config-backup-request", breq, sizeof breq, &bst));
  assert((bst.st_mode & 07777) == 0600);
  assert(!strcmp(breq, "1\n"));
 }
 write_file("sd-config-backup.txt", "SD CONFIG BACKUP OK: zapisano nano-home.conf pd10-smb-secret pd10-wpa.conf\n");
 assert(ota_ui_poll() == 1);
 assert(strstr(ota_sd_backup_status, "SD CONFIG BACKUP OK:") != NULL);

 /* 1. Tap CHECK button -> writes 0600 mailbox request, rejects overlapping tap. */
 ota_ui_touch(200, 340);
 assert(ota_ui_pending);
#ifndef TEST_FULL_NANO_HOME
 stub_active_btn_count = 0;
 stub_active_btn_label[0] = 0;
 ota_ui_render();
 assert(stub_active_btn_count == 1 && !strcmp(stub_active_btn_label, "SPRAWDŹ GITHUB"));
#endif
 for (size_t i = 0; ota_ui_id[i]; i++)
  assert(isalnum((unsigned char)ota_ui_id[i]) || ota_ui_id[i] == '_');
 char req[128] = "";
 struct stat st;
 assert(music_read("ota-action", req, sizeof req, &st));
 assert((st.st_mode & 07777) == 0600);
 char expected[128];
 snprintf(expected, sizeof expected, "PD10OTA 1 %s CHECK\n", ota_ui_id);
 assert(!strcmp(req, expected));

 /* Overlapping APPLY tap while pending must not overwrite mailbox. */
 ota_ui_touch(700, 340);
 assert(music_read("ota-action", req, sizeof req, NULL));
 assert(!strcmp(req, expected));

 /* Service responds QUEUED and updates ota-status.txt. */
 char resp[128];
 snprintf(resp, sizeof resp, "PD10OTA 1 %s QUEUED\n", ota_ui_id);
 write_file("ota-response.txt", resp);
 write_file("ota-status.txt", "OTA AVAILABLE: b55-1234567 (v32.21) 1/4 (pd10-sgx-probe.ko) kernel=OK\n");
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);
 assert(strstr(ota_live_status, "OTA AVAILABLE: b55-1234567") != NULL);

 /* 2. Tap APPLY button -> writes APPLY request, handles OFFLINE cleanly. */
 ota_ui_touch(700, 340);
 assert(ota_ui_pending);
 assert(music_read("ota-action", req, sizeof req, NULL));
 snprintf(expected, sizeof expected, "PD10OTA 1 %s APPLY\n", ota_ui_id);
 assert(!strcmp(req, expected));
 snprintf(resp, sizeof resp, "PD10OTA 1 %s OFFLINE\n", ota_ui_id);
 write_file("ota-response.txt", resp);
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);
 assert(strstr(ota_ui_hint, "Brak Wi-Fi") != NULL);

 /* 3. Tap FLASH RECOVERY (eMMC) button -> writes FLASH_RECOVERY request. */
 ota_ui_touch(500, 410);
 assert(ota_ui_pending);
 assert(music_read("ota-action", req, sizeof req, NULL));
 snprintf(expected, sizeof expected, "PD10OTA 1 %s FLASH_RECOVERY\n", ota_ui_id);
 assert(!strcmp(req, expected));
 snprintf(resp, sizeof resp, "PD10OTA 1 %s QUEUED\n", ota_ui_id);
 write_file("ota-response.txt", resp);
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);

 /* 3b. Tap REBOOT and REBOOT RECOVERY buttons -> write REBOOT / REBOOT_RECOVERY requests. */
 ota_ui_touch(200, 480);
 assert(ota_ui_pending);
 assert(music_read("ota-action", req, sizeof req, NULL));
 snprintf(expected, sizeof expected, "PD10OTA 1 %s REBOOT\n", ota_ui_id);
 assert(!strcmp(req, expected));
 snprintf(resp, sizeof resp, "PD10OTA 1 %s QUEUED\n", ota_ui_id);
 write_file("ota-response.txt", resp);
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);

 ota_ui_touch(700, 480);
 assert(ota_ui_pending);
 assert(music_read("ota-action", req, sizeof req, NULL));
 snprintf(expected, sizeof expected, "PD10OTA 1 %s REBOOT_RECOVERY\n", ota_ui_id);
 assert(!strcmp(req, expected));
 snprintf(resp, sizeof resp, "PD10OTA 1 %s QUEUED\n", ota_ui_id);
 write_file("ota-response.txt", resp);
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);

 /* 4. Timeout cleans up unclaimed mailbox file. */
 ota_ui_touch(200, 340);
 assert(ota_ui_pending);
 ota_ui_deadline = music_now() - 1;
 assert(ota_ui_poll() == 1);
 assert(!ota_ui_pending);
 assert(!music_read("ota-action", req, sizeof req, NULL));

 /* 5. BACK button closes OTA screen. */
 ota_ui_touch(900, 40);
 assert(!ota_screen);
 return 0;
}
'''


def main() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    full_linux = platform.system() == 'Linux'
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        src = tmp / 'ota_ui_test.c'
        exe = tmp / 'ota_ui_test'
        run_dir = tmp / 'run'
        run_dir.mkdir()
        code = (LINUX_PREFIX if full_linux else STANDALONE_STUBS) + COMMON_TESTS
        src.write_text(code, encoding='utf-8')
        flags = ['-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-I', str(P)]
        if full_linux:
            flags.extend(['-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000'])
        subprocess.run([*cc, *flags, str(src), '-o', str(exe)], check=True)
        subprocess.run([str(exe), str(run_dir)], check=True)
    mode = 'full nano-home.c' if full_linux else 'standalone ota-ui.h'
    print(f'PASS: OTA touchscreen UI mailbox, hit-tests, timeout cleanup ({mode})')


if __name__ == '__main__':
    main()
