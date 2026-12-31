/* SPDX-License-Identifier: GPL-2.0-only */
/* MT6575 TopRGU (0xc0000000) software reset helper for PD10.
 *
 * Inherited mainline/mt6577 mtk_wdt_restart() writes only WDT_SWRST (0x14)
 * without programming MT6575 WDT_MODE (16-bit key 0x2200, EXTEN bit 2, and
 * AUTO_RESTART bit 4 for normal reboot). Without EXTEN + AUTO_RESTART,
 * reboot(LINUX_REBOOT_CMD_RESTART) shuts down the display and never restarts
 * into the bootloader. */
#ifndef PD10_RGU_RESTART_H
#define PD10_RGU_RESTART_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#endif

#define PD10_RGU_BASE 0xc0000000UL
#define PD10_RGU_SIZE 0x18UL

#define PD10_RGU_MODE 0x00U
#define PD10_RGU_RESTART 0x08U
#define PD10_RGU_SWRST 0x14U

#define PD10_RGU_MODE_KEY 0x2200U
#define PD10_RGU_MODE_EXTEN 0x0004U
#define PD10_RGU_MODE_AUTO_RESTART 0x0010U
#define PD10_RGU_RESTART_KEY 0x1971U
#define PD10_RGU_SWRST_KEY 0x1209U

static inline unsigned short pd10_rgu_restart_mode_value(bool recovery)
{
	/* Clears EN(0), EXT_POL(1), IRQ_EN(3).
	 * Normal reboot sets EXTEN(2) | AUTO_RESTART(4) (bypass power-key).
	 * Recovery reboot sets EXTEN(2) only, matching MT6575 arch_reset("recovery")
	 * where RTC_PDN1 bit 4 selects recovery mode in the bootloader. */
	return (unsigned short)(PD10_RGU_MODE_KEY | PD10_RGU_MODE_EXTEN |
				(recovery ? 0U : PD10_RGU_MODE_AUTO_RESTART));
}

static inline bool pd10_rgu_is_recovery_cmd(const char *cmd, bool latched_recovery)
{
	if (cmd && (!strcmp(cmd, "recovery") || !strcmp(cmd, "bootloader") || !strcmp(cmd, "fastboot")))
		return true;
	if (cmd && !strcmp(cmd, "normal"))
		return false;
	return latched_recovery;
}

/* MT6575 RTC_BBPU (rtc+0x00) power-down helpers for pm_power_off.
 * Clearing PWREN (bit 0) and BBPU (bit 2) with key 0x4300 and committing
 * RTC_WRTGR (rtc+0x74) drops PWRHOLD to MT6329 PMIC. */
#define PD10_RTC_BBPU_REG 0x00U
#define PD10_RTC_WRTGR_REG 0x74U
#define PD10_RTC_BBPU_KEY 0x4300U
#define PD10_RTC_BBPU_PWREN 0x0001U
#define PD10_RTC_BBPU_BBPU 0x0004U
#define PD10_RTC_BBPU_AUTO 0x0008U
#define PD10_RTC_BBPU_CBUSY 0x0040U

static inline unsigned short pd10_rtc_bbpu_powerdown_value(bool keep_auto)
{
	return (unsigned short)(PD10_RTC_BBPU_KEY |
				(keep_auto ? PD10_RTC_BBPU_AUTO : 0U));
}

#endif
