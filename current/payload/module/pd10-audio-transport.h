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

static void pcm_irq_progress_locked(struct audio *a);
static void pcm_notify(struct audio *a, struct snd_pcm_substream *s);
static void pcm_xrun(struct audio *a, struct snd_pcm_substream *s,
                     const char *reason, dma_addr_t ring, u32 cur);
static void stop_locked(struct audio *a);
static void queue_amp_stop(struct audio *a);

static irqreturn_t audio_irq_handler(int irq, void *data)
{
 struct audio *a = data;
 unsigned long flags;
 u32 status;
 struct snd_pcm_substream *s;
 dma_addr_t ring = 0;
 u32 cur = 0;
 bool failed = false;
 spin_lock_irqsave(&a->lock, flags);
 if (!a->irq_line_enabled) {
  spin_unlock_irqrestore(&a->lock, flags);
  return IRQ_HANDLED;
 }
 s = a->running_stream;
 a->irq_calls++;
 status = readl(a->afe + IRQ_STATUS);
 a->irq_status = status;
 if (status & IRQ1_ON) {
  writel(IRQ1_ON, a->afe + IRQ_CLEAR);
  if (!(readl(a->afe + IRQ_STATUS) & IRQ1_ON)) {
   if (s) pcm_irq_progress_locked(a);
   goto out;
  }
 }
 /* A missing status bit or uncleared level may be an interrupt storm. */
 a->irq_failed = true;
 failed = true;
 if (s) {
  ring = audio_ring_addr(a);
  cur = readl(a->afe + DL1_CUR);
  spin_lock(&a->diag_lock);
  a->active.xruns++;
  spin_unlock(&a->diag_lock);
  stop_locked(a);
  queue_amp_stop(a);
 } else {
  a->irq_line_enabled = false;
  disable_irq_nosync(a->irq);
 }
out:
 spin_unlock_irqrestore(&a->lock, flags);
 /* sync_stop drains this handler before hw_free/close can release s. */
 if (s && failed)
  pcm_xrun(a, s, "irq-ack-xrun", ring, cur);
 else if (s)
  pcm_notify(a, s);
 return IRQ_HANDLED;
}

static int audio_irq_prepare(struct audio *a, struct snd_pcm_substream *s)
{
 unsigned long flags;
 u32 v, period = s->runtime->period_size;
 u32 rate = PD10_AUDIO_RATE == 44100 ? 9U : 10U;
 if (a->irq <= 0) return -ENODEV;
 a->irq_saved_con = readl(a->afe + IRQ_CON);
 if (a->irq_saved_con & 0xf) return -EBUSY;
 a->irq_saved_cnt = readl(a->afe + IRQ_CNT1);
 a->irq_configured = true;
 a->irq_count = a->irq_calls = a->irq_status = 0;
 a->irq_failed = false;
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
 if ((readl(a->afe + IRQ_CON) & IRQ1_FIELDS) != (a->irq_saved_con & IRQ1_FIELDS) ||
     readl(a->afe + IRQ_CNT1) != a->irq_saved_cnt)
  WRITE_ONCE(a->fault, true);
 a->irq_configured = false;
}

/* Caller holds a->lock. ALSA converts interleaved frames to bytes, channel
 * zero. The DRAM buffer is staging for copy_user only. */
static bool sram_copy_valid(struct audio *a, struct snd_pcm_substream *s,
                            int channel, unsigned long pos, unsigned long bytes,
                            const u32 *generation)
{
 size_t ring = a->sram_ready_bytes, dma_bytes = s->runtime->dma_bytes;
 bool owner = READ_ONCE(a->stream) == s, prepared = a->prepared_stream == s;
 bool clocks = a->sram_clocks_on, fault = READ_ONCE(a->fault);
 const char *reason = NULL;

 /* PREPARE checks the open owner before publishing the ring. Teardown
  * revokes the prepared owner under this lock before releasing the ring. */
 if (a->prepared_stream && !prepared) reason = "stream-owner";
 else if (!prepared || !ring) reason = "not-prepared";
 else if (!clocks) reason = "clocks-off";
 else if (fault) reason = "fault";
 else if (channel != 0 && channel != -1) reason = "channel";
 else if (dma_bytes != ring || ring > AUDIO_SRAM_SIZE || ring > DMA_BYTES)
  reason = "dma-bytes";
 else if (pos > ring) reason = "offset";
 else if (bytes > ring - pos) reason = "length";
 else if ((pos | bytes) & 3) reason = "alignment";
 else if (generation && *generation != a->sram_generation) reason = "prepare-changed";

 if (generation && !reason) return true;
 spin_lock(&a->diag_lock);
 if (!generation) a->active.copy_calls++;
 if (reason) a->active.copy_rejected++;
 a->active.copy_error = reason;
 a->active.copy_channel = channel;
 a->active.copy_owner = owner;
 a->active.copy_prepared = prepared;
 a->active.copy_clocks = clocks;
 a->active.copy_fault = fault;
 a->active.copy_pos = pos;
 a->active.copy_bytes = bytes;
 a->active.copy_ring_bytes = ring;
 a->active.copy_runtime_bytes = dma_bytes;
 spin_unlock(&a->diag_lock);
 return !reason;
}
static void sram_copy_committed(struct audio *a, unsigned long bytes)
{
 unsigned long flags;

 wmb();
 spin_lock_irqsave(&a->diag_lock, flags);
 if (a->active.mode == AUDIO_ACTIVE_NONE) a->active.copy_prestart_bytes += bytes;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static int sram_copy_user(struct snd_pcm_substream *s, int channel,
                          unsigned long pos, void __user *buf, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 u32 generation;
 bool valid;

 spin_lock_irqsave(&a->lock, flags);
 valid = sram_copy_valid(a, s, channel, pos, bytes, NULL);
 generation = a->sram_generation;
 spin_unlock_irqrestore(&a->lock, flags);
 if (!valid) return -EINVAL;
 if (copy_from_user(a->dma_area + pos, buf, bytes)) return -EFAULT;
 spin_lock_irqsave(&a->lock, flags);
 /* Teardown can invalidate the ring while copy_from_user sleeps. */
 if (!sram_copy_valid(a, s, channel, pos, bytes, &generation)) {
  spin_unlock_irqrestore(&a->lock, flags);
  return -EINVAL;
 }
 memcpy_toio(a->sram + pos, a->dma_area + pos, bytes);
 sram_copy_committed(a, bytes);
 spin_unlock_irqrestore(&a->lock, flags);
 return 0;
}
static int sram_copy_kernel(struct snd_pcm_substream *s, int channel,
                            unsigned long pos, void *buf, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 bool valid;

 spin_lock_irqsave(&a->lock, flags);
 valid = sram_copy_valid(a, s, channel, pos, bytes, NULL);
 if (valid) {
  memcpy_toio(a->sram + pos, buf, bytes);
  sram_copy_committed(a, bytes);
 }
 spin_unlock_irqrestore(&a->lock, flags);
 return valid ? 0 : -EINVAL;
}
static int sram_fill_silence(struct snd_pcm_substream *s, int channel,
                             unsigned long pos, unsigned long bytes)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 bool valid;

 spin_lock_irqsave(&a->lock, flags);
 valid = sram_copy_valid(a, s, channel, pos, bytes, NULL);
 if (valid) {
  memset_io(a->sram + pos, 0, bytes);
  sram_copy_committed(a, bytes);
 }
 spin_unlock_irqrestore(&a->lock, flags);
 return valid ? 0 : -EINVAL;
}
#endif
