// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 audio-only static SYSRAM owner and AFE MCU IRQ1 transport.
 * BSP: Demeterp/w732_kernel_src 7fc283d1e0b00d51748c824ed7f311609211d8fe.
 * mt6575_sysram_layout.h, mt6575_sysram.c, auddrv_register.h,
 * auddrv_kernel_driver.c, mt6575_irq.h and irq.c. No GPU bank switching.
 * Included after audio_error(), before the PCM state machine. */
#ifndef PD10_AUDIO_TRANSPORT_H
#define PD10_AUDIO_TRANSPORT_H

static int audio_sram_prepare(struct audio *a)
{
 int rc;
 if (!a->sram || !a->smi_switch || !a->sram_clks ||
     !a->bytes || a->bytes > AUDIO_SRAM_SIZE || (a->bytes & 31))
  return -EINVAL;
 audio_phase(a, "sysram-enable-clocks");
 rc = clk_bulk_prepare_enable(2, a->sram_clks);
 if (rc) return rc;
 a->sram_clocks_on = true;
 audio_phase(a, "sysram-check-owner");
 /* Static AUDIO resides in the shared tail of bank2. Never steal it. */
 if (readl(a->smi_switch) & BIT(2))
  return audio_error(a, "sysram-owned-by-mfg", -EBUSY, BANK_AFE,
                     DL1_BASE, BIT(2), 0, readl(a->smi_switch));
 audio_phase(a, "sysram-test-ring");
 writel(0x55aa12ef, a->sram);
 writel(0xa55ac321, a->sram + a->bytes - 4);
 if (readl(a->sram) != 0x55aa12ef ||
     readl(a->sram + a->bytes - 4) != 0xa55ac321)
  return audio_error(a, "sysram-pattern-readback", -EIO, BANK_AFE,
                     DL1_BASE, ~0U, 0x55aa12ef, readl(a->sram));
 memset_io(a->sram, 0, a->bytes);
 wmb();
 return 0;
}

static void audio_sram_release(struct audio *a)
{
 if (!a->sram_clocks_on) return;
 clk_bulk_disable_unprepare(2, a->sram_clks);
 a->sram_clocks_on = false;
}

/* Do not synchronize an IRQ while holding the PCM lock or a->lock. */
static void audio_irq_disarm(struct audio *a)
{
 unsigned long flags;
 if (!a->irq_configured) return;
 spin_lock_irqsave(&a->lock, flags);
 if (a->irq_line_enabled) {
  a->irq_line_enabled = false;
  disable_irq_nosync(a->irq);
 }
 spin_unlock_irqrestore(&a->lock, flags);
 synchronize_irq(a->irq);
}

static irqreturn_t audio_irq_handler(int irq, void *data)
{
 struct audio *a = data;
 unsigned long flags;
 u32 status;
 spin_lock_irqsave(&a->lock, flags);
 status = readl(a->afe + IRQ_STATUS);
 a->irq_status = status;
 if (status & IRQ1_ON) {
  writel(IRQ1_ON, a->afe + IRQ_CLEAR);
  if (!(readl(a->afe + IRQ_STATUS) & IRQ1_ON)) {
   if (a->running) {
    a->irq_count++;
    mod_delayed_work(system_wq, &a->poll, 0);
   }
   goto out;
  }
 }
 /* A missing status bit or uncleared level may be an interrupt storm.
  * Mask the CPU IRQ, retain evidence, let work context stop ALSA. */
 a->irq_failed = true;
 if (a->irq_line_enabled) {
  a->irq_line_enabled = false;
  disable_irq_nosync(a->irq);
 }
 if (a->running) mod_delayed_work(system_wq, &a->poll, 0);
out:
 spin_unlock_irqrestore(&a->lock, flags);
 return IRQ_HANDLED;
}

