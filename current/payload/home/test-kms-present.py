#!/usr/bin/env python3
"""Exercise the actual Linux presenter with synthetic DRM events and ioctl replies."""
import os, shlex, subprocess, sys, tempfile
from pathlib import Path

if not sys.platform.startswith("linux"):
    print("SKIP Linux DRM presenter")
    raise SystemExit(0)

source = r'''
#include <assert.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
static int mock_ioctl(int, unsigned long, void *);
static FILE *local_file(const char *path, const char *mode);
static int local_rename(const char *a, const char *b);
#define ioctl mock_ioctl
#define fopen local_file
#define rename local_rename
#include "kms-present.h"
#undef ioctl
#undef fopen
#undef rename

static FILE *local_file(const char *path, const char *mode)
{
 return fopen(strrchr(path, '/')+1, mode);
}
static int local_rename(const char *a, const char *b)
{
 return rename(strrchr(a, '/')+1, strrchr(b, '/')+1);
}
static int busy, fault, fail_import, fail_add;
static unsigned fb, closed;
static int mock_ioctl(int fd, unsigned long cmd, void *arg)
{
 assert(fd == kms_fd);
 if (cmd == KMS_IOCTL_PRIME_FD_TO_HND) {
  if (fail_import) { errno=EINVAL; return -1; }
  ((struct kms_prime_handle *)arg)->handle=5;
 } else if (cmd == KMS_IOCTL_ADDFB2) {
  if (fail_add) { errno=EINVAL; return -1; }
  ((struct kms_mode_fb_cmd2 *)arg)->fb_id=++fb;
 } else if (cmd == KMS_IOCTL_GEM_CLOSE) {
  closed++;
 } else if (cmd == KMS_IOCTL_PAGE_FLIP) {
  assert(((struct kms_mode_page_flip *)arg)->user_data == kms_cookie);
  if (busy) { busy--; errno=EBUSY; return -1; }
 } else if (cmd == DRM_IOCTL_PD10_SGX_KMS_STATUS) {
  struct drm_pd10_sgx_kms_status *st=arg;
  st->fb_id=fb;
  st->vsync=kms_vsync+1;
  st->error=fault;
 } else assert(cmd == KMS_IOCTL_RMFB);
 return 0;
}
static int present(unsigned pitch, unsigned fmt)
{
 int fd=open("/dev/null",O_RDONLY);
 int rc=kms_present_dmabuf(fd,1024,600,pitch,fmt);
 assert(fcntl(fd,F_GETFD)==-1 && errno==EBADF);
 return rc;
}
static void event(int out, uint64_t cookie)
{
 struct { uint32_t type,len; uint64_t cookie; uint32_t tail[4]; } ev={2,32,cookie,{0}};
 assert(write(out,&ev,sizeof ev)==sizeof ev);
 kms_drain_events();
}
int main(void)
{
 int fds[2];
 assert(!pipe(fds));
 kms_fd=fds[0]; kms_active=1; kms_start_ms=kms_mono_ms();
 busy=1;
 for (unsigned i=0; i<300; ++i) {
  assert(present(2048,KMS_FORMAT_RGB565));
  assert(kms_flip_pending && kms_confirmed==i && kms_queued==i+1);
  event(fds[1],kms_cookie-1);
  assert(kms_flip_pending && kms_confirmed==i);
  event(fds[1],kms_cookie);
  assert(!kms_flip_pending && kms_direct_gpu && kms_confirmed==i+1);
 }
 assert(closed==300 && kms_busy_count==1 && !kms_failed);
 char report[512]={0};
 FILE *f=fopen("sgx-kms.txt","r");
 assert(f && fread(report,1,sizeof(report)-1,f)>0);
 fclose(f);
 assert(strstr(report,"KMS_TEST=PASS") && strstr(report,"CONFIRMED=300 "));
 assert(!present(4096,KMS_FORMAT_RGB565));
 fail_import=1;
 assert(!present(2048,KMS_FORMAT_RGB565));
 fail_import=0; fail_add=1;
 assert(!present(2048,KMS_FORMAT_RGB565));
 fail_add=0; busy=4;
 assert(!present(2048,KMS_FORMAT_RGB565) && !kms_flip_pending && kms_queued==300);
 kms_failed=0;
 assert(present(4096,KMS_FORMAT_XRGB8888));
 event(fds[1],kms_cookie);
 assert(kms_confirmed==301 && !strcmp(kms_path(),"SGX_DRM_KMS_MDP"));
 fault=EIO;
 assert(present(4096,KMS_FORMAT_XRGB8888));
 event(fds[1],kms_cookie);
 assert(kms_failed && !kms_active && kms_confirmed==301);
 close(fds[1]);
 assert(!pipe(fds)); kms_fd=fds[0]; kms_active=1; kms_failed=0;
 assert(present(2048,KMS_FORMAT_RGB565));
 kms_flip_ts_ms-=301;
 kms_drain_events();
 assert(kms_failed && !kms_active && kms_timeouts==1 && kms_confirmed==301);
 close(fds[1]);
 puts("PASS: 300 mock PRIME flips, stale cookies, layout, import, addfb, busy, MDP, DPI error and timeout");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cc = shlex.split(os.environ.get("CC", "cc"))
    subprocess.run([*cc, "-Wall", "-Wextra", "-Werror", "-I", str(Path(__file__).resolve().parent),
                    "-x", "c", "-", "-o", "test"], cwd=tmp, input=source, text=True, check=True)
    subprocess.run(["./test"], cwd=tmp, check=True)
