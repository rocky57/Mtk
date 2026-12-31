#!/usr/bin/env python3
import os, subprocess, tempfile
from pathlib import Path

P = Path(__file__).resolve().parent

with tempfile.TemporaryDirectory() as d:
 p = Path(d) / 'rgu_restart.c'
 exe = Path(d) / 'rgu_restart'
 p.write_text(r"""
#include <assert.h>
#include "pd10-rgu-restart.h"

int main(void) {
 /* MT6575 TopRGU physical window covers WDT_SWRST at +0x14 (size 0x18). */
 assert(PD10_RGU_BASE == 0xc0000000UL);
 assert(PD10_RGU_SIZE == 0x18UL);
 assert(PD10_RGU_MODE == 0x00U);
 assert(PD10_RGU_RESTART == 0x08U);
 assert(PD10_RGU_SWRST == 0x14U);
 assert(PD10_RGU_SWRST + 2U <= PD10_RGU_SIZE);

 /* 16-bit MT6575 keys (not 32-bit MT6589 keys). */
 assert(PD10_RGU_MODE_KEY == 0x2200U);
 assert(PD10_RGU_RESTART_KEY == 0x1971U);
 assert(PD10_RGU_SWRST_KEY == 0x1209U);

 /* Normal reboot: key | EXTEN | AUTO_RESTART (0x2214), EN=0, EXT_POL=0, IRQ_EN=0. */
 unsigned short normal_mode = pd10_rgu_restart_mode_value(false);
 assert(normal_mode == 0x2214U);
 assert((normal_mode & 0x0001U) == 0U);
 assert((normal_mode & 0x0002U) == 0U);
 assert((normal_mode & 0x0004U) != 0U);
 assert((normal_mode & 0x0008U) == 0U);
 assert((normal_mode & 0x0010U) != 0U);

 /* Recovery reboot: key | EXTEN (0x2204), AUTO_RESTART=0 so bootloader honors RTC_PDN1. */
 unsigned short rec_mode = pd10_rgu_restart_mode_value(true);
 assert(rec_mode == 0x2204U);
 assert((rec_mode & 0x0001U) == 0U);
 assert((rec_mode & 0x0002U) == 0U);
 assert((rec_mode & 0x0004U) != 0U);
 assert((rec_mode & 0x0008U) == 0U);
 assert((rec_mode & 0x0010U) == 0U);

 /* Command + latched rtc_reboot_mode precedence. */
 assert(!pd10_rgu_is_recovery_cmd(NULL, false));
 assert(pd10_rgu_is_recovery_cmd(NULL, true));
 assert(pd10_rgu_is_recovery_cmd("recovery", false));
 assert(pd10_rgu_is_recovery_cmd("recovery", true));
 assert(pd10_rgu_is_recovery_cmd("bootloader", false));
 assert(pd10_rgu_is_recovery_cmd("fastboot", false));
 assert(!pd10_rgu_is_recovery_cmd("normal", true));
 assert(!pd10_rgu_is_recovery_cmd("normal", false));
 assert(!pd10_rgu_is_recovery_cmd("", false));
 assert(pd10_rgu_is_recovery_cmd("", true));
 assert(!pd10_rgu_is_recovery_cmd("charger", false));
 assert(pd10_rgu_is_recovery_cmd("charger", true));

 /* MT6575 RTC BBPU power-down values: KEY(0x4300), PWREN(0)=0, BBPU(2)=0. */
 assert(PD10_RTC_BBPU_REG == 0x00U);
 assert(PD10_RTC_WRTGR_REG == 0x74U);
 assert(pd10_rtc_bbpu_powerdown_value(true) == 0x4308U);
 assert((pd10_rtc_bbpu_powerdown_value(true) & PD10_RTC_BBPU_PWREN) == 0U);
 assert((pd10_rtc_bbpu_powerdown_value(true) & PD10_RTC_BBPU_BBPU) == 0U);
 assert(pd10_rtc_bbpu_powerdown_value(false) == 0x4300U);
 assert((pd10_rtc_bbpu_powerdown_value(false) & PD10_RTC_BBPU_AUTO) == 0U);
 return 0;
}
""")
 subprocess.run(
  [os.environ.get('CC', 'cc'), '-std=c99', '-Wall', '-Wextra', '-Werror', '-I', str(P), str(p), '-o', str(exe)],
  check=True,
 )
 subprocess.run([str(exe)], check=True)

clk = (P / 'clk-mt6575-pd10.c').read_text()
assert '#include "pd10-rgu-restart.h"' in clk
assert 'devm_ioremap(d,PD10_RGU_BASE,PD10_RGU_SIZE)' in clk
assert 'c->restart_nb.priority=200;' in clk
assert 'register_restart_handler(&c->restart_nb)' in clk
assert 'unregister_restart_handler(&c->restart_nb)' in clk
assert clk.index('PD10_RGU_RESTART_KEY') < clk.index('writew(mode, c->rgu + PD10_RGU_MODE)') < clk.index('udelay(100)') < clk.index('PD10_RGU_SWRST_KEY')
assert 'pm_power_off = pd10_rtc_power_off;' in clk
assert 'pd10_rtc_bbpu_powerdown_value(true)' in clk
assert 'pd10_unregister_poweroff' in clk
print('PASS: MT6575 TopRGU restart and RTC BBPU pm_power_off handlers verified')
