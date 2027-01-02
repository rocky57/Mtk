#!/usr/bin/env python3
"""Host behavioral tests for SD card health UI (sd-ui.h / settings-ui.h)
and usb-storage.sh SD verification/error detection against synthetic FAT32 images."""
import os, shlex, struct, subprocess, sys, tempfile
from pathlib import Path

home = Path(__file__).resolve().parent
payload = home.parent
usb_script = payload / 'usb-storage.sh'
cc = shlex.split(os.environ.get('CC', 'cc'))

def write_darwin_stubs(root: Path):
 lin = root / 'linux'
 lin.mkdir(parents=True, exist_ok=True)
 (lin / 'types.h').write_text('#pragma once\n#include <stdint.h>\ntypedef uint8_t __u8; typedef uint16_t __u16; typedef uint32_t __u32; typedef uint64_t __u64; typedef int32_t __s32;\n')
 (lin / 'ioctl.h').write_text('#pragma once\n#include <sys/ioctl.h>\n')
 (lin / 'input.h').write_text('#pragma once\n#include <sys/time.h>\n#include <stdint.h>\nstruct input_event { struct timeval time; uint16_t type; uint16_t code; int32_t value; };\nstruct input_absinfo { int32_t value, minimum, maximum, fuzz, flat, resolution; };\n#define EV_SYN 0\n#define EV_KEY 1\n#define EV_ABS 3\n#define SYN_REPORT 0\n#define SYN_DROPPED 3\n#define BTN_TOUCH 0x14a\n#define KEY_POWER 116\n#define KEY_VOLUMEUP 115\n#define KEY_VOLUMEDOWN 114\n#define KEY_MAX 0x2ff\n#define ABS_X 0\n#define ABS_Y 1\n#define ABS_MT_SLOT 0x2f\n#define ABS_MT_TRACKING_ID 0x39\n#define ABS_MT_POSITION_X 0x35\n#define ABS_MT_POSITION_Y 0x36\n#define EVIOCGNAME(len) _IOC(IOC_OUT, \'E\', 0x06, len)\n#define EVIOCGKEY(len) _IOC(IOC_OUT, \'E\', 0x18, len)\n#define EVIOCGABS(abs) _IOR(\'E\', 0x40 + (abs), struct input_absinfo)\n#define EVIOCGMTSLOTS(len) _IOC(IOC_OUT, \'E\', 0x0a, len)\n#define EVIOCSCLOCKID _IOW(\'E\', 0xa0, int)\n#define input_event_sec time.tv_sec\n#define input_event_usec time.tv_usec\n')
 (lin / 'rtc.h').write_text('#pragma once\nstruct rtc_time { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };\n#define RTC_SET_TIME _IOW(\'p\', 0x0a, struct rtc_time)\n#define RTC_RD_TIME _IOR(\'p\', 0x09, struct rtc_time)\n')
 snd = root / 'sound'
 snd.mkdir(parents=True, exist_ok=True)
 (snd / 'asound.h').write_text('#pragma once\n#include <sys/ioctl.h>\n#define SNDRV_CTL_ELEM_IFACE_MIXER 2\n#define SNDRV_CTL_ELEM_TYPE_INTEGER 2\nstruct snd_ctl_card_info { int card, pad; unsigned char id[16], driver[16], name[32]; };\nstruct snd_ctl_elem_id { unsigned int numid; int iface; unsigned int device, subdevice; unsigned char name[44]; unsigned int index; };\nstruct snd_ctl_elem_info { struct snd_ctl_elem_id id; int type; unsigned int access, count; int owner; union { struct { long min, max, step; } integer; } value; };\nstruct snd_ctl_elem_value { struct snd_ctl_elem_id id; unsigned int indirect; union { struct { long value[128]; } integer; } value; };\n#define SNDRV_CTL_IOCTL_CARD_INFO _IOR(\'U\', 0x01, struct snd_ctl_card_info)\n#define SNDRV_CTL_IOCTL_ELEM_INFO _IOWR(\'U\', 0x11, struct snd_ctl_elem_info)\n#define SNDRV_CTL_IOCTL_ELEM_READ _IOWR(\'U\', 0x12, struct snd_ctl_elem_value)\n#define SNDRV_CTL_IOCTL_ELEM_WRITE _IOWR(\'U\', 0x13, struct snd_ctl_elem_value)\n')
 (lin / 'fb.h').write_text('#pragma once\n#include <stdint.h>\nstruct fb_bitfield { uint32_t offset, length, msb_right; };\nstruct fb_fix_screeninfo { char id[16]; unsigned long smem_start; uint32_t smem_len, type, type_aux, visual; uint16_t xpanstep, ypanstep, ywrapstep; uint32_t line_length; };\nstruct fb_var_screeninfo { uint32_t xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel, grayscale; struct fb_bitfield red, green, blue, transp; };\n#define FBIOGET_FSCREENINFO 0x4602\n#define FBIOGET_VSCREENINFO 0x4600\n#define FBIOBLANK 0x4611\n#define FB_BLANK_UNBLANK 0\n#define FB_BLANK_POWERDOWN 4\n')
 (lin / 'kd.h').write_text('#pragma once\n#define KDSETMODE 0x4B3A\n#define KD_TEXT 0\n#define KD_GRAPHICS 1\n')
 (lin / 'reboot.h').write_text('#pragma once\n#define LINUX_REBOOT_MAGIC1 0xfee1dead\n#define LINUX_REBOOT_MAGIC2 672274793\n#define LINUX_REBOOT_CMD_RESTART2 0xa1b2c3d4\n')
 (root / 'sys').mkdir(parents=True, exist_ok=True)
 (root / 'sys' / 'reboot.h').write_text('#pragma once\n#define RB_POWER_OFF 0x4321fedc\n#define RB_AUTOBOOT 0x01234567\nstatic inline int reboot(int cmd){(void)cmd;return 0;}\n')
 drm = root / 'drm'
 drm.mkdir(parents=True, exist_ok=True)
 (drm / 'drm.h').write_text('#pragma once\n#include <linux/types.h>\n#include <linux/ioctl.h>\n#define DRM_IOCTL_BASE \'d\'\n#define DRM_COMMAND_BASE 0x40\n#define DRM_IOWR(nr,type) _IOWR(DRM_IOCTL_BASE,nr,type)\n#define DRM_IOW(nr,type) _IOW(DRM_IOCTL_BASE,nr,type)\n#define DRM_IOR(nr,type) _IOR(DRM_IOCTL_BASE,nr,type)\n#define DRM_CLOEXEC O_CLOEXEC\n#define DRM_RDWR O_RDWR\nstruct drm_gem_close{__u32 handle;__u32 pad;};\nstruct drm_prime_handle{__u32 handle;__u32 flags;__s32 fd;};\nstruct drm_event{__u32 type;__u32 length;};\n#define DRM_IOCTL_GEM_CLOSE DRM_IOW(0x09,struct drm_gem_close)\n#define DRM_IOCTL_PRIME_HANDLE_TO_FD DRM_IOWR(0x2d,struct drm_prime_handle)\n#define DRM_IOCTL_PRIME_FD_TO_HANDLE DRM_IOWR(0x2e,struct drm_prime_handle)\n')
 (drm / 'drm_mode.h').write_text('#pragma once\n#include <linux/types.h>\nstruct drm_mode_card_res{__u64 fb_id_ptr,crtc_id_ptr,connector_id_ptr,encoder_id_ptr;__u32 count_fbs,count_crtcs,count_connectors,count_encoders,min_width,max_width,min_height,max_height;};\nstruct drm_mode_modeinfo{__u32 clock;__u16 hdisplay,hsync_start,hsync_end,htotal,hskew,vdisplay,vsync_start,vsync_end,vtotal,vscan;__u32 vrefresh,flags,type;char name[32];};\nstruct drm_mode_get_connector{__u64 encoders_ptr,modes_ptr,props_ptr,prop_values_ptr;__u32 count_modes,count_props,count_encoders,encoder_id,connector_id,connector_type,connector_type_id,connection,mm_width,mm_height,subpixel,pad;};\nstruct drm_mode_create_dumb{__u32 height,width,bpp,flags,handle,pitch;__u64 size;};\nstruct drm_mode_map_dumb{__u32 handle,pad;__u64 offset;};\nstruct drm_mode_destroy_dumb{__u32 handle;};\nstruct drm_mode_fb_cmd2{__u32 fb_id,width,height,pixel_format,flags,handles[4],pitches[4],offsets[4];__u64 modifier[4];};\nstruct drm_mode_crtc{__u64 set_connectors_ptr;__u32 count_connectors,crtc_id,fb_id,x,y,gamma_size,mode_valid;struct drm_mode_modeinfo mode;};\nstruct drm_mode_crtc_page_flip{__u32 crtc_id,fb_id,flags,reserved;__u64 user_data;};\n#define DRM_MODE_PAGE_FLIP_EVENT 0x01\n#define DRM_IOCTL_MODE_GETRESOURCES DRM_IOWR(0xA0,struct drm_mode_card_res)\n#define DRM_IOCTL_MODE_GETCONNECTOR DRM_IOWR(0xA7,struct drm_mode_get_connector)\n#define DRM_IOCTL_MODE_CREATE_DUMB DRM_IOWR(0xB2,struct drm_mode_create_dumb)\n#define DRM_IOCTL_MODE_MAP_DUMB DRM_IOWR(0xB3,struct drm_mode_map_dumb)\n#define DRM_IOCTL_MODE_DESTROY_DUMB DRM_IOWR(0xB4,struct drm_mode_destroy_dumb)\n#define DRM_IOCTL_MODE_ADDFB2 DRM_IOWR(0xB8,struct drm_mode_fb_cmd2)\n#define DRM_IOCTL_MODE_RMFB DRM_IOWR(0xAF,unsigned int)\n#define DRM_IOCTL_MODE_SETCRTC DRM_IOWR(0xA2,struct drm_mode_crtc)\n#define DRM_IOCTL_MODE_PAGE_FLIP DRM_IOWR(0xB0,struct drm_mode_crtc_page_flip)\n')

