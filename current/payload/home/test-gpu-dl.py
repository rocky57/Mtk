#!/usr/bin/env python3
"""Host behavioral regression test for 100% pure GPU Display List UI rendering.
Verifies that when gpu_ui_ready is active, EVERY Nano Home screen renders
exclusively through GPU commands with ZERO CPU pixel writes to pixels_ram[]."""
import os, shlex, subprocess, sys, tempfile
from pathlib import Path

home = Path(__file__).resolve().parent
cc = shlex.split(os.environ.get('CC', 'cc'))

def write_darwin_stubs(root: Path):
 lin = root / 'linux'
 lin.mkdir(parents=True, exist_ok=True)
 (lin / 'types.h').write_text('#pragma once\n#include <stdint.h>\ntypedef uint8_t __u8; typedef uint16_t __u16; typedef uint32_t __u32; typedef uint64_t __u64; typedef int32_t __s32;\n')
 (lin / 'ioctl.h').write_text('#pragma once\n#include <sys/ioctl.h>\n')
 (lin / 'input.h').write_text('''#pragma once
#include <sys/time.h>
#include <stdint.h>
struct input_event { struct timeval time; uint16_t type; uint16_t code; int32_t value; };
struct input_absinfo { int32_t value, minimum, maximum, fuzz, flat, resolution; };
#define EV_SYN 0x00
#define EV_KEY 0x01
#define EV_ABS 0x03
#define SYN_REPORT 0
#define SYN_DROPPED 3
#define BTN_TOUCH 0x14a
#define KEY_POWER 116
#define KEY_VOLUMEUP 115
#define KEY_VOLUMEDOWN 114
#define KEY_MAX 0x2ff
#define ABS_X 0x00
#define ABS_Y 0x01
#define ABS_MT_SLOT 0x2f
#define ABS_MT_TRACKING_ID 0x39
#define ABS_MT_POSITION_X 0x35
#define ABS_MT_POSITION_Y 0x36
#define EVIOCGNAME(len) _IOC(IOC_OUT, 'E', 0x06, len)
#define EVIOCGKEY(len) _IOC(IOC_OUT, 'E', 0x18, len)
#define EVIOCGABS(abs) _IOR('E', 0x40 + (abs), struct input_absinfo)
#define EVIOCGMTSLOTS(len) _IOC(IOC_OUT, 'E', 0x0a, len)
#define EVIOCSCLOCKID _IOW('E', 0xa0, int)
#define input_event_sec time.tv_sec
#define input_event_usec time.tv_usec
''')
 (lin / 'rtc.h').write_text('''#pragma once
struct rtc_time { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
#define RTC_SET_TIME _IOW('p', 0x0a, struct rtc_time)
#define RTC_RD_TIME _IOR('p', 0x09, struct rtc_time)
''')
 snd = root / 'sound'
 snd.mkdir(parents=True, exist_ok=True)
 (snd / 'asound.h').write_text('''#pragma once
#include <sys/ioctl.h>
#define SNDRV_CTL_ELEM_IFACE_MIXER 2
#define SNDRV_CTL_ELEM_TYPE_INTEGER 2
struct snd_ctl_card_info { int card, pad; unsigned char id[16], driver[16], name[32]; };
struct snd_ctl_elem_id { unsigned int numid; int iface; unsigned int device, subdevice; unsigned char name[44]; unsigned int index; };
struct snd_ctl_elem_info { struct snd_ctl_elem_id id; int type; unsigned int access, count; int owner; union { struct { long min, max, step; } integer; } value; };
struct snd_ctl_elem_value { struct snd_ctl_elem_id id; unsigned int indirect; union { struct { long value[128]; } integer; } value; };
#define SNDRV_CTL_IOCTL_CARD_INFO _IOR('U', 0x01, struct snd_ctl_card_info)
#define SNDRV_CTL_IOCTL_ELEM_INFO _IOWR('U', 0x11, struct snd_ctl_elem_info)
#define SNDRV_CTL_IOCTL_ELEM_READ _IOWR('U', 0x12, struct snd_ctl_elem_value)
#define SNDRV_CTL_IOCTL_ELEM_WRITE _IOWR('U', 0x13, struct snd_ctl_elem_value)
''')
 (lin / 'fb.h').write_text('''#pragma once
#include <stdint.h>
struct fb_bitfield { uint32_t offset, length, msb_right; };
struct fb_fix_screeninfo { char id[16]; unsigned long smem_start; uint32_t smem_len, type, type_aux, visual; uint16_t xpanstep, ypanstep, ywrapstep; uint32_t line_length; };
struct fb_var_screeninfo { uint32_t xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel, grayscale; struct fb_bitfield red, green, blue, transp; };
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOBLANK 0x4611
#define FB_BLANK_UNBLANK 0
#define FB_BLANK_POWERDOWN 4
''')
 (lin / 'kd.h').write_text('#pragma once\n#define KDSETMODE 0x4B3A\n#define KD_TEXT 0x00\n#define KD_GRAPHICS 0x01\n')
 (root / 'sys').mkdir(parents=True, exist_ok=True)
 (root / 'sys' / 'reboot.h').write_text('#pragma once\n#define RB_POWER_OFF 0x4321fedc\n#define RB_AUTOBOOT 0x01234567\nstatic inline int reboot(int cmd){(void)cmd;return 0;}\n')
 (root / 'sys' / 'syscall.h').write_text('#pragma once\n#include <sys/syscall.h>\n#ifndef SYS_reboot\n#define SYS_reboot 88\n#endif\n#ifndef LINUX_REBOOT_MAGIC1\n#define LINUX_REBOOT_MAGIC1 0xfee1dead\n#define LINUX_REBOOT_MAGIC2 672274793\n#define LINUX_REBOOT_CMD_RESTART2 0xa1b2c3d4\n#endif\n')
 (lin / 'reboot.h').write_text('#pragma once\n#define LINUX_REBOOT_MAGIC1 0xfee1dead\n#define LINUX_REBOOT_MAGIC2 672274793\n#define LINUX_REBOOT_CMD_RESTART2 0xa1b2c3d4\n')
 drm = root / 'drm'
 drm.mkdir(parents=True, exist_ok=True)
 (drm / 'drm.h').write_text('#pragma once\n#include <linux/types.h>\n#include <linux/ioctl.h>\n#define DRM_IOCTL_BASE \'d\'\n#define DRM_COMMAND_BASE 0x40\n#define DRM_IOWR(nr,type) _IOWR(DRM_IOCTL_BASE,nr,type)\n#define DRM_IOW(nr,type) _IOW(DRM_IOCTL_BASE,nr,type)\n#define DRM_IOR(nr,type) _IOR(DRM_IOCTL_BASE,nr,type)\n#define DRM_CLOEXEC O_CLOEXEC\n#define DRM_RDWR O_RDWR\nstruct drm_gem_close{__u32 handle;__u32 pad;};\nstruct drm_prime_handle{__u32 handle;__u32 flags;__s32 fd;};\nstruct drm_event{__u32 type;__u32 length;};\n#define DRM_IOCTL_GEM_CLOSE DRM_IOW(0x09,struct drm_gem_close)\n#define DRM_IOCTL_PRIME_HANDLE_TO_FD DRM_IOWR(0x2d,struct drm_prime_handle)\n#define DRM_IOCTL_PRIME_FD_TO_HANDLE DRM_IOWR(0x2e,struct drm_prime_handle)\n')
 (drm / 'drm_mode.h').write_text('#pragma once\n#include <linux/types.h>\nstruct drm_mode_card_res{__u64 fb_id_ptr,crtc_id_ptr,connector_id_ptr,encoder_id_ptr;__u32 count_fbs,count_crtcs,count_connectors,count_encoders,min_width,max_width,min_height,max_height;};\nstruct drm_mode_modeinfo{__u32 clock;__u16 hdisplay,hsync_start,hsync_end,htotal,hskew,vdisplay,vsync_start,vsync_end,vtotal,vscan;__u32 vrefresh,flags,type;char name[32];};\nstruct drm_mode_get_connector{__u64 encoders_ptr,modes_ptr,props_ptr,prop_values_ptr;__u32 count_modes,count_props,count_encoders,encoder_id,connector_id,connector_type,connector_type_id,connection,mm_width,mm_height,subpixel,pad;};\nstruct drm_mode_create_dumb{__u32 height,width,bpp,flags,handle,pitch;__u64 size;};\nstruct drm_mode_map_dumb{__u32 handle,pad;__u64 offset;};\nstruct drm_mode_destroy_dumb{__u32 handle;};\nstruct drm_mode_fb_cmd2{__u32 fb_id,width,height,pixel_format,flags,handles[4],pitches[4],offsets[4];__u64 modifier[4];};\nstruct drm_mode_crtc{__u64 set_connectors_ptr;__u32 count_connectors,crtc_id,fb_id,x,y,gamma_size,mode_valid;struct drm_mode_modeinfo mode;};\nstruct drm_mode_crtc_page_flip{__u32 crtc_id,fb_id,flags,reserved;__u64 user_data;};\n#define DRM_MODE_PAGE_FLIP_EVENT 0x01\n#define DRM_IOCTL_MODE_GETRESOURCES DRM_IOWR(0xA0,struct drm_mode_card_res)\n#define DRM_IOCTL_MODE_GETCONNECTOR DRM_IOWR(0xA7,struct drm_mode_get_connector)\n#define DRM_IOCTL_MODE_CREATE_DUMB DRM_IOWR(0xB2,struct drm_mode_create_dumb)\n#define DRM_IOCTL_MODE_MAP_DUMB DRM_IOWR(0xB3,struct drm_mode_map_dumb)\n#define DRM_IOCTL_MODE_DESTROY_DUMB DRM_IOWR(0xB4,struct drm_mode_destroy_dumb)\n#define DRM_IOCTL_MODE_ADDFB2 DRM_IOWR(0xB8,struct drm_mode_fb_cmd2)\n#define DRM_IOCTL_MODE_RMFB DRM_IOWR(0xAF,unsigned int)\n#define DRM_IOCTL_MODE_SETCRTC DRM_IOWR(0xA2,struct drm_mode_crtc)\n#define DRM_IOCTL_MODE_PAGE_FLIP DRM_IOWR(0xB0,struct drm_mode_crtc_page_flip)\n')

