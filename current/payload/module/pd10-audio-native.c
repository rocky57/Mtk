// SPDX-License-Identifier: GPL-2.0-only
/* PD10 ALSA playback and bounded hardware-tone test. The source profile is
 * derived from the GPL MT6575 kernel; a validated live profile is a separate
 * option. Neither profile is proof of audible output on this board.
 * Speaker writes use the MT6329 field allowlist. No capture/modem access. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/i2c.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/uaccess.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/hrtimer.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <linux/spinlock.h>
#include <linux/sysfs.h>
#include <sound/control.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include "pd10-audio-profile.h"
#include "pd10-spk-policy.h"
#ifndef PD10_AUDIO_PROFILE_SOURCE
#define PD10_AUDIO_PROFILE_SOURCE 0
#endif
#if PD10_AUDIO_PROFILE_READY
#include "pd10-audio-source-profile.h"
#define TOP 0x000
#define DAC0 0x010
#define DAC1 0x014
#define DL1_BASE 0x040
#define DL1_CUR 0x044
#define DL1_END 0x048
#define AWB_BASE 0x070
#define AWB_CUR 0x074
#define AWB_END 0x078
#define IRQ_CON 0x3a0
#define IRQ_STATUS 0x3a4
#define IRQ_CLEAR 0x3a8
#define IRQ_CNT1 0x3ac
#define IRQ1_ON BIT(0)
#define IRQ1_FIELDS (BIT(0) | GENMASK(7,4))
#define AUDIO_SRAM_PA 0xc2038000U
#define AUDIO_SRAM_SIZE 0x7800U
#define TOP_CONTROL 0x200
#define TONE_ENABLE BIT(30)
#define DL1_ENABLE (BIT(0) | BIT(1))
#define AWB_ENABLE BIT(6)
/* PD10 readback: DAC_CON0[12] is asserted by hardware when AFE starts.
 * Its meaning is not documented here; preserve it, never treat it as DL1. */
#define DAC0_HW_OBSERVED BIT(12)
#define DAC0_BUSY_MASK (~(u32)DAC0_HW_OBSERVED)
#define PCM_DEFAULT_DEVICE 0
#define PCM_SRC2_LATE_DEVICE 1
#define PCM_SRC2_SETTLED_DEVICE 2
#define PCM_SRAM_DEVICE 3
#define PCM_DRAM_IRQ_DEVICE 4
#define PCM_SRAM_IRQ_DEVICE 5
#define MAX_BYTES 12288U
#define DMA_BYTES 16384U
#define MAX_PROFILE_STEPS 96U
#define TEST_TONE_MS 500U
#define MAX_SPEAKER_GAIN 8U
#define DEFAULT_SPEAKER_GAIN 7U
#define MAX_HW_SPEAKER_GAIN 5U
#define SC_CLKREQ2MD BIT(25)
#define BANK_AFE 0U
#define BANK_ABB 1U
#define BANK_PMIC 2U
#define BANK_SC 3U
#define BANK_LARB 4U
/* Capture the first failing operation before rollback can change registers.
 * No user-controlled address, register write or fault-reset interface. */
struct audio_failure {
 const char *phase, *operation;
 int error;
 u32 attempt, bank, reg, mask, expected, observed;
};
enum audio_active_mode { AUDIO_ACTIVE_NONE, AUDIO_ACTIVE_PCM, AUDIO_ACTIVE_TONE };
/* Fixed-size evidence from the powered path, retained after STOP restores the
 * route. Cursor observations show DMA progress, never proof of audible sound. */
