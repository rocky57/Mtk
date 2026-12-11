/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_AFE_DL1_H
#define PD10_AFE_DL1_H
#include <linux/io.h>
#include <linux/errno.h>
#include <linux/types.h>
#include <linux/bitops.h>
#define PD10_AFE_TOP_CON0 0x000
#define PD10_AFE_DL1_BASE 0x040
#define PD10_AFE_DL1_CUR  0x044
#define PD10_AFE_DL1_END  0x048
#define PD10_AFE_IRQ_STATUS 0x3a4
#define PD10_AFE_IRQ_CLEAR  0x3a8
#define PD10_AFE_DL1_MAX_BYTES 12288U
/* Call only with exclusive ownership, AFE clock enabled and DL1 stopped.
 * dma is a device-visible DMA address, not a CPU virtual address.
 * This helper is not an ALSA PCM driver and does not start DMA. */
static inline int pd10_afe_dl1_set_buffer(void __iomem *afe, u64 dma, u32 bytes)
{
 if (!bytes || bytes > PD10_AFE_DL1_MAX_BYTES || (bytes & 31) || (dma & 31) ||
     dma > 0xffffffffULL || dma + bytes - 1 > 0xffffffffULL)
  return -EINVAL;
 if (readl(afe + PD10_AFE_TOP_CON0) & BIT(2))
  return -EIO;
 writel((u32)dma, afe + PD10_AFE_DL1_BASE);
 writel((u32)(dma + bytes - 1), afe + PD10_AFE_DL1_END);
 return 0;
}
static inline u32 pd10_afe_dl1_position(void __iomem *afe)
{
 return readl(afe + PD10_AFE_DL1_CUR);
}
#endif
