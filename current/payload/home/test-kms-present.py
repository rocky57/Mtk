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
static unsigned fb, closed, modesets, active_fb;
static uint32_t fb_formats[320], scanout_format = KMS_FORMAT_RGB565;
static int mock_ioctl(int fd, unsigned long cmd, void *arg)
{
 assert(fd == kms_fd);
 if (cmd == KMS_IOCTL_PRIME_FD_TO_HND) {
  if (fail_import) { errno=EINVAL; return -1; }
  ((struct kms_prime_handle *)arg)->handle=5;
 } else if (cmd == KMS_IOCTL_ADDFB2) {
  if (fail_add) { errno=EINVAL; return -1; }
  struct kms_mode_fb_cmd2 *new_fb=arg;
  new_fb->fb_id=++fb;
  assert(fb < sizeof(fb_formats) / sizeof(fb_formats[0]));
  fb_formats[fb]=new_fb->pixel_format;
 } else if (cmd == KMS_IOCTL_GEM_CLOSE) {
  closed++;
 } else if (cmd == KMS_IOCTL_SETCRTC) {
  const struct kms_mode_crtc *crtc=arg;
  assert(crtc->mode_valid && crtc->crtc_id==kms_crtc_id && crtc->count_connectors==1);
  assert(crtc->mode.hdisplay==1024 && crtc->mode.vdisplay==600);
  assert(*(uint32_t *)(uintptr_t)crtc->set_connectors_ptr==kms_connector_id);
  active_fb=crtc->fb_id;
  scanout_format=fb_formats[active_fb];
  modesets++;
 } else if (cmd == KMS_IOCTL_PAGE_FLIP) {
  const struct kms_mode_page_flip *pf=arg;
  assert(pf->user_data==kms_cookie);
  if (fb_formats[pf->fb_id]!=scanout_format) { errno=EINVAL; return -1; }
  if (busy) { busy--; errno=EBUSY; return -1; }
  active_fb=pf->fb_id;
 } else if (cmd == DRM_IOCTL_PD10_SGX_KMS_STATUS) {
  struct drm_pd10_sgx_kms_status *st=arg;
  st->fb_id=active_fb;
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
 kms_crtc_id=11; kms_connector_id=17;
 kms_mode.hdisplay=1024; kms_mode.vdisplay=600;
 kms_current_format=KMS_FORMAT_RGB565;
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
 assert(modesets==1 && !kms_flip_pending && kms_current_format==KMS_FORMAT_XRGB8888);
 assert(kms_confirmed==301 && !strcmp(kms_path(),"SGX_DRM_KMS_MDP"));
 assert(present(4096,KMS_FORMAT_XRGB8888));
 assert(modesets==1 && kms_flip_pending && kms_confirmed==301);
 event(fds[1],kms_cookie);
 assert(kms_confirmed==302);
 kms_fb_id[kms_back]=++fb;
 fb_formats[fb]=KMS_FORMAT_RGB565;
 kms_map[kms_back]=(void *)1;
 assert(kms_flip_direct(0,0,1024,600));
 kms_map[kms_back ^ 1]=NULL;
 assert(modesets==2 && !kms_flip_pending && kms_current_format==KMS_FORMAT_RGB565);
 assert(!strcmp(kms_path(),"DRM_KMS_CPU"));
 fault=EIO;
 assert(!present(4096,KMS_FORMAT_XRGB8888));
 assert(modesets==3 && kms_failed && !kms_active && kms_confirmed==302);
 close(fds[1]);
 assert(!pipe(fds)); kms_fd=fds[0]; kms_active=1; kms_failed=0;
 scanout_format=kms_current_format=KMS_FORMAT_RGB565;
 assert(present(2048,KMS_FORMAT_RGB565));
 kms_flip_ts_ms-=301;
 kms_drain_events();
 assert(kms_failed && !kms_active && kms_timeouts==1 && kms_confirmed==302);
 close(fds[1]);
 puts("PASS: 300 PRIME flips, RGB565/XR24 transitions, stale cookies, cleanup, DPI error and timeout");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cc = shlex.split(os.environ.get("CC", "cc"))
    subprocess.run([*cc, "-Wall", "-Wextra", "-Werror", "-I", str(Path(__file__).resolve().parent),
                    "-x", "c", "-", "-o", "test"], cwd=tmp, input=source, text=True, check=True)
    subprocess.run(["./test"], cwd=tmp, check=True)