harness = r'''
#define _POSIX_C_SOURCE 200809L
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#include <assert.h>

static void fill_sentinel(uint16_t val) {
 for (size_t i = 0; i < (size_t)W * H; i++) pixels_ram[i] = val;
}

static size_t count_cpu_writes(uint16_t sentinel) {
 size_t n = 0;
 for (size_t i = 0; i < (size_t)W * H; i++) {
  if (pixels_ram[i] != sentinel) n++;
 }
 return n;
}

static int count_cmd_type(const struct gpu_dl *dl, uint8_t type) {
 int n = 0;
 for (uint32_t i = 0; i < dl->count; i++) {
  if (dl->cmds[i].type == type) n++;
 }
 return n;
}

static void reset_screens(void) {
 cal_screen = clock_screen = calendar_screen = settings_screen = sd_screen = 0;
 alarm_settings_screen = smb_log_screen = ota_screen = sgx_screen = bt_screen = 0;
 audio_settings_screen = photo_settings_screen = music_screen = wifi_screen = 0;
 desktop_page = 0;
 desktop_slide_active = 0;
 desktop_slide_have_frames = 0;
 topbar_open = 0;
 topbar_anim_h = 0;
 topbar_drag_y = 0;
 hw_menu = 0;
 photo_mode = 0;
 have_photo = 0;
 force_day = 1;
 ui_daylight = 0;
 photo_display_mode = PHOTO_DAY;
 net_alarm[0] = 0;
}

static void verify_screen_gpu_only(const char *name, struct sgx_view *v, time_t now,
                                   int expect_bg, int expect_text) {
 const uint16_t SENTINEL = 0xBEEFU;
 fill_sentinel(SENTINEL);
 pixels = pixels_ram;
 g_gpu_dl_enabled = 1;
 gpu_dl_begin(&v->dl_cur);
 sgx_new_scene();
 render(now, 0);
 hw_keys_render();
 render_alarm();
 gpu_dl_end();
 g_gpu_dl_enabled = 0;

 size_t cpu_touched = count_cpu_writes(SENTINEL);
 if (cpu_touched != 0) {
  fprintf(stderr, "FAIL [%s]: CPU wrote %zu pixels to pixels_ram!\n", name, cpu_touched);
  abort();
 }
 if (v->dl_cur.count == 0 || v->dl_cur.dropped != 0) {
  fprintf(stderr, "FAIL [%s]: dl_cur count=%u dropped=%u\n", name, v->dl_cur.count, v->dl_cur.dropped);
  abort();
 }
 if (expect_bg && count_cmd_type(&v->dl_cur, GPU_CMD_BG_MESH) == 0 &&
     count_cmd_type(&v->dl_cur, GPU_CMD_IMAGE) == 0) {
  fprintf(stderr, "FAIL [%s]: missing GPU background command\n", name);
  abort();
 }
 if (expect_text && count_cmd_type(&v->dl_cur, GPU_CMD_TEXT) == 0) {
  fprintf(stderr, "FAIL [%s]: missing GPU text commands\n", name);
  abort();
 }
}

int main(void) {
 struct sgx_view *v = calloc(1, sizeof *v);
 assert(v != NULL);
 sgx_shared = v;
 sgx_active = 1;
 v->mesa_active = 1;
 v->gpu_ui_ready = 1;
 v->direct_kms = 1;
 g_gpu_publish_img_fn = sgx_publish_image;
 time_t now = 1797249600; /* 2026-12-14 12:00 UTC */

 /* 1. Home Aurora */
 reset_screens();
 verify_screen_gpu_only("home_aurora", v, now, 1, 1);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_RR_GRAD) > 10);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_SHADOW) > 0);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_LINE) > 0);

 /* 2. Home Day + Topbar Shade */
 reset_screens();
 ui_daylight = 1;
 topbar_open = 1;
 topbar_anim_h = BENTO_TOP_SHADE_H;
 verify_screen_gpu_only("home_day_shade", v, now, 1, 1);

 /* 3. Home Night (both pure GPU UI and CPU fallback with mesa_active=1 must draw the big clock!) */
 reset_screens();
 force_day = 0;
 photo_display_mode = PHOTO_NIGHT;
 verify_screen_gpu_only("home_night", v, now, 1, 1);
 assert(sgx_dots == -1 && sgx_count == 0);
 {
  int found_big_clock = 0;
  for (uint32_t i = 0; i < v->dl_cur.count; i++) {
   if (v->dl_cur.cmds[i].type == GPU_CMD_TEXT && v->dl_cur.cmds[i].p0 == 10U)
    found_big_clock = 1;
  }
  assert(found_big_clock);
 }
 /* CPU fallback regression: with sgx_active=1, mesa_active=1, direct_kms=0 (2nd night mode entry),
  * sgx_digits() MUST return 0 so text(260, 176, stamp, 10, amber) draws visible amber pixels and
  * sgx_dots stays -1 (preventing 1 Hz wasted Mesa kicks). */
 {
  v->direct_kms = 0;
  v->gpu_ui_ready = 0;
  g_gpu_dl_enabled = 0;
  sgx_new_scene();
  memset(pixels_ram, 0, sizeof(pixels_ram));
  render(now, 0);
  assert(sgx_dots == -1 && sgx_count == 0);
  uint16_t amber = rgb(251, 191, 36);
  int amber_px = 0;
  for (int y = 176; y < 346; y++)
   for (int x = 260; x < 760; x++)
    if (pixels[y * W + x] == amber) amber_px++;
  assert(amber_px > 500);
  v->direct_kms = 1;
  v->gpu_ui_ready = 1;
 }

 /* 4. Home with Photo tile + Fullscreen Photo */
 reset_screens();
 have_photo = 1;
 photo_gen = 1;
 for (int i = 0; i < W * H; i++) photo[i] = 0x1234U;
 sgx_publish_image(GPU_IMG_PHOTO, W, H, photo, photo_gen);
 verify_screen_gpu_only("home_photo_tile", v, now, 1, 1);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_IMAGE) >= 1);
 photo_mode = 1;
 verify_screen_gpu_only("home_photo_fullscreen", v, now, 1, 0);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_IMAGE) == 1);

 /* 5. Desktop Slide transition (Home -> YouTube): zero CPU pixels, dl_prev + dl_cur populated */
 reset_screens();
 verify_screen_gpu_only("slide_home_before", v, now, 1, 1);
 uint32_t prev_cmds = v->dl_cur.count;
 bento_desktop_start_slide(1);
 desktop_page = 1;
 assert(v->dl_prev.count == prev_cmds);
 verify_screen_gpu_only("slide_to_yt", v, now, 1, 1);
 assert(v->dl_cur.count > 0 && v->dl_prev.count == prev_cmds);

 /* 6. All sub-screens & desktops */
 reset_screens(); desktop_page = 1; verify_screen_gpu_only("youtube_browse", v, now, 1, 1);
 reset_screens(); desktop_page = 1; yt_keyboard = 1; verify_screen_gpu_only("youtube_kb", v, now, 1, 1);
 reset_screens(); desktop_page = -1; verify_screen_gpu_only("ha_dashboard", v, now, 1, 1);
 reset_screens(); settings_screen = 1; verify_screen_gpu_only("settings", v, now, 1, 1);
 reset_screens(); sd_screen = 1; verify_screen_gpu_only("sd_diag", v, now, 1, 1);
 reset_screens(); wifi_screen = 1; verify_screen_gpu_only("wifi", v, now, 1, 1);
 reset_screens(); music_screen = 1; verify_screen_gpu_only("music", v, now, 1, 1);
 reset_screens(); calendar_screen = 1; verify_screen_gpu_only("calendar", v, now, 1, 1);
 reset_screens(); alarm_settings_screen = 1; verify_screen_gpu_only("alarm", v, now, 1, 1);
 reset_screens(); clock_screen = 1; verify_screen_gpu_only("clock", v, now, 1, 1);
 reset_screens(); smb_log_screen = 1; verify_screen_gpu_only("smb", v, now, 1, 1);
 reset_screens(); ota_screen = 1; verify_screen_gpu_only("ota", v, now, 1, 1);
 reset_screens(); bt_screen = 1; verify_screen_gpu_only("bt", v, now, 1, 1);
 reset_screens(); audio_settings_screen = 1; verify_screen_gpu_only("audio_settings", v, now, 1, 1);
 reset_screens(); photo_settings_screen = 1; verify_screen_gpu_only("photo_settings", v, now, 1, 1);
 reset_screens(); sgx_screen = 1; sgx_ui_have_frame = 1; sgx_ui_runs = 3;
 verify_screen_gpu_only("sgx_lab", v, now, 1, 1);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_IMAGE) == 1);

 /* 7. Power menu + Ringing alarm overlay */
 reset_screens();
 hw_menu = 1;
 snprintf(net_alarm, sizeof net_alarm, "ALARM RINGING 07:00");
 verify_screen_gpu_only("power_menu_and_alarm", v, now, 1, 1);

 /* 8. Verify music cover GPU image path */
 reset_screens();
 music_screen = 1;
 music_cover_ok = 1;
 music_cover_w = 64;
 music_cover_h = 64;
 music_cover_ino = 42;
 music_cover_mtime = 12345;
 verify_screen_gpu_only("music_with_cover", v, now, 1, 1);
 assert(count_cmd_type(&v->dl_cur, GPU_CMD_IMAGE) >= 1);
 assert(v->imgs[GPU_IMG_MUSIC_COVER].w == 64 && v->imgs[GPU_IMG_MUSIC_COVER].h == 64);

 /* 9. Verify Bluetooth UI list selection, connect guard and back button */
 reset_screens();
 bt_screen = 1;
 bt_data.count = 2;
 snprintf(bt_data.devs[0].name, sizeof bt_data.devs[0].name, "JBL Flip");
 snprintf(bt_data.devs[0].addr, sizeof bt_data.devs[0].addr, "11:22:33:44:55:66");
 bt_data.devs[0].is_audio = 1;
 snprintf(bt_data.devs[1].name, sizeof bt_data.devs[1].name, "Sensor BLE");
 snprintf(bt_data.devs[1].addr, sizeof bt_data.devs[1].addr, "AA:BB:CC:DD:EE:FF");
 bt_data.devs[1].is_le = 1;
 bt_selected = -1;
 bt_ui_touch(BT_BTN_CONN_X + 10, BT_BTN_CONN_Y + 10);
 assert(strstr(bt_data.status, "Najpierw dotknij") != NULL);
 bt_ui_touch(BT_ROW_X + 20, bt_row_y(0) + 10);
 assert(bt_selected == 0 && strstr(bt_data.status, "JBL Flip") != NULL);
 verify_screen_gpu_only("bt_selected", v, now, 1, 1);
 bt_ui_touch(BT_ROW_X + 20, bt_row_y(1) + 10);
 assert(bt_selected == 1 && strstr(bt_data.status, "Sensor BLE") != NULL);
 bt_ui_touch(BT_BTN_BACK_X + 10, BT_BTN_BACK_Y + 10);
 assert(bt_screen == 0);

 free(v);
 puts("PASS: 100% pure GPU UI display list verified across all 20 screens with 0 CPU pixel writes");
 return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='pd10-gpu-dl-') as td:
 tdp = Path(td)
 src = tdp / 'gpu-dl-test.c'
 exe = tdp / 'gpu-dl-test'
 src.write_text(harness)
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
 subprocess.run([str(exe)], check=True)