static int audio_irq_prepare(struct audio *a, struct snd_pcm_substream *s)
{
 unsigned long flags;
 u32 v, period = s->runtime->period_size;
 u32 rate = PD10_AUDIO_RATE == 44100 ? 9U : 10U;
 if (a->irq <= 0 || !a->irq_pol || !period) return -ENODEV;
 a->irq_saved_con = readl(a->afe + IRQ_CON);
 if (a->irq_saved_con & 0xf) return -EBUSY;
 a->irq_saved_cnt = readl(a->afe + IRQ_CNT1);
 a->irq_saved_pol = readl(a->irq_pol);
 a->irq_configured = true;
 a->irq_count = a->irq_seen = a->irq_status = 0;
 a->irq_failed = false;
 /* BSP IRQF_TRIGGER_LOW: the SoC inverter presents LEVEL_HIGH to GIC.
  * Own only SPI91's polarity bit, never the entire shared register. */
 writel(a->irq_saved_pol | AUDIO_IRQ_POL_BIT, a->irq_pol);
 if (!(readl(a->irq_pol) & AUDIO_IRQ_POL_BIT))
  return audio_error(a, "irq-polarity-readback", -EIO, BANK_AFE,
                     IRQ_CON, AUDIO_IRQ_POL_BIT, AUDIO_IRQ_POL_BIT, readl(a->irq_pol));
 v = (a->irq_saved_con & ~IRQ1_FIELDS) | (rate << 4);
 writel(v, a->afe + IRQ_CON);
 writel(period, a->afe + IRQ_CNT1);
 writel(IRQ1_ON, a->afe + IRQ_CLEAR);
 if ((readl(a->afe + IRQ_CON) & IRQ1_FIELDS) != (v & IRQ1_FIELDS) ||
     readl(a->afe + IRQ_CNT1) != period ||
     (readl(a->afe + IRQ_STATUS) & IRQ1_ON))
  return audio_error(a, "irq-prepare-readback", -EIO, BANK_AFE,
                     IRQ_CNT1, ~0U, period, readl(a->afe + IRQ_CNT1));
 spin_lock_irqsave(&a->lock, flags);
 a->irq_line_enabled = true;
 spin_unlock_irqrestore(&a->lock, flags);
 enable_irq(a->irq);
 return 0;
}

static void audio_irq_restore(struct audio *a)
{
 u32 v;
 if (!a->irq_configured) return;
 v = readl(a->afe + IRQ_CON);
 writel((v & ~IRQ1_FIELDS) | (a->irq_saved_con & IRQ1_FIELDS),
        a->afe + IRQ_CON);
 writel(a->irq_saved_cnt, a->afe + IRQ_CNT1);
 writel(IRQ1_ON, a->afe + IRQ_CLEAR);
 v = readl(a->irq_pol);
 writel((v & ~AUDIO_IRQ_POL_BIT) | (a->irq_saved_pol & AUDIO_IRQ_POL_BIT),
        a->irq_pol);
 if ((readl(a->irq_pol) & AUDIO_IRQ_POL_BIT) != (a->irq_saved_pol & AUDIO_IRQ_POL_BIT) ||
     (readl(a->afe + IRQ_CON) & IRQ1_FIELDS) != (a->irq_saved_con & IRQ1_FIELDS) ||
     readl(a->afe + IRQ_CNT1) != a->irq_saved_cnt)
  WRITE_ONCE(a->fault, true);
 a->irq_configured = false;
}

/* ALSA's byte offsets are within a non-mmap S16_LE stereo ring. The DRAM
 * buffer is merely staging for copy_user; AFE sees only SRAM in D3/D5. */
static bool sram_copy_valid(struct audio *a, struct snd_pcm_substream *s,
                            unsigned long pos, unsigned long bytes)
{
 return READ_ONCE(a->sram_clocks_on) && !READ_ONCE(a->fault) &&
        a->stream == s && !((pos | bytes) & 3) &&
        pos <= s->runtime->dma_bytes && bytes <= s->runtime->dma_bytes - pos &&
        s->runtime->dma_bytes <= AUDIO_SRAM_SIZE;
}
static int sram_copy_user(struct snd_pcm_substream *s, int channel,
                          unsigned long pos, void __user *buf, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 if (!sram_copy_valid(a, s, pos, bytes)) return -EINVAL;
 if (copy_from_user(a->dma_area + pos, buf, bytes)) return -EFAULT;
 memcpy_toio(a->sram + pos, a->dma_area + pos, bytes);
 wmb();
 return 0;
}
static int sram_copy_kernel(struct snd_pcm_substream *s, int channel,
                            unsigned long pos, void *buf, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 if (!sram_copy_valid(a, s, pos, bytes)) return -EINVAL;
 memcpy_toio(a->sram + pos, buf, bytes);
 wmb();
 return 0;
}
static int sram_fill_silence(struct snd_pcm_substream *s, int channel,
                             unsigned long pos, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 if (!sram_copy_valid(a, s, pos, bytes)) return -EINVAL;
 memset_io(a->sram + pos, 0, bytes);
 wmb();
 return 0;
}
#endif
