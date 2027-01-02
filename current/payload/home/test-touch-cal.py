#!/usr/bin/env python3
"""Host behavioral regression tests for PD10 SD-card touch calibration persistence."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent
PAYLOAD = P.parent


def test_c_touch_calibration() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    src = (P / 'clock-touch-ui.h').read_text()
    # Extract declarations + calibration functions from production header, excluding linux/rtc.h.
    hdr_start = src.index('static int clock_screen,')
    hdr_end = src.index('static int clock_fields[5];')
    open_start = src.index('static void cal_open_mode(')
    open_end = src.index('static void clock_touch(')
    cal_start = src.index('static double ab(')
    cal_end = src.index('static void cal_render(')
    touch_start = src.index('static void cal_touch(')
    touch_end = src.index('#ifdef NANO_HOST_TEST')

    code = (
        r'''
#if !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define W 1024
#define H 600
'''
        + src[hdr_start:hdr_end]
        + '\n'
        + src[open_start:open_end]
        + '\n'
        + src[cal_start:cal_end]
        + '\n'
        + src[touch_start:touch_end]
        + r'''
static void reset_cal_state(void) {
 cal_screen = 0; cal_step = 0; cal_active = 0; cal_manual = 0; cal_boot_state = 0;
 cal_deadline = 0; cal_boot_deadline = 0; cal_hint[0] = 0;
 memcpy(cal_a, cal_default, sizeof cal_a);
}

int main(int argc, char **argv) {
 assert(argc == 2);
 const char *dir = argv[1];
 char local[PATH_MAX];
 snprintf(local,sizeof local,"%s/local.conf",dir);
 setenv("PD10_TOUCH_CAL_LOCAL",local,1);
 setenv("PD10_EMMC_STATE","ram",1);
 char cache_p[PATH_MAX], miss_p[PATH_MAX], req_p[PATH_MAX], log_p[PATH_MAX], sym_target[PATH_MAX];
 snprintf(cache_p, sizeof cache_p, "%s/sd-touch-cal.conf", dir);
 snprintf(miss_p, sizeof miss_p, "%s/sd-touch-cal.missing", dir);
 snprintf(req_p, sizeof req_p, "%s/touch-cal-save-request", dir);
 snprintf(log_p, sizeof log_p, "%s/touch-cal.txt", dir);
 snprintf(sym_target, sizeof sym_target, "%s/sym-target.conf", dir);
 setenv("PD10_TOUCH_CAL_FILE", cache_p, 1);
 setenv("PD10_TOUCH_CAL_MISSING_FILE", miss_p, 1);
 setenv("PD10_TOUCH_CAL_SAVE_REQ", req_p, 1);
 setenv("PD10_TOUCH_CAL_LOG", log_p, 1);

 /* 1. Fallback matrix (before calibration) must map PD10 right-side raw points accurately. */
 reset_cal_state();
 int rx_hw[5] = {158, 178, 865, 833, 526};
 int ry_hw[5] = {70, 547, 65, 540, 309};
 for (int i = 0; i < 5; i++) {
  int x = rx_hw[i], y = ry_hw[i];
  cal_map(&x, &y);
  assert(abs(x - cal_tx[i]) <= 30);
  assert(abs(y - cal_ty[i]) <= 35);
 }

 /* 2. First run: SD mounts without file -> sd-touch-cal.missing -> opens calibration -> 5 taps -> queues SD save. */
 reset_cal_state();
 assert(cal_boot_init(100) == 0);
 assert(cal_boot_state == 1 && cal_screen == 0 && cal_active == 0);
 FILE *mf = fopen(miss_p, "w"); assert(mf); fclose(mf);
 assert(cal_boot_poll(101, 0) == 1);
 assert(cal_boot_state == 2 && cal_screen == 1 && cal_manual == 0);
 for (int i = 0; i < 5; i++) cal_touch(rx_hw[i], ry_hw[i], 1);
 assert(cal_active == 1 && cal_screen == 0 && cal_manual == 0);
 assert(access(miss_p, F_OK) != 0);
 assert(access(req_p, F_OK) == 0);
 assert(access(cache_p, F_OK) == 0);
 FILE *rf = fopen(req_p, "r"); assert(rf);
 char line[256] = {0};
 assert(fgets(line, sizeof line, rf) != NULL);
 fclose(rf);
 double saved[6];
 assert(cal_parse_line(line, saved) == 1);
 assert(ab(saved[1] - 1.72486) < 0.01 && ab(saved[3] - 0.57974) < 0.01);

 /* 3. Subsequent run: sd-touch-cal.conf already staged on boot -> loads without opening cal_screen. */
 reset_cal_state();
 assert(cal_boot_init(200) == 1);
 assert(cal_active == 1 && cal_screen == 0 && cal_boot_state == 2);
 int tx = 178, ty = 547;
 cal_map(&tx, &ty);
 assert(abs(tx - 923) <= 5 && abs(ty - 95) <= 5);

 /* 4. Delayed SD mount on subsequent run: waits cleanly, loads when file appears without opening cal_screen. */
 reset_cal_state();
 assert(unlink(cache_p) == 0);
 assert(cal_boot_init(300) == 0);
 assert(cal_boot_poll(301, 0) == 0 && cal_screen == 0);
 assert(cal_write_atomic(cache_p, line, strlen(line)) == 1);
 assert(cal_boot_poll(302, 0) == 1);
 assert(cal_active == 1 && cal_screen == 0 && cal_boot_state == 2);

 /* 5. Very late SD mount (after 8s timeout opened auto-cal): auto-loads and closes auto cal_screen. */
 reset_cal_state();
 assert(unlink(cache_p) == 0);
 assert(cal_boot_init(400) == 0);
 assert(cal_boot_poll(408, 0) == 1 && cal_screen == 1 && cal_manual == 0);
 assert(cal_write_atomic(cache_p, line, strlen(line)) == 1);
 assert(cal_boot_poll(409, 0) == 1 && cal_active == 1 && cal_screen == 0);

 /* 6. Manual re-calibration must NOT be auto-closed by cal_boot_poll. */
 reset_cal_state();
 cal_open();
 cal_boot_state = 2;
 assert(cal_screen == 1 && cal_manual == 1);
 assert(cal_boot_poll(500, 0) == 0 && cal_screen == 1);

 /* 7. Negative cases: corrupt/singular/symlink/oversize files are rejected and trigger calibration. */
 const char *bad_inputs[] = {
  "PD10CAL 2 0.01 1.72 -22 0.58 -0.02 5\n",
  "PD10CAL 1 0 0 0 0 0 0\n",
  "PD10CAL 1 1 0 0 0 1 0 extra\n",
  "PD10CAL 1 nan 1 0 1 0 0\n",
  "PD10CAL 1 99 0 0 0 1 0\n",
  "garbage\n"
 };
 for (size_t i = 0; i < sizeof bad_inputs / sizeof bad_inputs[0]; i++) {
  reset_cal_state();
  assert(cal_write_atomic(cache_p, bad_inputs[i], strlen(bad_inputs[i])) == 1);
  assert(cal_boot_init(600 + (time_t)i) == 1);
  assert(cal_active == 0 && cal_screen == 1);
 }
 /* Reject symlink */
 reset_cal_state();
 assert(cal_write_atomic(sym_target, line, strlen(line)) == 1);
 assert(unlink(cache_p) == 0 && symlink(sym_target, cache_p) == 0);
 assert(cal_boot_init(700) == 1 && cal_active == 0 && cal_screen == 1);
 assert(unlink(cache_p) == 0);
 assert(access(local,F_OK)!=0);
 setenv("PD10_EMMC_STATE","rw",1);
 assert(cal_write_atomic(cache_p,line,strlen(line)));
 reset_cal_state();
 assert(cal_boot_init(800)&&cal_active&&access(local,F_OK)==0);
 assert(unlink(cache_p)==0);
 reset_cal_state();
 assert(cal_boot_init(900)&&cal_active&&!cal_screen);
 assert(cal_queue_sd_save(cal_a));
 assert(cal_write_atomic(cache_p,"bad",3));
 reset_cal_state();
 assert(cal_boot_init(901)&&cal_active);
 assert(cal_write_atomic(local,"bad",3));
 assert(cal_write_atomic(cache_p,line,strlen(line)));
 reset_cal_state();
 assert(cal_boot_init(902)&&cal_active);
 assert(!cal_read_matrix(local,saved,NULL));
 return 0;
}
'''
    )
    with tempfile.TemporaryDirectory(prefix='pd10-touch-cal-c-') as td:
        t = Path(td)
        cfile = t / 'touch_cal_test.c'
        exe = t / 'touch_cal_test'
        cfile.write_text(code)
        subprocess.run(
            [*cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-variable', str(cfile), '-o', str(exe)],
            check=True,
        )
        subprocess.run([str(exe), str(t)], check=True)
    print('PASS: clock-touch-ui.h SD calibration first-run, reload, fallback, late-mount and corrupt-file tests')


def test_usb_storage_touch_cal() -> None:
    usb_sh = PAYLOAD / 'usb-storage.sh'
    subprocess.run(['sh', '-n', str(usb_sh)], check=True)
    valid_line = 'PD10CAL 1 0.012200 1.724860 -22.667230 0.579740 -0.024310 5.102120\n'
    newer_line = 'PD10CAL 1 0.015000 1.710000 -18.000000 0.585000 -0.010000 4.000000\n'

    with tempfile.TemporaryDirectory(prefix='pd10-touch-cal-sd-') as td:
        t = Path(td)
        log = t / 'log'
        mp = t / 'mp'
        sysfs = t / 'sysfs'
        for d in (log, mp, sysfs):
            d.mkdir()
        (mp / 'PD10-LOG.OK').write_text('PD10-LOG-CARD\n')
        allow_writes = sysfs / 'allow_writes'
        write_cid = sysfs / 'write_cid'
        allow_writes.write_text('0\n')
        write_cid.write_text('')

        driver = t / 'run_cal_sd.sh'
        driver.write_text(r'''
script=$1; log=$2; mp=$3; sysfs=$4; action=$5; mode=$6
set -- --library
. "$script"
LOG=$log; MP=$mp; PARAM=$sysfs/allow_writes; CIDPARAM=$sysfs/write_cid
card='mmcblk1 00112233445566778899aabbccddeeff'
mounted=1; mounted_dev=/dev/mmcblk1p1; udc=mock-udc; attached=''
marked=1; [ "$mode" != unmarked ] || marked=0
BB=mock_bb
mock_bb() {
 case "$1" in
  mock_bb) shift; mock_bb "$@"; return $?;;
  timeout) shift; [ "$1" = -s ] && shift 2; shift; mock_bb "$@"; return $?;;
  sh) shift; sh "$@"; return $?;;
  cat)
   case "$2" in
    /sys/class/udc/mock-udc/state)
     if [ "$mode" = usb_connected ]; then printf 'configured\n'; else printf 'not attached\n'; fi; return 0;;
    /sys/bus/platform/devices/c1210000.usb/usb_link)
     if [ "$mode" = usb_connected ]; then
      printf 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=7 BOUND=1 IRQ=5 RESET=1 CONNECT=1 DISCONNECT=0 RETRY=0 DEVCTL=99 POWER=60 FADDR=05 L1MASK=00000000 L1STATUS=00000000\n'
     elif [ "$mode" = wall_charger ]; then
      printf 'READY=1 VBUS=3 DEVICE=1 PULLUP=1 STATE=0 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=0 DEVCTL=99 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000\n'
     else
      printf 'READY=1 VBUS=0 DEVICE=1 PULLUP=0 STATE=0 BOUND=1 IRQ=0 RESET=0 CONNECT=0 DISCONNECT=0 RETRY=0 DEVCTL=80 POWER=60 FADDR=00 L1MASK=00000000 L1STATUS=00000000\n'
     fi; return 0;;
   esac
   command "$@"; return $?;;
  blockdev|mount) return 0;;
  sync)
   if [ "$mode" = race_update ]; then
    printf '%s\n' "$PD10_TEST_NEWER" > "$LOG/touch-cal-save-request"
   fi
   return 0;;
  --list) printf 'awk\nblockdev\ncat\nhead\nmkdir\nmount\nmv\nreadlink\nrm\nsh\nsync\ntimeout\numount\n'; return 0;;
  *) command "$@"; return $?;;
 esac
}
find_sd() { printf '%s\n' "$card"; }
audio_devices_valid() { return 0; }
audio_lun_empty() { return 0; }
not_mounted() { return 0; }
stop_local() { mounted=0; return 0; }
mount_local() { mounted=1; mounted_dev=/dev/mmcblk1p1; sd_touch_cal_stage; return 0; }
if [ "$action" = stage ]; then
 sd_touch_cal_stage
else
 save_sd_touch_cal_impl
fi
''')

        # 1. First run stage (no file on SD) -> creates sd-touch-cal.missing.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'stage', 'ok'], check=True)
        assert (log / 'sd-touch-cal.missing').exists()
        assert not (log / 'sd-touch-cal.conf').exists()

        # 2. Save refused while PC USB connected; request stays queued, gate stays locked.
        (log / 'touch-cal-save-request').write_text(valid_line)
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'usb_connected'], check=True)
        assert 'WAIT: odłącz kabel USB od PC' in (log / 'sd-touch-cal-status.txt').read_text()
        assert (log / 'touch-cal-save-request').exists()
        assert not (mp / 'pd10-touch-cal.conf').exists()
        assert allow_writes.read_text().strip() == '0'

        # 3. Save refused when SD card lacks PD10-LOG.OK marker.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'unmarked'], check=True)
        assert 'PD10-LOG.OK' in (log / 'sd-touch-cal-status.txt').read_text()
        assert (log / 'touch-cal-save-request').exists()
        assert not (mp / 'pd10-touch-cal.conf').exists()

        # 4. Wall charger -> saves pd10-touch-cal.conf to SD, clears request & missing, re-locks gate.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'wall_charger'], check=True)
        assert 'SD TOUCH CAL OK: zapisano pd10-touch-cal.conf' in (log / 'sd-touch-cal-status.txt').read_text()
        assert not (log / 'touch-cal-save-request').exists()
        assert not (log / 'sd-touch-cal.missing').exists()
        assert (mp / 'pd10-touch-cal.conf').read_text() == valid_line
        assert allow_writes.read_text().strip() == '0'
        assert write_cid.read_text().strip() == '00112233445566778899aabbccddeeff'

        # 5. Next boot stage -> copies pd10-touch-cal.conf from SD to RAM cache.
        (log / 'sd-touch-cal.conf').unlink()
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'stage', 'ok'], check=True)
        assert (log / 'sd-touch-cal.conf').read_text() == valid_line
        assert not (log / 'sd-touch-cal.missing').exists()

        # 6. Pending save request prevents mount stage from clobbering newer RAM calibration.
        (log / 'sd-touch-cal.conf').write_text(newer_line)
        (log / 'touch-cal-save-request').write_text(newer_line)
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'stage', 'ok'], check=True)
        assert (log / 'sd-touch-cal.conf').read_text() == newer_line

        # 7. Concurrent recalibration during save preserves the newer request for the next pass.
        (log / 'touch-cal-save-request').write_text(valid_line)
        env = os.environ.copy()
        env['PD10_TEST_NEWER'] = newer_line.strip()
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'race_update'], check=True, env=env)
        assert (log / 'touch-cal-save-request').read_text() == newer_line
        # Follow-up pass writes newer_line and clears request.
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'ok'], check=True)
        assert not (log / 'touch-cal-save-request').exists()
        assert (mp / 'pd10-touch-cal.conf').read_text() == newer_line

        # 8. Malformed request is rejected and never written to SD.
        (log / 'touch-cal-save-request').write_text('PD10CAL 1 1 2 3 4 5 6\nEXTRA_LINE\n')
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'save', 'ok'], check=True)
        assert 'FAIL:' in (log / 'sd-touch-cal-status.txt').read_text()
        assert not (log / 'touch-cal-save-request').exists()
        assert (mp / 'pd10-touch-cal.conf').read_text() == newer_line

        # 9. Symlink pd10-touch-cal.conf on SD is ignored on stage.
        (mp / 'pd10-touch-cal.conf').unlink()
        secret = t / 'secret.txt'
        secret.write_text(valid_line)
        (mp / 'pd10-touch-cal.conf').symlink_to(secret)
        (log / 'sd-touch-cal.conf').unlink()
        subprocess.run(['sh', str(driver), str(usb_sh), str(log), str(mp), str(sysfs), 'stage', 'ok'], check=True)
        assert not (log / 'sd-touch-cal.conf').exists()
        assert (log / 'sd-touch-cal.missing').exists()
    print('PASS: usb-storage.sh SD touch calibration staging, RW gate, USB safety, race guard and symlink checks')


if __name__ == '__main__':
    test_c_touch_calibration()
    test_usb_storage_touch_cal()