c_harness = r'''
#define _POSIX_C_SOURCE 200809L
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#include <assert.h>

static void write_file_str(const char *path, const char *txt) {
 FILE *f = fopen(path, "w");
 assert(f != NULL);
 fputs(txt, f);
 assert(fclose(f) == 0);
}

int main(int argc, char **argv) {
 assert(argc == 2);
 char hp[PATH_MAX], sp[PATH_MAX], rp[PATH_MAX], sl[PATH_MAX];
 snprintf(hp, sizeof hp, "%s/sd-health.txt", argv[1]);
 snprintf(sp, sizeof sp, "%s/sd-check-status.txt", argv[1]);
 snprintf(rp, sizeof rp, "%s/sd-check-request", argv[1]);
 snprintf(sl, sizeof sl, "%s/sd-symlink.txt", argv[1]);
 sd_health_path = hp;
 sd_check_status_path = sp;
 sd_check_req_path = rp;

 /* 1. Clean SD health state */
 write_file_str(hp, "STATUS=OK\nDEV=/dev/mmcblk1p1\nFS=FAT32\nDIRTY=0\nIO_ERR=0\nFAT_ERR=0\nMOUNT=RO\nDETAIL=Karta SD OK\n");
 write_file_str(sp, "OK: Karta SD sprawna\n");
 assert(sd_ui_poll() == 1);
 assert(sd_ui_poll() == 0);
 assert(!sd_ui_has_error());
 assert(strcmp(sd_health.fs, "FAT32") == 0);

 /* 2. Dirty / error state triggers error badge */
 write_file_str(hp, "STATUS=ERROR\nDEV=/dev/mmcblk1p1\nFS=FAT32\nDIRTY=1\nIO_ERR=2\nFAT_ERR=1\nMOUNT=FAILED\nDETAIL=Blad FAT\n");
 assert(sd_ui_poll() == 1);
 assert(sd_ui_has_error());
 assert(sd_health.dirty == 1 && sd_health.io_err == 2 && sd_health.fat_err == 1);

 /* 3. Symlinked status file is strictly rejected */
 assert(symlink(hp, sl) == 0);
 sd_health_path = sl;
 strcpy(sd_health.status, "OK");
 sd_health.dirty = sd_health.io_err = sd_health.fat_err = 0;
 assert(sd_ui_poll() == 0);
 assert(!sd_ui_has_error());
 sd_health_path = hp;
 (void)sd_ui_poll();

 /* 4. Settings header button opens SD screen; buttons emit atomic verify/repair requests */
 settings_open();
 settings_render();
 settings_touch(500, 30, 1797249600);
 assert(!settings_screen && sd_screen && settings_return == 1);
 sd_ui_render();

 /* Verify button */
 unlink(rp);
 sd_ui_touch(120, 410);
 {
  char buf[32] = "";
  FILE *f = fopen(rp, "r");
  assert(f != NULL);
  assert(fgets(buf, sizeof buf, f) != NULL);
  fclose(f);
  assert(strcmp(buf, "verify\n") == 0);
 }

 /* Repair button */
 unlink(rp);
 sd_ui_touch(450, 410);
 {
  char buf[32] = "";
  FILE *f = fopen(rp, "r");
  assert(f != NULL);
  assert(fgets(buf, sizeof buf, f) != NULL);
  fclose(f);
  assert(strcmp(buf, "repair\n") == 0);
 }

 /* Invalid request mode rejected */
 assert(sd_ui_request("format") == 0);

 /* Back button closes SD screen */
 sd_ui_touch(900, 30);
 assert(!sd_screen);

 puts("PASS: sd-ui.h health parsing, symlink rejection, Settings button and verify/repair requests");
 return 0;
}
'''