struct audio_active {
 enum audio_active_mode mode;
 u32 attempt, variant, buffer_bytes;
 u32 top, dac0, dac1, conn0, conn1, conn2, conn3, conn4;
 u32 src2, src2_gain, sdm_con, sdm_gain, top_control;
 u32 base, cur, end, sc_clk, larb;
 bool amp_on;
 u32 polls, moving_polls, invalid_polls, late_polls, cursor_gaps, xruns;
 u32 timer_arms, timer_calls, period_elapsed, work_queued, work_calls, work_cancelled;
 u64 timer_deadline_ns, timer_max_late_ns;
 u32 copy_calls, copy_rejected, copy_pos, copy_bytes, copy_ring_bytes;
 u32 copy_runtime_bytes, copy_prestart_bytes;
 const char *copy_error;
 int copy_channel;
 bool copy_owner, copy_prepared, copy_clocks, copy_fault;
 u64 irq_bytes;
 u32 irq_periods, poll_periods, timer_rearms, timer_idle;
 u32 irq_count, irq_calls, irq_status;
 unsigned long first_jiffies, last_jiffies;
 u32 before_dac0, before_cur, before_irq, after_dac0, after_cur, after_irq;
 bool stopped;
 bool irq_failed;
 u64 first_ns, last_ns, measured_ns, observed_bytes, max_poll_ns;
};
/* Polling remains default; IRQ1 variants are isolated and unvalidated on PD10. */
struct pd10_reg { u16 offset; u32 mask, value; };
#if !PD10_AUDIO_PROFILE_SOURCE
#include "pd10-audio-profile-regs.h"
#endif
struct audio {
 struct device *dev;
 void __iomem *afe, *abb, *larb, *sc_clk;
 void __iomem *sram, *smi_switch;
 struct clk_bulk_data *sram_clks;
 int irq;
 bool sram_clocks_on, irq_configured, irq_line_enabled, irq_failed;
 u32 irq_saved_con, irq_saved_cnt, irq_count, irq_calls, irq_status;
 struct i2c_adapter *i2c;
 struct clk_bulk_data *clks;
 int nclk;
 struct snd_pcm_substream *stream;
 struct snd_pcm_substream *prepared_stream, *running_stream;
 struct snd_pcm_substream *cap_stream, *cap_prepared, *cap_running;
 struct hrtimer poll, cap_poll;
 void *cap_dma_area;
 dma_addr_t cap_dma;
 struct snd_dma_buffer cap_dmabuf;
 size_t cap_bytes;
 unsigned int cap_period_bytes, cap_last, cap_last_observed, cap_carry;
 bool cap_profile_on;
 struct work_struct amp_stop_work;
 struct work_struct control_work, control_unbound_work;
 spinlock_t lock;
 spinlock_t diag_lock;
 const char *phase;
 struct audio_failure failure, last_failure, previous_failure;
 struct audio_active active;
 u64 timer_calls_total, work_calls_total;
 u32 control_queued, control_calls, control_unbound_queued, control_unbound_calls;
 u32 attempt;
 unsigned int pcm_variant;
 /* path_lock serializes sleeping configuration and ownership. amp_lock is
  * separate so close_path can flush amp_stop_work without a lock cycle. */
 struct mutex path_lock, amp_lock;
 bool fault, profile_on, amp_on, tone_on, source_path;
 struct pd10_audio_step undo[MAX_PROFILE_STEPS];
 unsigned int undo_count, speaker_gain;
 u32 saved_top, saved_sc_clk, saved_base, saved_end, saved_dac1;
 void *dma_area;
 dma_addr_t dma;
 struct snd_dma_buffer dmabuf;
 size_t bytes, sram_ready_bytes;
 u32 sram_generation;
 unsigned int period_bytes, last, last_observed, carry;
 u64 last_poll_ns, last_irq_ns, last_cursor_ns, last_move_ns;
 bool saved;
};
static const struct snd_pcm_hardware hw = {
 .info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER,
 .formats = SNDRV_PCM_FMTBIT_S16_LE,
 .rates = PD10_AUDIO_RATE == 44100 ? SNDRV_PCM_RATE_44100 : SNDRV_PCM_RATE_48000,
 .rate_min = PD10_AUDIO_RATE, .rate_max = PD10_AUDIO_RATE,
 .channels_min = 2, .channels_max = 2,
 .buffer_bytes_max = MAX_BYTES, .period_bytes_min = 2048,
 .period_bytes_max = 6144, .periods_min = 2, .periods_max = 6,
};
static const struct snd_pcm_hardware cap_hw = {
 .info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER,
 .formats = SNDRV_PCM_FMTBIT_S16_LE,
 .rates = SNDRV_PCM_RATE_16000,
 .rate_min = 16000, .rate_max = 16000,
 .channels_min = 2, .channels_max = 2,
 .buffer_bytes_max = MAX_BYTES, .period_bytes_min = 1024,
 .period_bytes_max = 6144, .periods_min = 2, .periods_max = 6,
};
static bool audio_sram_variant(unsigned int v)
{
 return v == PCM_SRAM_DEVICE || v == PCM_SRAM_IRQ_DEVICE;
}
static bool audio_irq_variant(unsigned int v)
{
 return v == PCM_DRAM_IRQ_DEVICE || v == PCM_SRAM_IRQ_DEVICE;
}
static dma_addr_t audio_ring_addr(struct audio *a)
{
 return audio_sram_variant(a->pcm_variant) ? AUDIO_SRAM_PA : a->dma;
}
static bool pcm_route_ready(void)
{
 return !PD10_AUDIO_PROFILE_SOURCE || PD10_AUDIO_SOURCE_PCM_READY;
}
static void audio_phase(struct audio *a, const char *phase)
{
 unsigned long flags;
 spin_lock_irqsave(&a->diag_lock, flags);
 a->phase = phase;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void audio_attempt(struct audio *a, const char *phase)
{
 unsigned long flags;
 spin_lock_irqsave(&a->diag_lock, flags);
 a->attempt++;
 a->phase = phase;
 /* A latched safety fault must retain the original cause across retries. */
 if (!READ_ONCE(a->fault)) {
  if (a->failure.error) a->previous_failure = a->failure;
  memset(&a->failure, 0, sizeof(a->failure));
  memset(&a->last_failure, 0, sizeof(a->last_failure));
  memset(&a->active, 0, sizeof(a->active));
 }
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static int audio_error(struct audio *a, const char *operation, int error,
                       u32 bank, u32 reg, u32 mask, u32 expected, u32 observed)
{
 struct audio_failure failure;
 unsigned long flags;
 bool first;
 spin_lock_irqsave(&a->diag_lock, flags);
 failure = (struct audio_failure) {
  .phase = a->phase ? a->phase : "probe", .operation = operation,
  .error = error, .attempt = a->attempt, .bank = bank, .reg = reg,
  .mask = mask, .expected = expected, .observed = observed,
 };
 first = !a->failure.error;
 if (first) a->failure = failure;
 a->last_failure = failure;
 spin_unlock_irqrestore(&a->diag_lock, flags);
 /* Only the first error per attempt is printed. The full record remains
  * available after a busy kernel log wraps, and cleanup cannot replace it. */
 if (first)
  dev_err(a->dev, "AUDIO_FAIL attempt=%u phase=%s operation=%s errno=%d bank=%u reg=%03x mask=%08x expected=%08x observed=%08x\n",
          failure.attempt, failure.phase, failure.operation, -error,
          bank, reg, mask, expected, observed);
 return error;
}
static const char *audio_bank_name(u32 bank)
{
 switch (bank) {
 case BANK_AFE: return "AFE";
 case BANK_ABB: return "ABB";
 case BANK_PMIC: return "MT6329_BANK1";
 case BANK_SC: return "SC_CLK_CON";
 case BANK_LARB: return "LARB3";
 default: return "NONE";
 }
}
static const char *audio_active_name(enum audio_active_mode mode)
{
 switch (mode) {
 case AUDIO_ACTIVE_PCM: return "PCM";
 case AUDIO_ACTIVE_TONE: return "HARDWARE_TONE";
 default: return "NONE";
 }
}
/* Caller holds diag_lock, plus the PCM lock or exclusive path ownership.
 * Only digital registers already powered for this operation are read. */
static void audio_active_sample_locked(struct audio *a, u64 now, u32 cur)
{
 struct audio_active *v = &a->active;
 v->last_ns = now;
 v->last_jiffies = jiffies;
 v->top = readl(a->afe + TOP);
 v->dac0 = readl(a->afe + DAC0);
 v->dac1 = readl(a->afe + DAC1);
 v->conn0 = readl(a->afe + 0x020);
 v->conn1 = readl(a->afe + 0x024);
 v->conn2 = readl(a->afe + 0x028);
 v->conn3 = readl(a->afe + 0x02c);
 v->conn4 = readl(a->afe + 0x030);
 v->src2 = readl(a->afe + 0x108);
 v->src2_gain = readl(a->afe + 0x10c);
 v->sdm_con = readl(a->afe + 0x110);
 v->sdm_gain = readl(a->afe + 0x168);
 v->top_control = readl(a->afe + TOP_CONTROL);
 v->base = readl(a->afe + DL1_BASE);
 v->cur = cur;
 v->end = readl(a->afe + DL1_END);
 v->sc_clk = readl(a->sc_clk);
 v->larb = readl(a->larb);
 v->amp_on = READ_ONCE(a->amp_on);
 if (v->mode == AUDIO_ACTIVE_PCM && audio_irq_variant(v->variant)) {
  v->irq_count = READ_ONCE(a->irq_count);
  v->irq_calls = READ_ONCE(a->irq_calls);
  v->irq_status = READ_ONCE(a->irq_status);
  v->irq_failed = READ_ONCE(a->irq_failed);
 }
}
static void audio_active_begin(struct audio *a, enum audio_active_mode mode)
{
 unsigned long flags;
 u64 now = ktime_get_ns();
 spin_lock_irqsave(&a->diag_lock, flags);
 if (a->active.mode == AUDIO_ACTIVE_NONE) {
  a->active.first_ns = now;
  a->active.first_jiffies = jiffies;
 }
 a->active.mode = mode;
 a->active.attempt = a->attempt;
 a->active.variant = a->pcm_variant;
 a->active.buffer_bytes = mode == AUDIO_ACTIVE_PCM ? a->bytes : 0;
 audio_active_sample_locked(a, now, readl(a->afe + DL1_CUR));
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void audio_active_refresh(struct audio *a)
{
 unsigned long flags;
 spin_lock_irqsave(&a->diag_lock, flags);
 if (a->active.mode != AUDIO_ACTIVE_NONE)
  audio_active_sample_locked(a, ktime_get_ns(), readl(a->afe + DL1_CUR));
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void audio_active_poll(struct audio *a, u64 now, u64 interval,
                              u32 cur, u32 delta, bool invalid, bool late,
                              bool cursor_gap, bool xrun, bool irq)
{
 unsigned long flags;
 spin_lock_irqsave(&a->diag_lock, flags);
 a->active.polls++;
 if (delta) a->active.moving_polls++;
 if (invalid) a->active.invalid_polls++;
 if (late) a->active.late_polls++;
 if (cursor_gap) a->active.cursor_gaps++;
 if (xrun) a->active.xruns++;
 if (irq) {
  a->active.irq_periods++;
  a->active.irq_bytes += a->period_bytes;
 }
 a->active.observed_bytes += delta;
 if (!invalid && !late && !cursor_gap)
  a->active.measured_ns = now - a->active.first_ns;
 if (interval > a->active.max_poll_ns) a->active.max_poll_ns = interval;
 audio_active_sample_locked(a, now, cur);
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static ssize_t audio_diagnostics_show(struct device *d,
                                      struct device_attribute *attr, char *buf)
{
 struct snd_card *card = dev_get_drvdata(d);
 struct audio *a = card->private_data;
 struct audio_failure f, last, old;
 struct audio_active v;
 const char *phase;
 unsigned long flags;
 u32 attempt, expected_bps;
 u32 control_queued, control_calls, control_unbound_queued, control_unbound_calls;
 u64 timer_calls_total, work_calls_total;
 spin_lock_irqsave(&a->diag_lock, flags);
 f = a->failure; last = a->last_failure; old = a->previous_failure;
 v = a->active;
 timer_calls_total = a->timer_calls_total;
 work_calls_total = a->work_calls_total;
 control_queued = a->control_queued;
 control_calls = a->control_calls;
 control_unbound_queued = a->control_unbound_queued;
 control_unbound_calls = a->control_unbound_calls;
 phase = a->phase; attempt = a->attempt;
 spin_unlock_irqrestore(&a->diag_lock, flags);
 expected_bps = v.mode == AUDIO_ACTIVE_PCM ? PD10_AUDIO_RATE * 4U : 0U;
 /* Only always-enabled digital MMIO is sampled here. Reading the status
  * never enables clocks, accesses an unpowered ABB bank or transfers I2C. */
 return sysfs_emit(buf,
  "AUDIO_DIAG_VERSION=5\nATTEMPT=%u PHASE=%s FAULT_LATCHED=%u\n"
  "FIRST_ERROR_ATTEMPT=%u PHASE=%s OP=%s ERRNO=%d BANK=%s REG=%03x MASK=%08x EXPECTED=%08x OBSERVED=%08x\n"
  "LAST_ERROR_ATTEMPT=%u PHASE=%s OP=%s ERRNO=%d BANK=%s REG=%03x MASK=%08x EXPECTED=%08x OBSERVED=%08x\n"
  "PREVIOUS_ERROR_ATTEMPT=%u PHASE=%s OP=%s ERRNO=%d BANK=%s REG=%03x MASK=%08x EXPECTED=%08x OBSERVED=%08x\n"
  "AFE_TOP=%08x DAC0=%08x DAC1=%08x CONN1=%08x CONN2=%08x SRC2=%08x\n"
  "DL1_BASE=%08x DL1_CUR=%08x DL1_END=%08x SC_CLK_CON=%08x LARB3_MMU=%08x\n"
  "PCM_ROUTE_READY=%u RUNNING=%u AMP_ON=%u OUTPUT_AUDIBILITY=UNVERIFIED\n"
  "PCM_VARIANT=%u\n"
  "LAST_ACTIVE_VALID=%u ATTEMPT=%u MODE=%s PCM_VARIANT=%u AMP_ON=%u RATE_HZ=%u BUFFER_BYTES=%u\n"
  "LAST_ACTIVE_REGS AFE_TOP=%08x DAC0=%08x DAC1=%08x CONN0=%08x CONN1=%08x CONN2=%08x CONN3=%08x CONN4=%08x SRC2=%08x SRC2_GAIN=%08x SDM_CON=%08x SDM_GAIN=%08x TOP_CONTROL=%08x\n"
  "LAST_ACTIVE_DMA BASE=%08x CUR=%08x END=%08x SC_CLK_CON=%08x LARB3_MMU=%08x\n"
  "LAST_ACTIVE_TRANSPORT MEMORY=%s EVENT=%s IRQ_COUNT=%u IRQ_STATUS=%08x IRQ_FAILED=%u FRAME_BYTES=%u\n"
  "LAST_ACTIVE_PROGRESS POLLS=%u MOVING_POLLS=%u INVALID_CURSOR_POLLS=%u LATE_POLLS=%u CURSOR_GAP_XRUNS=%u XRUNS=%u OBSERVED_BYTES=%llu ELAPSED_NS=%llu MAX_POLL_NS=%llu\n"
  "LAST_ACTIVE_EVENTS TIMER_CALLS=%u IRQ_CALLS=%u WORK_CALLS=%u PERIOD_ELAPSED=%u JIFFIES_DELTA=%lu HZ=%u\n"
  "LAST_ACTIVE_DISPATCH TIMER_ARMS=%u TIMER_EXPIRES_NS=%llu WORK_QUEUED=%u WORK_CANCELLED=%u IRQ_BYTES=%llu TIMER_CALLS_TOTAL=%llu WORK_CALLS_TOTAL=%llu\n"
  "PCM_CALLBACKS TIMER_REARMS=%u TIMER_IDLE=%u TIMER_MAX_LATE_NS=%llu IRQ_PERIODS=%u POLL_PERIODS=%u\n"
  "WORK_CONTROL SYSTEM_QUEUED=%u SYSTEM_CALLS=%u UNBOUND_QUEUED=%u UNBOUND_CALLS=%u\n"
  "SYSRAM_COPY CALLS=%u REJECTED=%u POS=%u BYTES=%u RING_BYTES=%u RUNTIME_BYTES=%u PRESTART_BYTES=%u\n"
  "SYSRAM_COPY_CHECK REASON=%s CHANNEL=%d OWNER=%u PREPARED=%u CLOCKS=%u FAULT=%u\n"
  "LAST_ACTIVE_RATE EXPECTED_BPS=%u CURSOR_BPS=%llu MEASURED_NS=%llu\n"
  "BEFORE_START DAC0=%08x CUR=%08x IRQ_CON=%08x\n"
  "AFTER_STOP VALID=%u DAC0=%08x CUR=%08x IRQ_CON=%08x\n",
  attempt, phase ? phase : "probe", READ_ONCE(a->fault),
  f.attempt, f.phase ? f.phase : "none", f.operation ? f.operation : "none",
  -f.error, f.error ? audio_bank_name(f.bank) : "NONE", f.reg, f.mask, f.expected, f.observed,
  last.attempt, last.phase ? last.phase : "none", last.operation ? last.operation : "none",
  -last.error, last.error ? audio_bank_name(last.bank) : "NONE", last.reg, last.mask, last.expected, last.observed,
  old.attempt, old.phase ? old.phase : "none", old.operation ? old.operation : "none",
  -old.error, old.error ? audio_bank_name(old.bank) : "NONE", old.reg, old.mask, old.expected, old.observed,
  readl(a->afe + TOP), readl(a->afe + DAC0), readl(a->afe + DAC1),
  readl(a->afe + 0x024), readl(a->afe + 0x028), readl(a->afe + 0x108),
  readl(a->afe + DL1_BASE), readl(a->afe + DL1_CUR), readl(a->afe + DL1_END),
  readl(a->sc_clk), readl(a->larb), pcm_route_ready(), !!READ_ONCE(a->running_stream), READ_ONCE(a->amp_on),
  READ_ONCE(a->pcm_variant),
  v.mode != AUDIO_ACTIVE_NONE, v.attempt, audio_active_name(v.mode), v.variant,
  v.amp_on, v.mode == AUDIO_ACTIVE_PCM ? PD10_AUDIO_RATE : 0, v.buffer_bytes,
  v.top, v.dac0, v.dac1, v.conn0, v.conn1, v.conn2, v.conn3, v.conn4,
  v.src2, v.src2_gain, v.sdm_con, v.sdm_gain, v.top_control,
  v.base, v.cur, v.end, v.sc_clk, v.larb,
  v.mode != AUDIO_ACTIVE_PCM ? "NONE" : audio_sram_variant(v.variant) ? "SYSRAM" : "DRAM",
  v.mode != AUDIO_ACTIVE_PCM ? "NONE" : audio_irq_variant(v.variant) ? "IRQ1" : "POLL",
  v.irq_count, v.irq_status, v.irq_failed, v.mode == AUDIO_ACTIVE_PCM ? 4U : 0U,
  v.polls, v.moving_polls, v.invalid_polls, v.late_polls, v.cursor_gaps, v.xruns,
  (unsigned long long)v.observed_bytes,
  (unsigned long long)(v.last_ns - v.first_ns),
  (unsigned long long)v.max_poll_ns,
  v.timer_calls, v.irq_calls, v.work_calls, v.period_elapsed,
  v.last_jiffies - v.first_jiffies, HZ,
  v.timer_arms, (unsigned long long)v.timer_deadline_ns, v.work_queued, v.work_cancelled,
  (unsigned long long)v.irq_bytes, (unsigned long long)timer_calls_total,
  (unsigned long long)work_calls_total,
  v.timer_rearms, v.timer_idle, (unsigned long long)v.timer_max_late_ns,
  v.irq_periods, v.poll_periods,
  control_queued, control_calls, control_unbound_queued, control_unbound_calls,
  v.copy_calls, v.copy_rejected, v.copy_pos, v.copy_bytes, v.copy_ring_bytes,
  v.copy_runtime_bytes, v.copy_prestart_bytes,
  v.copy_error ? v.copy_error : "none", v.copy_channel, v.copy_owner,
  v.copy_prepared, v.copy_clocks, v.copy_fault, expected_bps,
  v.measured_ns ? (unsigned long long)mul_u64_u64_div_u64(v.observed_bytes, NSEC_PER_SEC, v.measured_ns) : 0ULL,
  (unsigned long long)v.measured_ns,
  v.before_dac0, v.before_cur, v.before_irq,
  v.stopped, v.after_dac0, v.after_cur, v.after_irq);
}
static DEVICE_ATTR_RO(audio_diagnostics);
static struct attribute *audio_attrs[] = { &dev_attr_audio_diagnostics.attr, NULL };
static const struct attribute_group audio_group = { .attrs = audio_attrs };
static int pmic_read(struct audio *a, u8 reg, u8 *val)
{
 struct i2c_msg m[2] = {
  { .addr = 0x61, .len = 1, .buf = &reg },
  { .addr = 0x61, .flags = I2C_M_RD, .len = 1, .buf = val },
 };
 int rc = i2c_transfer(a->i2c, m, 2);
 if (rc == 2) return 0;
 return audio_error(a, "pmic-read", rc < 0 ? rc : -EIO,
                    BANK_PMIC, reg, 0xff, 2, rc < 0 ? 0 : rc);
}
static int pmic_update(struct audio *a, u8 reg, u8 mask, u8 value)
{
 u8 old, next, buf[2], check;
 int rc;
 struct i2c_msg m = { .addr = 0x61, .len = 2, .buf = buf };
 if (!mask || (mask & ~pd10_spk_mask(reg)) || (value & ~mask))
  return -EINVAL;
 rc = pmic_read(a, reg, &old);
 if (rc) return rc;
 next = (old & ~mask) | value;
 if (next == old) return 0;
 buf[0] = reg; buf[1] = next;
 rc = i2c_transfer(a->i2c, &m, 1);
 if (rc != 1)
  return audio_error(a, "pmic-write", rc < 0 ? rc : -EIO,
                     BANK_PMIC, reg, mask, next, rc < 0 ? 0 : rc);
 rc = pmic_read(a, reg, &check);
 if (rc) return rc;
 if ((check & mask) != (next & mask))
  return audio_error(a, "pmic-readback", -EIO, BANK_PMIC, reg, mask, next, check);
 return 0;
}
/* Caller holds amp_lock. Even if one channel fails, disable the other. */
static int amp_off_locked(struct audio *a)
{
 int l = pmic_update(a, 0x46, 1, 0);
 int r = pmic_update(a, 0x4c, 1, 0);
 int rc;
 if (l || r) {
  WRITE_ONCE(a->fault, true);
  dev_err(a->dev, "speaker shutdown unconfirmed (%d,%d)\n", l, r);
  return -EIO;
 }
 WRITE_ONCE(a->amp_on, false);
 /* Gate the speaker clock only after both enable bits read back as zero. */
 rc = pmic_update(a, 0x15, 2, 2);
 if (rc) WRITE_ONCE(a->fault, true);
 return rc;
}
static int amp_off(struct audio *a)
{
 int rc;
 mutex_lock(&a->amp_lock);
 rc = amp_off_locked(a);
 mutex_unlock(&a->amp_lock);
 return rc;
}
static void amp_stop_work(struct work_struct *work)
{
 struct audio *a = container_of(work, struct audio, amp_stop_work);
 unsigned long flags;
 audio_phase(a, "deferred-amplifier-stop");
 spin_lock_irqsave(&a->diag_lock, flags);
 a->work_calls_total++;
 a->active.work_calls++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
 amp_off(a);
}
static void queue_amp_stop(struct audio *a)
{
 unsigned long flags;

 spin_lock_irqsave(&a->diag_lock, flags);
 if (schedule_work(&a->amp_stop_work))
  a->active.work_queued++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void cancel_amp_stop(struct audio *a)
{
 unsigned long flags;

 if (!cancel_work_sync(&a->amp_stop_work)) return;
 spin_lock_irqsave(&a->diag_lock, flags);
 a->active.work_cancelled++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void control_work(struct work_struct *work)
{
 struct audio *a = container_of(work, struct audio, control_work);
 unsigned long flags;

 spin_lock_irqsave(&a->diag_lock, flags);
 a->control_calls++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void control_unbound_work(struct work_struct *work)
{
 struct audio *a = container_of(work, struct audio, control_unbound_work);
 unsigned long flags;

 spin_lock_irqsave(&a->diag_lock, flags);
 a->control_unbound_calls++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void queue_control_work(struct audio *a)
{
 unsigned long flags;

 spin_lock_irqsave(&a->diag_lock, flags);
 if (schedule_work(&a->control_work)) a->control_queued++;
 if (queue_work(system_unbound_wq, &a->control_unbound_work))
  a->control_unbound_queued++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
/* Fixed 5 ms hrtimer fallback period, independent of CONFIG_HZ. */
#define PD10_POLL_NS (5U * NSEC_PER_MSEC)
static void arm_pcm_timer(struct audio *a)
{
 ktime_t expires = ktime_add_ns(ktime_get(), PD10_POLL_NS);

 spin_lock(&a->diag_lock);
 a->active.timer_arms++;
 a->active.timer_deadline_ns = ktime_to_ns(expires);
 spin_unlock(&a->diag_lock);
 hrtimer_start(&a->poll, expires, HRTIMER_MODE_ABS);
}
struct speaker_volume_step {
 u8 spk_vol;
 u8 sdm_gain;
 bool mute;
};
/* 8 steps above 0 (12.5% per step, ~3 dB per active step) using only documented
 * MT6575 AFE (SRC2 0=mute/0xffff=0 dB, SDM 0x10=-6 dB/0x1e=0 dB) and MT6329
 * Class-D codes (0..5 within allowlist mask 0x07; 7/8 matches stock PD10 4,4). */
static const struct speaker_volume_step speaker_volume_table[MAX_SPEAKER_GAIN + 1] = {
 { 0, 0x10, true },  /* 0/8: mute */
 { 0, 0x10, false }, /* 1/8: -18 dB */
 { 1, 0x10, false }, /* 2/8: -15 dB */
 { 2, 0x10, false }, /* 3/8: -12 dB (former 4/4 with v/=4) */
 { 3, 0x10, false }, /* 4/8:  -9 dB (50% scale) */
 { 4, 0x10, false }, /* 5/8:  -6 dB */
 { 3, 0x1e, false }, /* 6/8:  -3 dB */
 { 4, 0x1e, false }, /* 7/8:   0 dB (stock PD10 ceiling) */
 { 5, 0x1e, false }, /* 8/8:  +3 dB headroom */
};
static int amp_on_level_locked(struct audio *a, unsigned int gain)
{
 int rc;
 if (gain > MAX_HW_SPEAKER_GAIN) return -EINVAL;
 rc = amp_off_locked(a);
 if (rc) {
  amp_off_locked(a);
  goto out;
 }
 /* GPL Speaker_Init / hwSPKClassDInit: class D, trim disabled, voice
  * bypass=1, receiver path=0. Gain4 is the original stock ceiling. */
 if ((rc = pmic_update(a, 0x46, 0x14, 0)) ||
     (rc = pmic_update(a, 0x4c, 0x14, 0)) ||
     (rc = pmic_update(a, 0x47, 7, gain)) ||
     (rc = pmic_update(a, 0x4d, 7, gain)) ||
     (rc = pmic_update(a, 0x55, 0x0c, 4)) ||
     (rc = pmic_update(a, 0x4b, 0x40, 0)) ||
     (rc = pmic_update(a, 0x51, 0x40, 0)) ||
     (rc = pmic_update(a, 0x15, 2, 0)) ||
     (rc = pmic_update(a, 0x46, 1, 1)) ||
     (rc = pmic_update(a, 0x4c, 1, 1))) {
  amp_off_locked(a);
  goto out;
 }
 WRITE_ONCE(a->amp_on, true);
 msleep(55);
out:
 return rc;
}
/* Live MT6329 Class-D speaker gain update without shutting off the amplifier
 * or sleeping 55 ms (prevents audible playback cutout on Vol+/Vol-). */
static int amp_set_gain_live_locked(struct audio *a, unsigned int gain)
{
 int rc;
 if (gain > MAX_HW_SPEAKER_GAIN) return -EINVAL;
 if ((rc = pmic_update(a, 0x47, 7, gain)) ||
     (rc = pmic_update(a, 0x4d, 7, gain)))
  return rc;
 return 0;
}
static int amp_on_level(struct audio *a, unsigned int gain)
{
 int rc;
 mutex_lock(&a->amp_lock);
 rc = amp_on_level_locked(a, gain);
 mutex_unlock(&a->amp_lock);
 return rc;
}
static int amp_on(struct audio *a)
{
 return amp_on_level(a, speaker_volume_table[a->speaker_gain].spk_vol);
}
static int apply_digital_volume(struct audio *a, unsigned int level)
{
 const struct speaker_volume_step *s;
 struct pd10_audio_step steps[2];
 size_t i;
 if (level > MAX_SPEAKER_GAIN) return -EINVAL;
 s = &speaker_volume_table[level];
 steps[0] = (struct pd10_audio_step){ 0x168, PD10_AUDIO_BANK_AFE, 0x0000003f, s->sdm_gain, 0 };
 steps[1] = (struct pd10_audio_step){ 0x10c, PD10_AUDIO_BANK_AFE, 0xffff0000, s->mute ? 0U : 0xffff0000U, 0 };
 for (i = 0; i < ARRAY_SIZE(steps); i++) {
  u32 old = readl(a->afe + steps[i].offset);
  u32 next = (old & ~steps[i].mask) | steps[i].value;
  u32 observed;
  if (next == old) continue;
  writel(next, a->afe + steps[i].offset);
  observed = readl(a->afe + steps[i].offset);
  if ((observed & steps[i].mask) != steps[i].value)
   return audio_error(a, "volume-readback", -EIO, BANK_AFE,
                      steps[i].offset, steps[i].mask, steps[i].value, observed);
 }
 return 0;
}
static void __iomem *step_address(struct audio *a,
                                 const struct pd10_audio_step *step)
{
 if ((step->offset & 3) || step->offset >= 0x1000 || !step->mask ||
     (step->value & ~step->mask)) return NULL;
 switch (step->bank) {
 case PD10_AUDIO_BANK_AFE: return a->afe + step->offset;
 case PD10_AUDIO_BANK_ABB: return a->abb + step->offset;
 default: return NULL;
 }
}
/* Save BEFORE every write, including a failed readback. Repeated writes to
 * AUDIO_CON9 remain distinct; reversing the journal recovers its initial
 * value rather than the intermediate power-up stage. */
static int apply_step(struct audio *a, const struct pd10_audio_step *step,
                      bool save)
{
 void __iomem *addr = step_address(a, step);
 u32 old, next, observed;
 if (!addr || step->delay_us > 50000) return -EINVAL;
 if (save && a->undo_count == MAX_PROFILE_STEPS) return -E2BIG;
 old = readl(addr);
 if (save) {
  a->undo[a->undo_count] = *step;
  a->undo[a->undo_count].value = old & step->mask;
  a->undo[a->undo_count++].delay_us = 0;
 }
 next = (old & ~step->mask) | step->value;
 writel(next, addr);
 if (step->delay_us > 10)
  usleep_range(step->delay_us, step->delay_us + 100);
 else if (step->delay_us)
  udelay(step->delay_us);
 /* A profile's documented settle time applies before judging its readback.
  * Source steps currently have no delay; do not invent extra timing. */
 observed = readl(addr);
 if ((observed & step->mask) != step->value)
  return audio_error(a, save ? "profile-readback" : "restore-readback",
                     -EIO, step->bank, step->offset, step->mask,
                     step->value, observed);
 return 0;
}
static int apply_steps(struct audio *a, const struct pd10_audio_step *steps,
                       size_t count)
{
 size_t i;
 int rc;
 for (i = 0; i < count; i++) {
  rc = apply_step(a, &steps[i], true);
  if (rc) return rc;
 }
 return 0;
}
#if !PD10_AUDIO_PROFILE_SOURCE
static int apply_capture(struct audio *a, const struct pd10_reg *regs,
                         size_t count, enum pd10_audio_bank bank)
{
 size_t i;
 int rc;
 for (i = 0; i < count; i++) {
  struct pd10_audio_step step = {
   .offset = regs[i].offset, .bank = bank,
   .mask = regs[i].mask, .value = regs[i].value,
  };
  rc = apply_step(a, &step, true);
  if (rc) return rc;
 }
 return 0;
}
#endif
static void restore_profile(struct audio *a)
{
 while (a->undo_count) {
  const struct pd10_audio_step *step = &a->undo[--a->undo_count];
  if (apply_step(a, step, false)) WRITE_ONCE(a->fault, true);
 }
 a->profile_on = false;
}
static void dac0_set_engine(struct audio *a, u32 enable)
{
 /* Match stock Afe_Set_Reg masked RMW and keep unrelated fields. */
 writel((readl(a->afe + DAC0) & ~DL1_ENABLE) | (enable & DL1_ENABLE),
        a->afe + DAC0);
}
static int dac0_enable_afe(struct audio *a)
{
 u32 observed;
 dac0_set_engine(a, BIT(0));
 observed = readl(a->afe + DAC0);
 if ((observed & DL1_ENABLE) != BIT(0))
  return audio_error(a, "afe-enable-readback", -EIO, BANK_AFE,
                     DAC0, DL1_ENABLE, BIT(0), observed);
 return 0;
}
#include "pd10-audio-transport.h"
static void stop_locked(struct audio *a)
{
 unsigned long flags;
 /* Take the final powered snapshot before STOP/rollback clears the route.
  * Repeated STOP and idle status reads must not replace it with idle state. */
 if (a->running_stream) audio_active_refresh(a);
 if (a->irq_configured) {
  writel(readl(a->afe + IRQ_CON) & ~IRQ1_ON, a->afe + IRQ_CON);
  readl(a->afe + IRQ_CON);
  if (a->irq_line_enabled) {
   a->irq_line_enabled = false;
   disable_irq_nosync(a->irq);
  }
  writel(IRQ1_ON, a->afe + IRQ_CLEAR);
 }
 dac0_set_engine(a, 0);
 readl(a->afe + DAC0);
 if (a->running_stream) {
  spin_lock_irqsave(&a->diag_lock, flags);
  a->active.after_dac0 = readl(a->afe + DAC0);
  a->active.after_cur = readl(a->afe + DL1_CUR);
  a->active.after_irq = readl(a->afe + IRQ_CON);
  a->active.stopped = true;
  spin_unlock_irqrestore(&a->diag_lock, flags);
 }
 a->running_stream = NULL;
 hrtimer_try_to_cancel(&a->poll);
}
static int verify_stop(struct audio *a)
{
 u32 cur = readl(a->afe + DL1_CUR);
 u32 next, dac;
 msleep(25);
 dac = readl(a->afe + DAC0); next = readl(a->afe + DL1_CUR);
 if (a->irq_configured && (readl(a->afe + IRQ_CON) & IRQ1_ON)) {
  WRITE_ONCE(a->fault, true);
  return audio_error(a, "irq-stop-verification", -EIO, BANK_AFE,
                     IRQ_CON, IRQ1_ON, 0, readl(a->afe + IRQ_CON));
 }
 if ((dac & DL1_ENABLE) || cur != next) {
  WRITE_ONCE(a->fault, true);
  dev_err(a->dev, "DL1 stop not confirmed: DMA quarantined\n");
  return audio_error(a, "stop-verification", -EIO, BANK_AFE,
                     dac & DL1_ENABLE ? DAC0 : DL1_CUR,
                     dac & DL1_ENABLE ? DL1_ENABLE : ~0U,
                     dac & DL1_ENABLE ? 0 : cur,
                     dac & DL1_ENABLE ? dac : next);
 }
 return 0;
}
/* Called with path_lock held. The stop worker takes only amp_lock. */
static void close_path(struct audio *a)
{
 unsigned long flags;
 size_t i, j;
 audio_phase(a, "stop-dma");
 spin_lock_irqsave(&a->lock, flags);
 a->prepared_stream = NULL;
 a->sram_ready_bytes = 0;
 stop_locked(a);
 spin_unlock_irqrestore(&a->lock, flags);
 audio_irq_disarm(a);
 hrtimer_cancel(&a->poll);
 cancel_amp_stop(a);
 audio_phase(a, "stop-amplifier");
 if (amp_off(a)) WRITE_ONCE(a->fault, true);
 if (a->tone_on) {
  u32 observed;
  audio_phase(a, "stop-generator");
  writel(readl(a->afe + TOP_CONTROL) & ~TONE_ENABLE,
         a->afe + TOP_CONTROL);
  observed = readl(a->afe + TOP_CONTROL);
  if (observed & TONE_ENABLE) {
   audio_error(a, "tone-stop-readback", -EIO, BANK_AFE,
               TOP_CONTROL, TONE_ENABLE, 0, observed);
   WRITE_ONCE(a->fault, true);
  } else a->tone_on = false;
 }
 audio_phase(a, "verify-dma-stop");
 if (verify_stop(a)) return; /* Keep buffer, addresses and mappings. */
 audio_irq_restore(a);
 audio_phase(a, "restore-profile");
 if (a->source_path && a->profile_on) {
  /* PCM and the internal tone own different subsets of the source
   * registers. Quiesce only fields saved by this particular operation;
   * the reverse journal below can then restore every changed field. */
  for (i = 0; i < ARRAY_SIZE(pd10_source_poweroff); i++) {
   struct pd10_audio_step off = pd10_source_poweroff[i];
   u32 saved_mask = 0;
   for (j = 0; j < a->undo_count; j++)
    if (a->undo[j].bank == off.bank && a->undo[j].offset == off.offset)
     saved_mask |= a->undo[j].mask;
   off.mask &= saved_mask;
   off.value &= off.mask;
   if (off.mask && apply_step(a, &off, false))
    WRITE_ONCE(a->fault, true);
  }
 }
 restore_profile(a);
 if (a->saved) {
  writel(a->saved_base, a->afe + DL1_BASE);
  writel(a->saved_end, a->afe + DL1_END);
  writel(a->saved_dac1, a->afe + DAC1);
  readl(a->afe + DAC1);
  a->saved = false;
 }
 audio_sram_release(a);
 a->source_path = false;
 /* Keep the shared ABB source enabled: modem/RTC may share this clock. */
 audio_phase(a, READ_ONCE(a->fault) ? "fault-latched" : "idle");
}
static int begin_path(struct audio *a)
{
 u32 v, observed;
 int rc;
 if (READ_ONCE(a->fault)) return -EIO;
 observed = readl(a->larb);
 if (observed & BIT(2))
  return audio_error(a, "translated-audio-dma", -EIO,
                     BANK_LARB, 0x200, BIT(2), 0, observed);
 if ((readl(a->afe + DAC0) & DAC0_BUSY_MASK) || (readl(a->afe + IRQ_CON) & 0xf))
  return -EBUSY;
 audio_phase(a, "initial-amplifier-mute");
 rc = amp_off(a);
 if (rc) return rc;
 a->saved_top = readl(a->afe + TOP);
 a->saved_sc_clk = readl(a->sc_clk);
 a->saved_base = readl(a->afe + DL1_BASE);
 a->saved_end = readl(a->afe + DL1_END);
 a->saved_dac1 = readl(a->afe + DAC1);
 a->saved = true;
 /* GPL AudDrv_ANA_Clk_On -> sc_request_mdbus_clk(AUDIO): bit25 of
  * SC_CLK_CON at SLEEP_BASE+0x300. This is a bus-clock request, not
  * AP_PLL_CON0 and not a PLL frequency change. */
 audio_phase(a, "request-abb-bus-clock");
 v = a->saved_sc_clk | SC_CLKREQ2MD;
 writel(v, a->sc_clk);
 readl(a->sc_clk); /* Flush the write before the existing settle interval. */
 usleep_range(1000, 2000);
 observed = readl(a->sc_clk);
 if (!(observed & SC_CLKREQ2MD))
  return audio_error(a, "clock-request-readback", -EIO,
                     BANK_SC, 0x300, SC_CLKREQ2MD, SC_CLKREQ2MD, observed);
 audio_phase(a, "enable-afe-clock");
 writel(a->saved_top & ~(BIT(2) | BIT(16)), a->afe + TOP);
 observed = readl(a->afe + TOP);
 if (observed & (BIT(2) | BIT(16)))
  return audio_error(a, "afe-clock-readback", -EIO,
                     BANK_AFE, TOP, BIT(2) | BIT(16), 0, observed);
 observed = readl(a->sc_clk);
 if (!(observed & SC_CLKREQ2MD))
  return audio_error(a, "clock-request-lost", -EIO,
                     BANK_SC, 0x300, SC_CLKREQ2MD, SC_CLKREQ2MD, observed);
 return 0;
}
/* CUR is sampled separately from the IRQ1 period counter. The interval
 * between usable CUR samples must be shorter than a full ring. */
static bool sample_pcm_cursor_locked(struct audio *a, u64 now, u32 cur,
                                     bool polling, const char **reason)
{
 dma_addr_t ring = audio_ring_addr(a);
 u64 interval = now - a->last_poll_ns;
 u64 ring_ns = div_u64((u64)a->bytes * NSEC_PER_SEC, PD10_AUDIO_RATE * 4U);
 u32 pos, delta = 0;
 bool invalid = cur < ring || cur - ring >= a->bytes;
 bool late = interval >= ring_ns, gap = false, elapsed = false;

 a->last_poll_ns = now;
 if (!invalid) {
  pos = (cur - ring) & ~3U;
  gap = !late && now - a->last_cursor_ns >= ring_ns;
  if (!late && !gap) delta = (pos + a->bytes - a->last_observed) % a->bytes;
  a->last_observed = pos;
  a->last_cursor_ns = now;
 }
 if (polling) {
  if (late || gap) {
   *reason = gap ? "cursor-gap-xrun" : "late-poll-xrun";
  } else {
   if (delta) a->last_move_ns = now;
   if (!invalid) a->last = a->last_observed;
   a->carry += delta;
   if (now - a->last_move_ns >= ring_ns) *reason = "cursor-stall-xrun";
   else if (a->carry >= a->period_bytes) {
    a->carry %= a->period_bytes;
    elapsed = true;
   }
  }
 }
 audio_active_poll(a, now, interval, cur, delta, invalid, late, gap,
                   polling && *reason, !polling);
 return elapsed;
}
static void pcm_irq_progress_locked(struct audio *a)
{
 u64 now = ktime_get_ns();
 const char *reason = NULL;

 a->last_irq_ns = now;
 a->irq_count++;
 a->last += a->period_bytes;
 if (a->last >= a->bytes) a->last -= a->bytes;
 sample_pcm_cursor_locked(a, now, readl(a->afe + DL1_CUR), false, &reason);
}
static void pcm_notify(struct audio *a, struct snd_pcm_substream *s)
{
 unsigned long flags;

 /* IRQ and timer callbacks are drained before the stream may be freed.
  * ALSA takes its stream lock and may reenter pointer() or trigger(STOP).
  * Its running-state check discards a notification racing with STOP. */
 snd_pcm_period_elapsed(s);
 spin_lock_irqsave(&a->diag_lock, flags);
 a->active.period_elapsed++;
 spin_unlock_irqrestore(&a->diag_lock, flags);
}
static void pcm_xrun(struct audio *a, struct snd_pcm_substream *s,
                     const char *reason, dma_addr_t ring, u32 cur)
{
 audio_phase(a, "pcm-dma-progress");
 audio_error(a, reason, -EPIPE, BANK_AFE, DL1_CUR, ~0U,
             lower_32_bits(ring), cur);
 snd_pcm_stop_xrun(s);
 dev_err(a->dev, "DL1 audio transport stalled or lost progress\n");
}
static enum hrtimer_restart poll_pcm(struct hrtimer *timer)
{
 struct audio *a = container_of(timer, struct audio, poll);
 struct snd_pcm_substream *s;
 unsigned long flags;
 const char *reason = NULL;
 u64 now;
 u32 cur;
 dma_addr_t ring;
 bool elapsed = false;

 spin_lock_irqsave(&a->lock, flags);
 s = a->running_stream;
 now = ktime_get_ns();
 spin_lock(&a->diag_lock);
 a->timer_calls_total++;
 a->active.timer_calls++;
 if (!s) a->active.timer_idle++;
 if (s && now > a->active.timer_deadline_ns)
  a->active.timer_max_late_ns = max(a->active.timer_max_late_ns,
                                    now - a->active.timer_deadline_ns);
 spin_unlock(&a->diag_lock);
 if (!s) {
  spin_unlock_irqrestore(&a->lock, flags);
  return HRTIMER_NORESTART;
 }
 ring = audio_ring_addr(a);
 cur = readl(a->afe + DL1_CUR);
 if (audio_irq_variant(a->pcm_variant)) {
  u64 ring_ns = div_u64((u64)a->bytes * NSEC_PER_SEC, PD10_AUDIO_RATE * 4U);

  if (now - a->last_irq_ns >= ring_ns) {
   a->irq_failed = true;
   reason = "irq-watchdog-xrun";
   spin_lock(&a->diag_lock);
   a->active.xruns++;
   spin_unlock(&a->diag_lock);
  }
 } else {
  elapsed = sample_pcm_cursor_locked(a, now, cur, true, &reason);
 }
 if (reason) {
  stop_locked(a);
  queue_amp_stop(a);
 } else if (elapsed) {
  spin_lock(&a->diag_lock);
  a->active.poll_periods++;
  spin_unlock(&a->diag_lock);
 }
 spin_unlock_irqrestore(&a->lock, flags);
 if (reason) pcm_xrun(a, s, reason, ring, cur);
 else if (elapsed) pcm_notify(a, s);

 spin_lock_irqsave(&a->lock, flags);
 if (a->running_stream != s) {
  spin_unlock_irqrestore(&a->lock, flags);
  return HRTIMER_NORESTART;
 }
 hrtimer_forward_now(timer, ns_to_ktime(PD10_POLL_NS));
 spin_lock(&a->diag_lock);
 a->active.timer_arms++;
 a->active.timer_rearms++;
 a->active.timer_deadline_ns = ktime_to_ns(hrtimer_get_expires(timer));
 spin_unlock(&a->diag_lock);
 spin_unlock_irqrestore(&a->lock, flags);
 return HRTIMER_RESTART;
}
static int pcm_open(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 int rc = 0;
 mutex_lock(&a->path_lock);
 if (!pcm_route_ready()) { rc = -EOPNOTSUPP; goto out; }
 if (READ_ONCE(a->fault)) {
  audio_phase(a, "pcm-open-fault-latched");
  rc = -EIO; goto out;
 }
 if (readl(a->larb) & BIT(2)) {
  audio_phase(a, "pcm-open");
  rc = audio_error(a, "translated-audio-dma", -EIO,
                   BANK_LARB, 0x200, BIT(2), 0, readl(a->larb));
  goto out;
 }
 if (a->stream || a->tone_on || (readl(a->afe + DAC0) & DAC0_BUSY_MASK) ||
     (readl(a->afe + IRQ_CON) & 0xf)) { rc = -EBUSY; goto out; }
 s->runtime->hw = hw;
 rc = snd_pcm_hw_constraint_step(s->runtime, 0,
                                 SNDRV_PCM_HW_PARAM_BUFFER_BYTES, 32);
 if (rc) goto out;
 rc = snd_pcm_hw_constraint_step(s->runtime, 0,
                                 SNDRV_PCM_HW_PARAM_PERIOD_BYTES, 32);
 if (rc) goto out;
 rc = snd_pcm_hw_constraint_integer(s->runtime, SNDRV_PCM_HW_PARAM_PERIODS);
 /* ALSA returns +1 when this constraint changes, 0 when unchanged, and
  * a negative errno on failure. Both nonnegative results are success.
  * Leaving stream NULL on +1 makes the core accept open(), then the
  * ownership check in prepare() rejects the same stream with EBADFD. */
 if (rc < 0) goto out;
 WRITE_ONCE(a->stream, s);
 rc = 0;
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static int pcm_hw_params(struct snd_pcm_substream *s, struct snd_pcm_hw_params *p)
{
 struct audio *a = snd_pcm_substream_chip(s);
 size_t n = params_buffer_bytes(p);
 if (READ_ONCE(a->fault)) return -EIO;
 if (!n || n > MAX_BYTES || (n & 31)) return -EINVAL;
 snd_pcm_set_runtime_buffer(s, &a->dmabuf);
 s->runtime->dma_bytes = n;
 return 0;
}
static int pcm_sync_stop(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 /* ALSA invokes this outside the stream spinlock before prepare/hw_free. */
 audio_irq_disarm(a);
 hrtimer_cancel(&a->poll);
 cancel_amp_stop(a);
 audio_phase(a, "pcm-sync-stop-amplifier");
 return amp_off(a);
}
static int pcm_hw_free(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 mutex_lock(&a->path_lock);
 if (a->saved || a->undo_count) close_path(a);
 snd_pcm_set_runtime_buffer(s, NULL);
 mutex_unlock(&a->path_lock);
 return READ_ONCE(a->fault) ? -EIO : 0;
}
static int pcm_close(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 mutex_lock(&a->path_lock);
 if (a->saved || a->undo_count) close_path(a);
 WRITE_ONCE(a->stream, NULL);
 mutex_unlock(&a->path_lock);
 return 0;
}
static int pcm_prepare(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 int rc;
 mutex_lock(&a->path_lock);
 if (a->stream != s) { rc = -EBADFD; goto out; }
 if (a->saved || a->undo_count) close_path(a);
 WRITE_ONCE(a->pcm_variant, (unsigned int)s->pcm->device);
 audio_attempt(a, "pcm-prepare");
 if (!pcm_route_ready()) { rc = -EOPNOTSUPP; goto out; }
 if (READ_ONCE(a->fault) || !s->runtime->dma_bytes ||
     s->runtime->dma_bytes > MAX_BYTES) { rc = -EIO; goto out; }
 a->period_bytes = frames_to_bytes(s->runtime, s->runtime->period_size);
 if (s->runtime->channels != 2 || s->runtime->rate != PD10_AUDIO_RATE ||
     frames_to_bytes(s->runtime, 1) != 4 || !a->period_bytes ||
     (a->period_bytes & 31) || a->period_bytes >= s->runtime->dma_bytes ||
     frames_to_bytes(s->runtime, s->runtime->buffer_size) != s->runtime->dma_bytes) {
  rc = -EINVAL; goto out;
 }
 queue_control_work(a);
 rc = begin_path(a);
 if (rc) goto fail;
#if PD10_AUDIO_PROFILE_SOURCE
#if PD10_AUDIO_SOURCE_PCM_READY
 a->source_path = true;
 audio_phase(a, "prepare-analog");
 rc = apply_steps(a, pd10_source_analog, ARRAY_SIZE(pd10_source_analog));
 if (!rc) {
  audio_phase(a, "prepare-pcm-route");
  rc = apply_steps(a, pd10_source_pcm, ARRAY_SIZE(pd10_source_pcm));
  if (!rc && (a->pcm_variant == PCM_DEFAULT_DEVICE || a->pcm_variant >= PCM_SRAM_DEVICE))
   rc = apply_steps(a, pd10_source_pcm_src2, ARRAY_SIZE(pd10_source_pcm_src2));
 }
#else
 rc = -EOPNOTSUPP;
#endif
#else
 audio_phase(a, "prepare-captured-analog");
 rc = apply_capture(a, pd10_abb_profile, ARRAY_SIZE(pd10_abb_profile),
                    PD10_AUDIO_BANK_ABB);
 if (!rc) {
  audio_phase(a, "prepare-captured-pcm-route");
  rc = apply_capture(a, pd10_afe_profile,
                     ARRAY_SIZE(pd10_afe_profile), PD10_AUDIO_BANK_AFE);
 }
#endif
 if (rc) goto fail;
 a->profile_on = true;
 a->bytes = s->runtime->dma_bytes;
 a->last = a->last_observed = a->carry = 0;
 memset(a->dma_area, 0, a->bytes);
 dma_wmb();
 if (audio_sram_variant(a->pcm_variant)) {
  rc = audio_sram_prepare(a);
  if (rc) goto fail;
 }
 audio_phase(a, "prepare-dma-buffer");
 writel(lower_32_bits(audio_ring_addr(a)), a->afe + DL1_BASE);
 writel(lower_32_bits(audio_ring_addr(a)) + a->bytes - 1, a->afe + DL1_END);
 if (readl(a->afe + DL1_BASE) != lower_32_bits(audio_ring_addr(a))) {
  rc = audio_error(a, "dma-base-readback", -EIO, BANK_AFE,
                   DL1_BASE, ~0U, lower_32_bits(audio_ring_addr(a)), readl(a->afe + DL1_BASE));
  goto fail;
 }
 if (readl(a->afe + DL1_END) != lower_32_bits(audio_ring_addr(a)) + a->bytes - 1) {
  rc = audio_error(a, "dma-end-readback", -EIO, BANK_AFE, DL1_END, ~0U,
                   lower_32_bits(audio_ring_addr(a)) + a->bytes - 1, readl(a->afe + DL1_END));
  goto fail;
 }
 /* Stabilize the AFE with DL1 still disabled and the amplifier muted.
  * GPL LouderSPKSound establishes AFE-only startup with a 150 us settle.
  * This ALSA adaptation leaves all DMA start ownership in trigger(). */
 audio_phase(a, "prepare-afe-enable");
 rc = dac0_enable_afe(a);
 if (rc) goto fail;
#if PD10_AUDIO_PROFILE_SOURCE && PD10_AUDIO_SOURCE_PCM_READY
 /* C: SRC2 after AFE enable, D: SRC2 after AFE + 200us settle.
  * DL1 remains disabled in both until the ALSA START trigger. */
 if (a->pcm_variant == PCM_SRC2_LATE_DEVICE ||
     a->pcm_variant == PCM_SRC2_SETTLED_DEVICE) {
  if (a->pcm_variant == PCM_SRC2_SETTLED_DEVICE) udelay(200);
  audio_phase(a, "prepare-src2-after-afe");
  rc = apply_steps(a, pd10_source_pcm_src2, ARRAY_SIZE(pd10_source_pcm_src2));
  if (rc) goto fail;
 }
#endif
 if (audio_irq_variant(a->pcm_variant)) {
  audio_phase(a, "prepare-irq1");
  rc = audio_irq_prepare(a, s);
  if (rc || READ_ONCE(a->irq_failed)) { if (!rc) rc = -EIO; goto fail; }
 }
 audio_phase(a, "prepare-speaker-volume");
 rc = apply_digital_volume(a, a->speaker_gain);
 if (rc) goto fail;
 udelay(150);
 audio_phase(a, "prepare-amplifier");
 rc = amp_on(a);
 if (rc) goto fail;
 spin_lock_irqsave(&a->lock, flags);
 a->prepared_stream = s;
 if (audio_sram_variant(a->pcm_variant)) {
  a->sram_ready_bytes = a->bytes;
  a->sram_generation++;
 }
 spin_unlock_irqrestore(&a->lock, flags);
 audio_phase(a, "pcm-prepared");
 goto out;
fail:
 if (a->saved || a->undo_count) close_path(a);
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static int pcm_trigger(struct snd_pcm_substream *s, int cmd)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 int rc = 0;
 spin_lock_irqsave(&a->lock, flags);
 switch (cmd) {
 case SNDRV_PCM_TRIGGER_START:
  audio_phase(a, "pcm-trigger-start");
  if (a->prepared_stream != s || READ_ONCE(a->fault) ||
      !a->profile_on || !READ_ONCE(a->amp_on)) {
   rc = -EIO; break;
  }
  if (audio_irq_variant(a->pcm_variant) &&
      (!a->irq_configured || !a->irq_line_enabled || a->irq_failed)) {
   rc = -EIO;
   stop_locked(a);
   queue_amp_stop(a);
   break;
  }
  a->last = a->last_observed = a->carry = 0;
  spin_lock(&a->diag_lock);
  a->active.before_dac0 = readl(a->afe + DAC0);
  a->active.before_cur = readl(a->afe + DL1_CUR);
  a->active.before_irq = readl(a->afe + IRQ_CON);
  spin_unlock(&a->diag_lock);
  dma_wmb();
  dac0_set_engine(a, DL1_ENABLE);
  readl(a->afe + DAC0);
  if ((readl(a->afe + DAC0) & DL1_ENABLE) != DL1_ENABLE) {
   rc = audio_error(a, "dl1-start-readback", -EIO, BANK_AFE,
                    DAC0, DL1_ENABLE, DL1_ENABLE, readl(a->afe + DAC0));
   stop_locked(a);
   queue_amp_stop(a);
   break;
  }
  if (a->irq_configured) {
   writel(readl(a->afe + IRQ_CON) | IRQ1_ON, a->afe + IRQ_CON);
   if (!(readl(a->afe + IRQ_CON) & IRQ1_ON)) {
    rc = audio_error(a, "irq-start-readback", -EIO, BANK_AFE,
                     IRQ_CON, IRQ1_ON, IRQ1_ON, readl(a->afe + IRQ_CON));
    stop_locked(a);
    queue_amp_stop(a);
    break;
   }
  }
  a->last_poll_ns = a->last_irq_ns = a->last_cursor_ns = a->last_move_ns = ktime_get_ns();
  a->running_stream = s;
  audio_phase(a, "pcm-running");
  audio_active_begin(a, AUDIO_ACTIVE_PCM);
  arm_pcm_timer(a);
  break;
 case SNDRV_PCM_TRIGGER_STOP:
 case SNDRV_PCM_TRIGGER_SUSPEND:
  stop_locked(a);
  queue_amp_stop(a);
  break;
 default: rc = -EINVAL;
 }
 spin_unlock_irqrestore(&a->lock, flags);
 return rc;
}
static snd_pcm_uframes_t pcm_pointer(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 u32 pos;

 if (READ_ONCE(a->fault)) return SNDRV_PCM_POS_XRUN;
 spin_lock_irqsave(&a->lock, flags);
 pos = a->last;
 spin_unlock_irqrestore(&a->lock, flags);
 return bytes_to_frames(s->runtime, pos);
}
static int pcm_ack(struct snd_pcm_substream *s)
{
 /* ALSA calls ack after copying playback data and advancing appl_ptr.
  * Coherent allocation removes cache maintenance, not write ordering. */
 dma_wmb();
 return 0;
}
static const struct snd_pcm_ops ops = {
 .open = pcm_open, .close = pcm_close, .hw_params = pcm_hw_params,
 .hw_free = pcm_hw_free, .prepare = pcm_prepare, .trigger = pcm_trigger,
 .sync_stop = pcm_sync_stop, .pointer = pcm_pointer, .ack = pcm_ack,
};
static const struct snd_pcm_ops sram_ops = {
 .open = pcm_open, .close = pcm_close, .hw_params = pcm_hw_params,
 .hw_free = pcm_hw_free, .prepare = pcm_prepare, .trigger = pcm_trigger,
 .sync_stop = pcm_sync_stop, .pointer = pcm_pointer,
 .copy_user = sram_copy_user, .copy_kernel = sram_copy_kernel,
 .fill_silence = sram_fill_silence,
};
#if PD10_AUDIO_PROFILE_SOURCE
static enum hrtimer_restart poll_cap(struct hrtimer *timer)
{
 struct audio *a = container_of(timer, struct audio, cap_poll);
 struct snd_pcm_substream *s;
 unsigned long flags;
 u32 cur, pos, delta;
 bool elapsed = false;

 spin_lock_irqsave(&a->lock, flags);
 s = a->cap_running;
 if (!s) {
  spin_unlock_irqrestore(&a->lock, flags);
  return HRTIMER_NORESTART;
 }
 cur = readl(a->afe + AWB_CUR);
 {
  static int cap_poll_cnt;
  cap_poll_cnt++;
  if (cap_poll_cnt == 1 || cap_poll_cnt == 5) {
   dev_info(a->dev, "CAP_CUR_DIAG n=%d awb_cur=%08x cap_dma=%08x top=%08x dac0=%08x dac1=%08x ul_src0=%08x\n",
            cap_poll_cnt, cur, (u32)a->cap_dma, readl(a->afe + TOP), readl(a->afe + DAC0), readl(a->afe + DAC1), readl(a->afe + 0x114));
  }
 }
 if (cur >= a->cap_dma && cur - a->cap_dma < a->cap_bytes) {
  pos = (cur - a->cap_dma) & ~3U;
  delta = (pos + a->cap_bytes - a->cap_last_observed) % a->cap_bytes;
  a->cap_last_observed = pos;
  a->cap_last = pos;
  a->cap_carry += delta;
  if (a->cap_carry >= a->cap_period_bytes) {
   a->cap_carry %= a->cap_period_bytes;
   elapsed = true;
  }
 } else if (a->sram) {
  const u32 vul_off = 0x2700U, vul_len = 0x180U;
  u32 sram_pos = vul_len;
  if (cur <= vul_len)
   sram_pos = (cur == vul_len) ? 0U : (cur & ~3U);
  else if (cur >= AUDIO_SRAM_PA + vul_off && cur < AUDIO_SRAM_PA + vul_off + vul_len)
   sram_pos = (cur - (AUDIO_SRAM_PA + vul_off)) & ~3U;
  else if (cur >= vul_off && cur < vul_off + vul_len)
   sram_pos = (cur - vul_off) & ~3U;
  if (sram_pos < vul_len) {
   delta = (sram_pos + vul_len - a->cap_last_observed) % vul_len;
   if (delta > 0 && a->cap_dma_area && a->cap_bytes >= 4U) {
    u32 src = a->cap_last_observed;
    u32 dst = a->cap_last;
    u32 left = delta;
    while (left >= 4U) {
     u32 w = readl(a->sram + vul_off + src);
     memcpy((u8 *)a->cap_dma_area + dst, &w, 4U);
     src = (src + 4U) % vul_len;
     dst = (dst + 4U) % a->cap_bytes;
     left -= 4U;
    }
    a->cap_last_observed = sram_pos;
    a->cap_last = dst;
    a->cap_carry += delta;
    if (a->cap_carry >= a->cap_period_bytes) {
     a->cap_carry %= a->cap_period_bytes;
     elapsed = true;
    }
   }
  }
 }
 spin_unlock_irqrestore(&a->lock, flags);
 if (elapsed) snd_pcm_period_elapsed(s);
 spin_lock_irqsave(&a->lock, flags);
 if (a->cap_running != s) {
  spin_unlock_irqrestore(&a->lock, flags);
  return HRTIMER_NORESTART;
 }
 hrtimer_forward_now(timer, ns_to_ktime(PD10_POLL_NS));
 spin_unlock_irqrestore(&a->lock, flags);
 return HRTIMER_RESTART;
}
static int cap_open(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 int rc = 0;
 mutex_lock(&a->path_lock);
 if (READ_ONCE(a->fault)) { rc = -EIO; goto out; }
 if (a->cap_stream) { rc = -EBUSY; goto out; }
 s->runtime->hw = cap_hw;
 rc = snd_pcm_hw_constraint_step(s->runtime, 0, SNDRV_PCM_HW_PARAM_BUFFER_BYTES, 32);
 if (!rc) rc = snd_pcm_hw_constraint_step(s->runtime, 0, SNDRV_PCM_HW_PARAM_PERIOD_BYTES, 32);
 if (!rc) rc = snd_pcm_hw_constraint_integer(s->runtime, SNDRV_PCM_HW_PARAM_PERIODS);
 if (rc < 0) goto out;
 WRITE_ONCE(a->cap_stream, s);
 rc = 0;
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static int cap_hw_params(struct snd_pcm_substream *s, struct snd_pcm_hw_params *p)
{
 struct audio *a = snd_pcm_substream_chip(s);
 size_t n = params_buffer_bytes(p);
 if (READ_ONCE(a->fault)) return -EIO;
 if (!n || n > MAX_BYTES || (n & 31)) return -EINVAL;
 snd_pcm_set_runtime_buffer(s, &a->cap_dmabuf);
 s->runtime->dma_bytes = n;
 return 0;
}
static int cap_hw_free(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 mutex_lock(&a->path_lock);
 if (a->cap_profile_on) {
  apply_steps(a, pd10_source_capture_poweroff, ARRAY_SIZE(pd10_source_capture_poweroff));
  a->cap_profile_on = false;
 }
 a->cap_prepared = NULL;
 snd_pcm_set_runtime_buffer(s, NULL);
 mutex_unlock(&a->path_lock);
 return 0;
}
static int cap_close(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 mutex_lock(&a->path_lock);
 a->cap_prepared = NULL;
 WRITE_ONCE(a->cap_stream, NULL);
 mutex_unlock(&a->path_lock);
 return 0;
}
static int cap_prepare(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 int rc = 0;
 mutex_lock(&a->path_lock);
 if (a->cap_stream != s) { rc = -EBADFD; goto out; }
 if (READ_ONCE(a->fault) || !s->runtime->dma_bytes || s->runtime->dma_bytes > MAX_BYTES) {
  rc = -EIO; goto out;
 }
 a->cap_period_bytes = frames_to_bytes(s->runtime, s->runtime->period_size);
 if (s->runtime->channels != 2 || s->runtime->rate != 16000 ||
     !a->cap_period_bytes || (a->cap_period_bytes & 31) ||
     a->cap_period_bytes >= s->runtime->dma_bytes) {
  rc = -EINVAL; goto out;
 }
 writel(readl(a->sc_clk) | SC_CLKREQ2MD, a->sc_clk);
 readl(a->sc_clk);
 usleep_range(1000, 2000);
 if (!(readl(a->sc_clk) & SC_CLKREQ2MD)) {
  rc = audio_error(a, "cap-clock-request-readback", -EIO,
                   BANK_SC, 0x300, SC_CLKREQ2MD, SC_CLKREQ2MD, readl(a->sc_clk));
  goto out;
 }
 writel(readl(a->afe + TOP) & ~0x0001007cU, a->afe + TOP);
 if (readl(a->afe + TOP) & (BIT(2) | BIT(16))) {
  rc = audio_error(a, "cap-afe-clock-readback", -EIO,
                   BANK_AFE, TOP, BIT(2) | BIT(16), 0, readl(a->afe + TOP));
  goto out;
 }
 rc = apply_steps(a, pd10_source_capture_analog, ARRAY_SIZE(pd10_source_capture_analog));
 if (!rc) rc = apply_steps(a, pd10_source_capture_ul, ARRAY_SIZE(pd10_source_capture_ul));
 if (rc) goto out;
 a->cap_profile_on = true;
 a->cap_bytes = s->runtime->dma_bytes;
 a->cap_last = a->cap_last_observed = a->cap_carry = 0;
 memset(a->cap_dma_area, 0, a->cap_bytes);
 dma_wmb();
 writel(lower_32_bits(a->cap_dma), a->afe + AWB_BASE);
 writel(lower_32_bits(a->cap_dma) + a->cap_bytes - 1, a->afe + AWB_END);
 rc = dac0_enable_afe(a);
 if (rc) goto out;
 spin_lock_irqsave(&a->lock, flags);
 a->cap_prepared = s;
 spin_unlock_irqrestore(&a->lock, flags);
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static int cap_trigger(struct snd_pcm_substream *s, int cmd)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 int rc = 0;
 spin_lock_irqsave(&a->lock, flags);
 switch (cmd) {
 case SNDRV_PCM_TRIGGER_START:
  if (a->cap_prepared != s || READ_ONCE(a->fault)) { rc = -EIO; break; }
  a->cap_last = a->cap_last_observed = a->cap_carry = 0;
  writel(readl(a->afe + DAC0) | AWB_ENABLE | BIT(0), a->afe + DAC0);
  readl(a->afe + DAC0);
  a->cap_running = s;
  hrtimer_start(&a->cap_poll, ns_to_ktime(PD10_POLL_NS), HRTIMER_MODE_REL);
  break;
 case SNDRV_PCM_TRIGGER_STOP:
 case SNDRV_PCM_TRIGGER_SUSPEND:
  writel(readl(a->afe + DAC0) & ~AWB_ENABLE, a->afe + DAC0);
  readl(a->afe + DAC0);
  a->cap_running = NULL;
  hrtimer_try_to_cancel(&a->cap_poll);
  break;
 default:
  rc = -EINVAL;
 }
 spin_unlock_irqrestore(&a->lock, flags);
 return rc;
}
static snd_pcm_uframes_t cap_pointer(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 unsigned long flags;
 u32 pos;
 spin_lock_irqsave(&a->lock, flags);
 pos = a->cap_last;
 spin_unlock_irqrestore(&a->lock, flags);
 return bytes_to_frames(s->runtime, pos);
}
static int cap_sync_stop(struct snd_pcm_substream *s)
{
 struct audio *a = snd_pcm_substream_chip(s);
 hrtimer_cancel(&a->cap_poll);
 return 0;
}
static const struct snd_pcm_ops cap_ops = {
 .open = cap_open, .close = cap_close, .hw_params = cap_hw_params,
 .hw_free = cap_hw_free, .prepare = cap_prepare, .trigger = cap_trigger,
 .sync_stop = cap_sync_stop, .pointer = cap_pointer,
};
#endif
static int volume_info(struct snd_kcontrol *k, struct snd_ctl_elem_info *i)
{
 i->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
 i->count = 1; i->value.integer.min = 0;
 i->value.integer.max = MAX_SPEAKER_GAIN;
 return 0;
}
static int volume_get(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 struct audio *a = snd_kcontrol_chip(k);
 mutex_lock(&a->path_lock);
 v->value.integer.value[0] = a->speaker_gain;
 mutex_unlock(&a->path_lock);
 return 0;
}
static int volume_put(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 struct audio *a = snd_kcontrol_chip(k);
 long gain = v->value.integer.value[0];
 unsigned int old_hw, new_hw;
 int rc = 0;
 if (gain < 0 || gain > MAX_SPEAKER_GAIN) return -EINVAL;
 mutex_lock(&a->path_lock);
 if (READ_ONCE(a->fault)) { rc = -EIO; goto out; }
 if (gain == a->speaker_gain) goto out;
 old_hw = speaker_volume_table[a->speaker_gain].spk_vol;
 new_hw = speaker_volume_table[gain].spk_vol;
 mutex_lock(&a->amp_lock);
 audio_phase(a, "speaker-volume");
 if (a->profile_on && !a->tone_on)
  rc = apply_digital_volume(a, (unsigned int)gain);
 if (!rc && a->amp_on && new_hw != old_hw)
  rc = amp_set_gain_live_locked(a, new_hw);
 if (rc) {
  amp_off_locked(a);
  WRITE_ONCE(a->fault, true);
 }
 if (!rc) { a->speaker_gain = (unsigned int)gain; rc = 1; }
 mutex_unlock(&a->amp_lock);
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static int boolean_info(struct snd_kcontrol *k, struct snd_ctl_elem_info *i)
{
 i->type = SNDRV_CTL_ELEM_TYPE_BOOLEAN;
 i->count = 1; i->value.integer.min = 0; i->value.integer.max = 1;
 return 0;
}
static int ready_get(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 v->value.integer.value[0] = pcm_route_ready();
 return 0;
}
static int tone_get(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 /* One-shot command, never a persistent switch restored by alsactl. */
 v->value.integer.value[0] = 0;
 return 0;
}
static int tone_put(struct snd_kcontrol *k, struct snd_ctl_elem_value *v)
{
 struct audio *a = snd_kcontrol_chip(k);
 /* The documented SDM default is -6 dB (0x10); the generator's loud
  * value0x1e is never used with the amplifier enabled. Gain0 is the
  * lowest MT6329 code, not a mute. Duration is fixed, not user supplied. */
 const struct pd10_audio_step attenuate = {
  .offset = 0x168, .bank = PD10_AUDIO_BANK_AFE,
  .mask = 0x3f, .value = 0x10,
 };
 const struct pd10_audio_step enable_tone = {
  .offset = TOP_CONTROL, .bank = PD10_AUDIO_BANK_AFE,
  .mask = TONE_ENABLE, .value = TONE_ENABLE,
 };
 long request = v->value.integer.value[0];
 int rc;
 if (request < 0 || request > 1) return -EINVAL;
 if (!request) return 0;
 mutex_lock(&a->path_lock);
 if (READ_ONCE(a->fault)) {
  audio_phase(a, "tone-fault-latched");
  rc = -EIO; goto out;
 }
 if (a->stream || a->saved || a->running_stream || a->tone_on) {
  rc = -EBUSY; goto out;
 }
 WRITE_ONCE(a->pcm_variant, 0);
 audio_attempt(a, "hardware-tone");
 rc = begin_path(a);
 if (rc) goto done;
 a->source_path = true;
 audio_phase(a, "tone-analog");
 rc = apply_steps(a, pd10_source_analog, ARRAY_SIZE(pd10_source_analog));
 if (!rc) {
  audio_phase(a, "tone-digital-route");
  rc = apply_steps(a, pd10_source_tone, ARRAY_SIZE(pd10_source_tone));
 }
 if (!rc) rc = apply_step(a, &attenuate, true);
 if (rc) goto done;
 a->profile_on = true;
 /* AFE only: DL1 DMA remains OFF during the internal generator test. */
 audio_phase(a, "tone-afe-enable");
 rc = dac0_enable_afe(a);
 if (rc) goto done;
 udelay(150);
 audio_phase(a, "tone-generator-enable");
 rc = apply_step(a, &enable_tone, true);
 if (rc) goto done;
 a->tone_on = true;
 audio_phase(a, "tone-amplifier");
 rc = amp_on_level(a, 0);
 if (rc) goto done;
 audio_phase(a, "tone-running");
 audio_active_begin(a, AUDIO_ACTIVE_TONE);
 msleep(TEST_TONE_MS);
 audio_active_refresh(a);
done:
 if (a->saved || a->undo_count) close_path(a);
 if (!rc && READ_ONCE(a->fault)) rc = -EIO;
 if (!rc) rc = 1;
out:
 mutex_unlock(&a->path_lock);
 return rc;
}
static const struct snd_kcontrol_new controls[] = {
 { .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = "Speaker Playback Volume",
   .info = volume_info, .get = volume_get, .put = volume_put },
 { .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = "Speaker Test Tone",
   .info = boolean_info, .get = tone_get, .put = tone_put },
 { .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = "PCM Playback Ready",
   .access = SNDRV_CTL_ELEM_ACCESS_READ, .info = boolean_info, .get = ready_get },
};
static void release_i2c(void *p) { i2c_put_adapter(p); }
static int probe_inner(struct platform_device *pdev)
{
 struct device *d = &pdev->dev;
 struct snd_card *card;
 struct snd_pcm *pcm;
 struct audio *a;
 struct device_node *np;
 unsigned int i;
 int rc;
 if (!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 rc = dma_set_mask_and_coherent(d, DMA_BIT_MASK(32));
 if (rc) return rc;
 rc = snd_devm_card_new(d, -1, "PD10", THIS_MODULE, sizeof(*a), &card);
 if (rc) return rc;
 a = card->private_data; a->dev = d; a->speaker_gain = DEFAULT_SPEAKER_GAIN;
 spin_lock_init(&a->lock);
 spin_lock_init(&a->diag_lock); a->phase = "probe";
 mutex_init(&a->path_lock); mutex_init(&a->amp_lock);
 hrtimer_init(&a->poll, CLOCK_MONOTONIC, HRTIMER_MODE_ABS);
 a->poll.function = poll_pcm;
#if PD10_AUDIO_PROFILE_SOURCE
 hrtimer_init(&a->cap_poll, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
 a->cap_poll.function = poll_cap;
#endif
 INIT_WORK(&a->amp_stop_work, amp_stop_work);
 INIT_WORK(&a->control_work, control_work);
 INIT_WORK(&a->control_unbound_work, control_unbound_work);
 a->afe = devm_platform_ioremap_resource(pdev, 0);
 if (IS_ERR(a->afe)) return PTR_ERR(a->afe);
 a->abb = devm_ioremap(d, 0xd1140000, 0x1000);
 if (!a->abb) return -ENOMEM;
 a->sc_clk = devm_ioremap(d, 0xc0006300, 4);
 if (!a->sc_clk) return -ENOMEM;
 a->larb = devm_ioremap(d, 0xc20c1200, 4);
 if (!a->larb) return -ENOMEM;
 np = of_parse_phandle(d->of_node, "speaker-i2c", 0);
 if (!np) return -ENODEV;
 a->i2c = of_find_i2c_adapter_by_node(np);
 of_node_put(np);
 if (!a->i2c) return -EPROBE_DEFER;
 rc = devm_add_action_or_reset(d, release_i2c, a->i2c);
 if (rc) return rc;
 a->nclk = devm_clk_bulk_get_all(d, &a->clks);
 if (a->nclk != 3 && a->nclk != 5) return a->nclk < 0 ? a->nclk : -EINVAL;
 if (a->nclk == 5 && PD10_AUDIO_PROFILE_SOURCE && PD10_AUDIO_SOURCE_PCM_READY) {
  a->sram = devm_platform_ioremap_resource(pdev, 1);
  if (IS_ERR(a->sram)) a->sram = NULL;
  a->smi_switch = devm_ioremap(d, 0xc0008030, 4);
  a->sram_clks = a->clks + 3;
  a->irq = platform_get_irq_optional(pdev, 0);
  if (a->irq == -EPROBE_DEFER) return -EPROBE_DEFER;
  if (a->irq > 0) {
   rc = devm_request_irq(d, a->irq, audio_irq_handler,
                         IRQF_NO_AUTOEN | IRQF_TRIGGER_LOW,
                         "pd10-afe-irq1", a);
   if (rc) { dev_warn(d, "AFE IRQ unavailable: %d\n", rc); a->irq = 0; }
  } else a->irq = 0;
 }
 /* Preserve v32.14's three-clock startup; GDC clocks are test-only. */
 a->nclk = 3;
 rc = clk_bulk_prepare_enable(a->nclk, a->clks);
 if (rc) return rc;
 if (readl(a->larb) & BIT(2)) { rc = -EIO; goto disable_clocks; }
 /* Lifetime-owned coherent buffer. PD10 disables module unloading and
  * sysfs unbind. A failed hardware STOP must never free/reuse DMA. */
 a->dma_area = dma_alloc_coherent(d, DMA_BYTES, &a->dma, GFP_KERNEL);
 if (!a->dma_area) { rc = -ENOMEM; goto disable_clocks; }
 if ((a->dma & 31) || (u64)a->dma < 0x01600000ULL ||
     (u64)a->dma + DMA_BYTES > 0x1f500000ULL) {
  rc = -EINVAL; goto free_dma;
 }
 a->dmabuf.dev.type = SNDRV_DMA_TYPE_DEV; a->dmabuf.dev.dev = d;
 a->dmabuf.area = a->dma_area; a->dmabuf.addr = a->dma;
 a->dmabuf.bytes = DMA_BYTES;
#if PD10_AUDIO_PROFILE_SOURCE
 a->cap_dma_area = dma_alloc_coherent(d, DMA_BYTES, &a->cap_dma, GFP_KERNEL);
 if (!a->cap_dma_area) { rc = -ENOMEM; goto free_dma; }
 a->cap_dmabuf.dev.type = SNDRV_DMA_TYPE_DEV; a->cap_dmabuf.dev.dev = d;
 a->cap_dmabuf.area = a->cap_dma_area; a->cap_dmabuf.addr = a->cap_dma;
 a->cap_dmabuf.bytes = DMA_BYTES;
#endif
 if (pcm_route_ready()) {
  rc = snd_pcm_new(card, "DL1 speaker", 0, 1, PD10_AUDIO_PROFILE_SOURCE ? 1 : 0, &pcm);
  if (rc) goto free_dma;
  pcm->private_data = a;
  snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &ops);
#if PD10_AUDIO_PROFILE_SOURCE
  snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &cap_ops);
#endif
#if PD10_AUDIO_PROFILE_SOURCE && PD10_AUDIO_SOURCE_PCM_READY
  /* Separate device nodes choose test routes per stream, without a shared
   * writable mode affecting the alarm or default MP3. All share path_lock,
   * the single stream pointer and the same lifetime DMA buffer. */
  rc = snd_pcm_new(card, "DL1 test SRC2 late", PCM_SRC2_LATE_DEVICE, 1, 0, &pcm);
  if (rc) goto free_dma;
  pcm->private_data = a;
  snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &ops);
  rc = snd_pcm_new(card, "DL1 test SRC2 settled", PCM_SRC2_SETTLED_DEVICE, 1, 0, &pcm);
  if (rc) goto free_dma;
  pcm->private_data = a;
  snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &ops);
  if (a->sram && a->smi_switch && a->sram_clks) {
   rc = snd_pcm_new(card, "DL1 SYSRAM poll", PCM_SRAM_DEVICE, 1, 0, &pcm);
   if (rc) goto free_dma;
   pcm->private_data = a;
   snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &sram_ops);
  }
  if (a->irq > 0) {
   rc = snd_pcm_new(card, "DL1 DRAM IRQ1", PCM_DRAM_IRQ_DEVICE, 1, 0, &pcm);
   if (rc) goto free_dma;
   pcm->private_data = a;
   snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &ops);
   if (a->sram && a->smi_switch && a->sram_clks) {
    rc = snd_pcm_new(card, "DL1 SYSRAM IRQ1", PCM_SRAM_IRQ_DEVICE, 1, 0, &pcm);
    if (rc) goto free_dma;
    pcm->private_data = a;
    snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &sram_ops);
   }
  }
#endif
 }
 for (i = 0; i < ARRAY_SIZE(controls); i++) {
  rc = snd_ctl_add(card, snd_ctl_new1(&controls[i], a));
  if (rc) goto free_dma;
 }
 strscpy(card->driver, "PD10-native", sizeof(card->driver));
 strscpy(card->shortname, "PD10 speaker", sizeof(card->shortname));
 strscpy(card->longname, "MT6575 DL1 / MT6329 Class D", sizeof(card->longname));
 rc = snd_card_register(card);
 if (rc) goto free_dma;
 platform_set_drvdata(pdev, card);
 audio_phase(a, "idle");
 rc = devm_device_add_group(d, &audio_group);
 if (rc)
  dev_warn(d, "audio diagnostic attribute unavailable: %d\n", rc);
 dev_info(d, "audio profile=%s PCM_ROUTE_READY=%u at %d Hz; output unverified\n",
          PD10_AUDIO_PROFILE_SOURCE ? "SOURCE_DERIVED_UNVERIFIED" :
          "LIVE_CAPTURE_VALIDATED_OUTPUT_UNVERIFIED", pcm_route_ready(), PD10_AUDIO_RATE);
 return 0;
free_dma:
#if PD10_AUDIO_PROFILE_SOURCE
 if (a->cap_dma_area) dma_free_coherent(d, DMA_BYTES, a->cap_dma_area, a->cap_dma);
#endif
 dma_free_coherent(d, DMA_BYTES, a->dma_area, a->dma);
disable_clocks:
 clk_bulk_disable_unprepare(a->nclk, a->clks);
 return rc;
}
static int probe(struct platform_device *pdev)
{
 /* ALSA v5.19 requires card cleanup before later MMIO/I2C devres on a
  * probe error; snd_devm_card_new alone does not provide this ordering. */
 return snd_card_free_on_error(&pdev->dev, probe_inner(pdev));
}
#if PD10_AUDIO_PROFILE_SOURCE
MODULE_INFO(audio_profile, "SOURCE_DERIVED_UNVERIFIED");
#else
MODULE_INFO(audio_profile, "LIVE_CAPTURE_VALIDATED_OUTPUT_UNVERIFIED");
#endif
#else
static int probe(struct platform_device *pdev)
{
 return dev_err_probe(&pdev->dev, -EINVAL,
                      "Select a reviewed source profile or validated live PCM profile\n");
}
#endif
static void shutdown(struct platform_device *pdev)
{
#if PD10_AUDIO_PROFILE_READY
 struct snd_card *card = platform_get_drvdata(pdev);
 if (card) {
  struct audio *a = card->private_data;
  mutex_lock(&a->path_lock);
  if (a->saved || a->undo_count || a->amp_on) close_path(a);
  cancel_work_sync(&a->control_work);
  cancel_work_sync(&a->control_unbound_work);
  mutex_unlock(&a->path_lock);
 }
#endif
}
static const struct of_device_id ids[] = {
 { .compatible = "yecon,pd10-audio-diag" }, {},
};
MODULE_DEVICE_TABLE(of, ids);
static struct platform_driver drv = {
 .probe = probe, .shutdown = shutdown,
 .driver = { .name = "pd10-audio-native", .of_match_table = ids,
             .suppress_bind_attrs = true },
};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
