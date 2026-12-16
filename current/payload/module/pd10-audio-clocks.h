/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_AUDIO_CLOCKS_H
#define PD10_AUDIO_CLOCKS_H

#include <linux/bits.h>
#include <linux/errno.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/ioport.h>

/* MT6575 GPL clock manager, 4Fwolf/gs202-kernel-3.0.13,
 * 29337a97a71535fac5e0d31b5c862e2e76a7bc5b:
 * mediatek/platform/mt6575/kernel/core/mt6575_clock_manager.c,
 * enable_audio_core() and enable_clock_internal().
 * Every AFE clock request requires AUDIO_CORE AND F26M, then audio WAY_EN.
 * The mapped resource starts at MMSYS2_CG_CON (+0x300), so MM2AXI_CON0
 * (+0x400) is at mapping +0x100. This is not an AFE register offset.
 */
#define PD10_AUDIO_CORE_ID 178
#define PD10_AUDIO_MM2_GATES (BIT(18) | BIT(15))
#define PD10_AUDIO_MM2AXI_OFFSET 0x100
#define PD10_AUDIO_MM2AXI_WAY BIT(3)
#define PD10_AUDIO_MM2_BYTES 0x104

static inline bool pd10_audio_clock_has_resources(void __iomem *mm2,
						resource_size_t bytes)
{
	return mm2 && bytes >= PD10_AUDIO_MM2_BYTES;
}

/* Called with CCF prepare serialization, after the shared MM source/power
 * sequence. Never clear another engine's gate or WAY_EN bit. The provider
 * preserves shared clocks on unprepare, as it does for other MM consumers.
 */
static int pd10_audio_clock_prepare(void __iomem *mm2, resource_size_t bytes)
{
	u32 value;

	if (!pd10_audio_clock_has_resources(mm2, bytes))
		return -ENODEV;
	writel(PD10_AUDIO_MM2_GATES, mm2 + 8);
	if (readl_poll_timeout(mm2, value, !(value & PD10_AUDIO_MM2_GATES),
			       10, 10000))
		return -EIO;
	value = readl(mm2 + PD10_AUDIO_MM2AXI_OFFSET);
	writel(value | PD10_AUDIO_MM2AXI_WAY, mm2 + PD10_AUDIO_MM2AXI_OFFSET);
	if (!(readl(mm2 + PD10_AUDIO_MM2AXI_OFFSET) & PD10_AUDIO_MM2AXI_WAY))
		return -EIO;
	return 0;
}

#endif