def make_fat32_bpb(dirty=0, valid_sig=True):
 buf = bytearray(65536 * 2)
 struct.pack_into('<H', buf, 11, 512)      # bytes per sector
 buf[13] = 8                               # sectors per cluster
 struct.pack_into('<H', buf, 14, 32)       # reserved sectors
 buf[16] = 2                               # num FATs
 struct.pack_into('<I', buf, 36, 1024)     # FAT32 sectors per FAT
 buf[65] = dirty                           # BS_Reserved1 dirty/io flags
 buf[82:90] = b'FAT32   '
 if valid_sig:
  buf[510] = 0x55
  buf[511] = 0xAA
 return bytes(buf)

with tempfile.TemporaryDirectory(prefix='pd10-sd-ui-') as td:
 tdp = Path(td)
 # Part A: C UI tests
 src = tdp / 'sd-ui-test.c'
 exe = tdp / 'sd-ui-test'
 src.write_text(c_harness)
 extra_inc = []
 if sys.platform == 'darwin':
  stub = tdp / 'stubs'
  write_darwin_stubs(stub)
  extra_inc = ['-I', str(stub), '-D_DARWIN_C_SOURCE', '-DMSG_NOSIGNAL=0', '-Dst_mtim=st_mtimespec', '-DSOCK_SEQPACKET=SOCK_STREAM', '-DSOCK_CLOEXEC=0', '-DSOCK_NONBLOCK=0']
 subprocess.run(
  [*cc, '-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000',
   '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
   *extra_inc, '-I', str(home), str(src), '-o', str(exe)],
  check=True)
 subprocess.run([str(exe), str(tdp)], check=True)

 # Part B: usb-storage.sh real shell logic on synthetic FAT32 images
 log_dir = tdp / 'log'
 log_dir.mkdir()
 clean_img = tdp / 'clean.img'
 dirty_img = tdp / 'dirty.img'
 bad_img = tdp / 'bad.img'
 clean_img.write_bytes(make_fat32_bpb(dirty=0, valid_sig=True))
 dirty_img.write_bytes(make_fat32_bpb(dirty=1, valid_sig=True))
 bad_img.write_bytes(make_fat32_bpb(dirty=0, valid_sig=False))
 dmesg_ok = tdp / 'dmesg_ok.txt'
 dmesg_err = tdp / 'dmesg_err.txt'
 dmesg_ok.write_text('[ 1.0] mmc1: new high speed SDHC card\n')
 dmesg_err.write_text('[ 5.0] FAT-fs (mmcblk1p1): Volume was not properly unmounted. Some data may be corrupt.\n'
                      '[ 6.0] mmcblk1: error -84 transferring data\n')

 def run_usb_fn(cmd, extra_env=None):
  env = dict(os.environ)
  if extra_env:
   env.update(extra_env)
  shim = 'bb_shim() { if [ "$1" = timeout ]; then shift; [ "$1" = -s ] && shift 2; shift; fi; if [ "$1" = bb_shim ]; then shift; fi; "$@"; }; '
  return subprocess.run(
   ['sh', '-c', f'{shim}script=$1; shift; set -- --library; . "$script"; BB=bb_shim; LOG="{log_dir}"; {cmd}',
    'test', str(usb_script)],
   capture_output=True, text=True, env=env, check=True)

 # These fixtures contain only a BPB, not a complete filesystem.
 # A nonexistent override would fall back to the runner's /sbin/fsck.fat.
 checker = tdp / 'fsck.fat'
 checker.write_text('#!/bin/sh\n[ "$#" = 2 ] && [ "$1" = -n ] && [ -f "$2" ] || exit 99\nexit "${MOCK_FSCK_RC:-0}"\n')
 checker.chmod(0o700)

 # 1. Syntax check
 subprocess.run(['sh', '-n', str(usb_script)], check=True)

 # 2. Clean FAT32 image
 r = run_usb_fn(f'sd_bpb_inspect "{clean_img}"')
 assert r.stdout.strip() == 'FAT32 0 1', r.stdout
 run_usb_fn(f'sd_check_verify_ro "{clean_img}" RO', {'SD_DMESG_FILE': str(dmesg_ok), 'SD_FSCK_BIN': str(checker)})
 health = (log_dir / 'sd-health.txt').read_text()
 assert 'STATUS=OK\n' in health and 'FS=FAT32\n' in health and 'DIRTY=0\n' in health, health
 run_usb_fn(f'sd_check_verify_ro "{clean_img}" RO && exit 99 || :',
            {'SD_DMESG_FILE': str(dmesg_ok), 'SD_FSCK_BIN': str(checker), 'MOCK_FSCK_RC': '1'})
 health = (log_dir / 'sd-health.txt').read_text()
 assert 'STATUS=ERROR\n' in health and 'rc=1)' in health, health

 # 3. Dirty FAT32 image
 r = run_usb_fn(f'sd_bpb_inspect "{dirty_img}"')
 assert r.stdout.strip() == 'FAT32 1 1', r.stdout
 run_usb_fn(f'sd_check_verify_ro "{dirty_img}" RO || true', {'SD_DMESG_FILE': str(dmesg_ok), 'SD_FSCK_BIN': str(checker)})
 health = (log_dir / 'sd-health.txt').read_text()
 assert 'STATUS=WARN\n' in health and 'DIRTY=1\n' in health, health

 # 4. Corrupt BPB image
 r = run_usb_fn(f'sd_bpb_inspect "{bad_img}"')
 assert r.stdout.strip() == 'NONFAT 0 0', r.stdout
 run_usb_fn(f'sd_check_verify_ro "{bad_img}" FAILED || true', {'SD_DMESG_FILE': str(dmesg_ok), 'SD_FSCK_BIN': str(checker)})
 health = (log_dir / 'sd-health.txt').read_text()
 assert 'STATUS=ERROR\n' in health, health

 # 5. dmesg error detection
 r = run_usb_fn('sd_dmesg_err_counts', {'SD_DMESG_FILE': str(dmesg_err)})
 assert r.stdout.strip() == '1 1', r.stdout
 run_usb_fn(f'sd_check_verify_ro "{clean_img}" RO || true', {'SD_DMESG_FILE': str(dmesg_err), 'SD_FSCK_BIN': str(checker)})
 health = (log_dir / 'sd-health.txt').read_text()
 assert 'STATUS=WARN\n' in health and 'IO_ERR=1\n' in health and 'FAT_ERR=1\n' in health, health

 # 6. Request validation rejects invalid content and symlinks
 req_good = log_dir / 'req_good'
 req_bad = log_dir / 'req_bad'
 req_sym = log_dir / 'req_sym'
 req_good.write_text('verify\n')
 req_bad.write_text('format; rm -rf /\n')
 req_sym.symlink_to(req_good)
 assert run_usb_fn(f'sd_check_extract_req "{req_good}"').stdout.strip() == 'verify'
 assert run_usb_fn(f'sd_check_extract_req "{req_bad}" || echo REJECTED').stdout.strip() == 'REJECTED'
 assert run_usb_fn(f'sd_check_extract_req "{req_sym}" || echo REJECTED').stdout.strip() == 'REJECTED'

 print('PASS: usb-storage.sh FAT32 BPB, dirty bit, corrupt image, dmesg errors and request validation verified')
