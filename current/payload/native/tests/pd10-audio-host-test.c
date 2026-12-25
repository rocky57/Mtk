/* SPDX-License-Identifier: GPL-2.0-only */
/* Include the production translation unit: every tested audio operation below
 * executes the implementation shipped in the kernel, with only external APIs
 * replaced by deterministic test doubles. */
#include "pd10-audio-native.c"
#include "pd10-spk-policy.h"

static struct platform_device test_device;
static struct snd_pcm_runtime test_runtime;
static struct snd_pcm_substream test_stream;

static void reset_host(void)
{
 assert(!host_spin_depth && !host_mutex_depth);
 host_release_managed();
 memset(host_afe,0,sizeof(host_afe));memset(host_abb,0,sizeof(host_abb));
 memset(host_sram,0xa5,sizeof(host_sram));memset(host_pcm_transport,0,sizeof(host_pcm_transport));
 host_transport=host_irq_enabled=host_copy_fault=host_irq_stuck=false;
 host_copy_interleave=NULL;
 host_smi_switch=0;host_irq_handler=NULL;host_irq_data=NULL;
 memset(host_pmic,0,sizeof(host_pmic));memset(host_dma,0xa5,sizeof(host_dma));
 memset(&test_device,0,sizeof(test_device));memset(&test_runtime,0,sizeof(test_runtime));
 memset(&test_stream,0,sizeof(test_stream));memset(&host_pcm,0,sizeof(host_pcm));memset(&host_pcm_late,0,sizeof(host_pcm_late));memset(&host_pcm_settled,0,sizeof(host_pcm_settled));
 host_pll=host_larb=0;host_bad_mmio=NULL;host_bad_mmio_mask=0;host_bad_mmio_at=0;host_move_on_sleep=false;
 host_tone_stop_stuck=false;host_delayed_mmio=NULL;host_delayed_value=0;host_delayed_until_ns=0;
 host_mmio_count=host_pmic_count=host_abb_reads=0;host_i2c_calls=0;host_i2c_fail_at=host_i2c_short_at=0;
 host_i2c_fail_reg=host_i2c_bad_read_reg=-1;host_i2c_bad_read_after=0;
 host_clocks_enabled=host_dma_allocated=host_dma_frees=0;host_dma_addr=0x1800000;
 host_constraint_fail=host_integer_constraint_fail=0;host_fail_stage=HOST_FAIL_NONE;host_control_count=0;
 host_require_pcm_before_amp=host_afe_enable_seen=host_afe_enable_readback=host_dac0_bit12=false;
 host_afe_enable_ns=0;host_expected_dma_base=host_expected_dma_end=0;
 host_elapsed=host_xruns=0;host_period_callback=NULL;host_irq_syncs=0;host_ns=0;jiffies=0;
 test_device.dev.of_node=&host_node;
 test_runtime.channels=2;test_runtime.rate=PD10_AUDIO_RATE;
 test_runtime.period_size=512;test_runtime.buffer_size=2048;
 test_stream.runtime=&test_runtime;test_stream.pcm=&host_pcm;
}
static struct audio *fixture(void)
{
 reset_host();assert(probe(&test_device)==0);assert(host_card && host_dma_allocated==1);
 struct audio *a=host_card->private_data;
 test_stream.private_data=a;return a;
}
static int prepare_pcm_checked(void)
{
 struct audio *a=test_stream.private_data;
 host_require_pcm_before_amp=true;host_expected_dma_base=audio_sram_variant(test_stream.pcm->device)?AUDIO_SRAM_PA:(u32)a->dma;
 host_expected_dma_end=host_expected_dma_base+test_runtime.dma_bytes-1;
 int rc=pcm_prepare(&test_stream);
 host_require_pcm_before_amp=false;return rc;
}
static struct audio *prepared(void)
{
 struct audio *a=fixture();struct snd_pcm_hw_params p={.bytes=8192};
 assert(pcm_open(&test_stream)==0);assert(pcm_hw_params(&test_stream,&p)==0);
 assert(prepare_pcm_checked()==0);return a;
}
static void test_close_path(struct audio *a)
{
 mutex_lock(&a->path_lock);close_path(a);mutex_unlock(&a->path_lock);
}
static void assert_speaker_masks(void)
{
 for(size_t i=0;i<host_pmic_count;i++)
  assert(pd10_spk_update_ok(host_pmic_log[i].reg,host_pmic_log[i].old,host_pmic_log[i].value));
}
static void test_pmic(void)
{
 struct audio *a=fixture();host_pmic[0x46]=0xa4;
 assert(pmic_update(a,0x46,1,1)==0 && host_pmic[0x46]==0xa5);
 assert_speaker_masks();
 host_i2c_short_at=host_i2c_calls+1;
 assert(pmic_update(a,0x46,1,0)==-EIO && host_pmic[0x46]==0xa5);
 host_i2c_fail_at=host_i2c_calls+1;
 assert(pmic_update(a,0x46,1,0)==-EREMOTEIO);
 host_i2c_bad_read_reg=0x46;host_i2c_bad_read_after=host_i2c_calls+3;
 assert(pmic_update(a,0x46,1,0)==-EIO);
 puts("PASS: production PMIC masked RMW, short transfer/error propagation and readback failure");
}
static void test_amp(void)
{
 struct audio *a=fixture();host_pmic[0x46]=0xa9;host_pmic[0x4c]=0xa9;
 assert(amp_off(a)==0);
 assert((host_pmic[0x46]&1)==0 && (host_pmic[0x4c]&1)==0 && (host_pmic[0x15]&2));
 size_t l=SIZE_MAX,r=SIZE_MAX,g=SIZE_MAX;
 for(size_t i=0;i<host_pmic_count;i++){
  if(host_pmic_log[i].reg==0x46)l=i;
  if(host_pmic_log[i].reg==0x4c)r=i;
  if(host_pmic_log[i].reg==0x15)g=i;
 }
 assert(l<g && r<g);assert_speaker_masks();
 a=fixture();host_pmic[0x46]=host_pmic[0x4c]=1;host_i2c_fail_reg=0x46;
 assert(amp_off(a)<0 && a->fault && !(host_pmic[0x15]&2));
 assert(!(host_pmic[0x4c]&1)); /* Best effort still disables the other channel. */
 a=fixture();assert(amp_on(a)==0);assert(a->amp_on);
 int n=host_i2c_calls;assert_speaker_masks();assert(amp_off(a)==0 && !a->amp_on);
 for(int fail=1;fail<=n;fail++){
  a=fixture();host_i2c_fail_at=fail;
  assert(amp_on(a)<0);
  assert(!(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
  assert_speaker_masks();
 }
 puts("PASS: production amplifier order, register allowlist and every I2C failure point during enable");
}
static void test_constraint_lifecycle(void)
{
 /* Exercise both documented successful integer-constraint returns. Before
  * v32.19 a fresh runtime returned +1 from open without claiming a->stream;
  * ALSA accepted open and PREPARE then returned EBADFD before touching AFE. */
 for(unsigned int already_integer=0;already_integer<2;already_integer++) {
  struct audio *a=fixture();
  struct snd_pcm_hw_params p={.bytes=8192};
  struct snd_pcm_runtime other_runtime=test_runtime;
  struct snd_pcm_substream other=test_stream;
  other.runtime=&other_runtime;
  test_runtime.periods_integer=already_integer;
  puts(already_integer ? "RUN: ALSA unchanged integer constraint (0)" :
                        "RUN: ALSA newly applied integer constraint (+1)");
  /* Match the core's nonnegative-open contract before testing PREPARE. */
  int rc=ops.open(&test_stream);
  assert(rc>=0 && test_runtime.periods_integer);
  assert(ops.hw_params(&test_stream,&p)==0);
  int prepare_rc=prepare_pcm_checked();
  printf("PCM lifecycle: open=%d prepare=%d owner_bound=%u\n",
         rc,prepare_rc,a->stream==&test_stream);
  assert(prepare_rc==0);
  assert(rc==0 && a->stream==&test_stream && a->prepared_stream==&test_stream);
  assert(ops.open(&other)==-EBUSY && a->stream==&test_stream);
  assert(ops.trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
  assert(ops.trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0);
  assert(ops.sync_stop(&test_stream)==0 && !a->amp_on);
  assert(ops.hw_free(&test_stream)==0 && !test_runtime.dma_area);
  assert(a->stream==&test_stream && !a->prepared_stream && !a->running_stream);
  /* Reconfiguration/failure and retry do not relinquish the open owner. */
  p.bytes=4097;
  assert(ops.hw_params(&test_stream,&p)==-EINVAL && !test_runtime.dma_area);
  assert(ops.hw_free(&test_stream)==0 && a->stream==&test_stream);
  p.bytes=8192;
  assert(ops.hw_params(&test_stream,&p)==0 && prepare_pcm_checked()==0);
  assert(ops.sync_stop(&test_stream)==0);
  assert(ops.hw_free(&test_stream)==0 && ops.close(&test_stream)==0);
  assert(!a->stream && !a->prepared_stream && !a->running_stream);
  assert(!a->amp_on && !a->poll.pending);
  /* A fresh ALSA open gets a new runtime and must acquire ownership again. */
  test_runtime.periods_integer=false;
  assert(ops.open(&test_stream)==0 && a->stream==&test_stream);
  assert(ops.hw_params(&test_stream,&p)==0 && prepare_pcm_checked()==0);
  assert(ops.sync_stop(&test_stream)==0 && ops.hw_free(&test_stream)==0);
  assert(ops.close(&test_stream)==0 && !a->stream);
 }
 struct audio *a=fixture();
 size_t writes=host_mmio_count;int calls=host_i2c_calls;
 host_integer_constraint_fail=-EINVAL;
 assert(ops.open(&test_stream)==-EINVAL && !a->stream && !test_runtime.periods_integer);
 assert(host_mmio_count==writes && host_i2c_calls==calls);
 host_integer_constraint_fail=0;
 assert(ops.open(&test_stream)==0 && a->stream==&test_stream);
 assert(ops.close(&test_stream)==0 && !a->stream);
 puts("PASS: ALSA +1/0 constraint success claims PCM, negative errors preserve ownership, lifecycle/retry/reopen");
}
static void test_pcm_parameters(void)
{
 struct audio *a=fixture();struct snd_pcm_hw_params p;
 host_afe[DAC0/4]=4;assert(pcm_open(&test_stream)==-EBUSY);
 host_afe[DAC0/4]=0;host_afe[IRQ_CON/4]=1;assert(pcm_open(&test_stream)==-EBUSY);
 host_afe[IRQ_CON/4]=0;host_constraint_fail=-EINVAL;
 assert(pcm_open(&test_stream)==-EINVAL && !a->stream);
 host_constraint_fail=0;assert(pcm_open(&test_stream)==0);
 for(size_t i=0;i<3;i++){
  const size_t bad[]={0,MAX_BYTES+32,4097};p.bytes=bad[i];
  assert(pcm_hw_params(&test_stream,&p)<0 && !test_runtime.dma_area);
 }
 p.bytes=8192;assert(pcm_hw_params(&test_stream,&p)==0);
 assert(test_runtime.dma_area==host_dma && test_runtime.dma_bytes==8192);
 assert(pcm_hw_free(&test_stream)==0 && !test_runtime.dma_area);
 assert(pcm_close(&test_stream)==0 && !a->stream);
 puts("PASS: production PCM ownership checks, constraint errors and coherent runtime buffer attachment");
}
static void test_prepare(void)
{
 struct audio *a=prepared();
 assert(a->saved && a->profile_on && a->amp_on && !a->running_stream);
 assert(host_afe[DL1_BASE/4]==(u32)a->dma && host_afe[DL1_END/4]==(u32)a->dma+8191);
 for(size_t i=0;i<8192;i++)assert(host_dma[i]==0);
 assert_speaker_masks();
 test_close_path(a);assert(!a->running_stream && !a->amp_on && !a->saved && !a->profile_on);
 assert(host_afe[DL1_BASE/4]==0 && host_afe[DL1_END/4]==0);

 a=fixture();struct snd_pcm_hw_params p={.bytes=8192};
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_bad_mmio=&host_afe[DL1_BASE/4];host_bad_mmio_mask=~0U;
 assert(prepare_pcm_checked()<0);
 assert(!a->amp_on && !a->running_stream && !(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
 assert(!a->saved && !a->profile_on);
 a=fixture();assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_bad_mmio=&host_afe[DAC0/4];host_bad_mmio_mask=BIT(0);
 assert(prepare_pcm_checked()==-EIO);
 assert(!a->amp_on && !a->running_stream && !a->saved && !a->profile_on);
 assert(!(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
 puts("PASS: production prepare/rollback, DMA and AFE readback before amp enable, 150us settling with DL1 still off");
}
static void test_start_stop(void)
{
 struct audio *a=prepared();int calls=host_i2c_calls;
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0 && a->running_stream);
 assert(host_i2c_calls==calls && a->poll.pending);
 host_afe[DAC0/4]|=BIT(9);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0 && !a->running_stream);
 assert(host_afe[DAC0/4]==BIT(9) && host_i2c_calls==calls);
 assert(a->amp_stop_work.pending);
 assert(ops.sync_stop);assert(ops.sync_stop(&test_stream)==0);
 assert(!a->poll.pending && !a->amp_stop_work.pending && !a->amp_on);
 host_afe[DAC0/4]=0;
 assert(prepare_pcm_checked()==0 && a->amp_on);
 assert(!a->amp_stop_work.pending);

 a=prepared();host_bad_mmio=&host_afe[DAC0/4];host_bad_mmio_mask=DL1_ENABLE;
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)<0 && !a->running_stream);
 assert(!a->poll.pending && a->active.mode==AUDIO_ACTIVE_NONE);
 puts("PASS: production atomic trigger, deferred amplifier stop, sync_stop/reprepare and failed START");
}
static void tick_cursor(struct audio *a,u32 pos,unsigned long us)
{
 host_advance_us(us);host_afe[DL1_CUR/4]=(u32)audio_ring_addr(a)+pos;
 host_run_timer(&a->poll);
}
static void stop_in_elapsed(struct snd_pcm_substream *s)
{
 assert(pcm_pointer(s)==512);
 assert(pcm_trigger(s,SNDRV_PCM_TRIGGER_STOP)==0);
}
static void test_callback_dispatch(void)
{
 struct audio *a=prepared();
 int i2c=host_i2c_calls;
 assert(a->control_queued==1 && a->control_unbound_queued==1);
 assert(!a->control_calls && !a->control_unbound_calls);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,1024,10000);
 assert(a->active.timer_calls==1 && a->active.timer_rearms==1 && !host_elapsed);
 host_period_callback=stop_in_elapsed;
 tick_cursor(a,2048,10000);
 assert(a->active.timer_calls==2 && a->active.timer_rearms==1);
 assert(a->active.poll_periods==1 && a->active.period_elapsed==1);
 assert(!a->poll.pending && !a->running_stream && host_elapsed==1);
 assert(!a->control_calls && !a->control_unbound_calls && !a->active.work_calls);
 host_run_work(&a->control_work);
 assert(a->control_calls==1 && !a->control_unbound_calls);
 host_run_work(&a->control_unbound_work);
 assert(a->control_unbound_calls==1 && host_i2c_calls==i2c);
 assert(pcm_sync_stop(&test_stream)==0 && a->active.work_cancelled==1);
 assert(!a->active.work_calls && !a->amp_on);
 puts("PASS: hrtimer rearm and ALSA STOP reentry without a worker; both independent control callbacks execute");
}
static void test_periods(void)
{
 struct audio *a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,2048,12000);assert(host_elapsed==1 && !host_xruns);
 tick_cursor(a,6144,21000);assert(host_elapsed==2 && !host_xruns);
 /* Two periods in one poll result in one ALSA notification, as documented
  * in Linux v5.19 snd_pcm_period_elapsed_under_stream_lock(). */
 tick_cursor(a,1024,16000);assert(host_elapsed==3 && !host_xruns);
 assert(pcm_pointer(&test_stream)==256);
 for(int n=0;n<16 && a->running_stream;n++)tick_cursor(a,1024,10000);
 assert(!a->running_stream && host_xruns==1 && a->amp_stop_work.pending);
 assert(a->active.xruns==1 && !a->active.late_polls && !a->active.invalid_polls && !a->active.cursor_gaps);
 assert(a->active.moving_polls==3 && a->active.observed_bytes==9216);
 assert((a->active.dac0&DL1_ENABLE)==DL1_ENABLE && a->active.amp_on);
 host_run_work(&a->amp_stop_work);assert(!a->amp_on);
 puts("PASS: production DMA cursor wrap, one notification for multiple periods, stalled-DMA XRUN and mute");

 a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,2048,50000); /* More than one full 8192-byte ring at either supported rate. */
 assert(!a->running_stream && host_xruns==1 && !host_elapsed && !a->fault);
 assert(a->active.polls==1 && a->active.late_polls==1 && a->active.xruns==1);
 assert(!a->active.cursor_gaps);
 assert(!a->active.observed_bytes && !a->active.moving_polls && !a->active.invalid_polls);
 assert(a->active.max_poll_ns==50000*NSEC_PER_USEC);
 assert(a->active.cur==(u32)a->dma+2048 && (a->active.dac0&DL1_ENABLE)==DL1_ENABLE);
 assert(ops.sync_stop(&test_stream)==0 && !a->amp_on);
 assert(prepare_pcm_checked()==0 && !a->fault && a->amp_on);
 assert(a->active.mode==AUDIO_ACTIVE_NONE && !a->active.polls && !a->active.observed_bytes);
 puts("PASS: production late-poll XRUN refuses ambiguous full-ring progress and permits a fresh prepare");

 a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 for(int n=0;n<5;n++)tick_cursor(a,8192,10000);
 assert(!a->running_stream && host_xruns==1 && a->active.xruns==1);
 assert(a->active.polls==5 && a->active.invalid_polls==5 && !a->active.late_polls);
 assert(!a->active.cursor_gaps);
 assert(!a->active.observed_bytes && !a->active.moving_polls);
 assert(a->active.cur==(u32)a->dma+8192);
 puts("PASS: retained progress distinguishes invalid cursors, stalled DMA and scheduler delay without inventing transferred bytes");

 a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 for(int n=0;n<4;n++)tick_cursor(a,8192,10000);
 assert(a->running_stream && !host_xruns);
 /* Each poll arrived on time, but no usable cursor was observed for a
  * full ring. A newly valid modulo cursor cannot identify how many wraps
  * occurred and must not be reported as a successful partial transfer. */
 tick_cursor(a,2048,10000);
 assert(!a->running_stream && host_xruns==1 && !host_elapsed);
 assert(!a->active.observed_bytes && !a->active.moving_polls);
 assert(a->active.invalid_polls==4 && !a->active.late_polls);
 assert(a->active.cursor_gaps==1 && a->active.xruns==1);
 assert(a->active.max_poll_ns==10000*NSEC_PER_USEC);
 assert(!strcmp(a->failure.operation,"cursor-gap-xrun"));
 assert(pcm_sync_stop(&test_stream)==0 && prepare_pcm_checked()==0 && !a->fault);
 puts("PASS: a valid cursor after a full unobserved ring is rejected as XRUN and a fresh prepare can recover");

 a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,8192,10000);tick_cursor(a,2048,10000);
 assert(a->running_stream && !host_xruns && host_elapsed==1);
 assert(a->active.invalid_polls==1 && !a->active.cursor_gaps && a->active.observed_bytes==2048);
 puts("PASS: a short invalid-cursor interval still permits unambiguous recovery within one ring");
}
static void test_unconfirmed_stop(void)
{
 struct audio *a=prepared();assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 u32 base=host_afe[DL1_BASE/4],end=host_afe[DL1_END/4];
 host_move_on_sleep=true;test_close_path(a);host_move_on_sleep=false;
 assert(a->fault && !a->running_stream && a->saved && a->profile_on);
 assert(host_afe[DL1_BASE/4]==base && host_afe[DL1_END/4]==end);
 assert(host_dma_allocated==1 && !host_dma_frees && !a->amp_on);
 struct audio_active retained;memcpy(&retained,&a->active,sizeof(retained));
 u32 attempt=a->failure.attempt;
 assert(retained.mode==AUDIO_ACTIVE_PCM && (retained.dac0&DL1_ENABLE)==DL1_ENABLE);
 assert(prepare_pcm_checked()==-EIO && a->fault && a->failure.attempt==attempt);
 assert(!memcmp(&retained,&a->active,sizeof(retained)));
 puts("PASS: production unconfirmed STOP quarantines DMA and mappings while disabling amplifier");
}
static void test_probe_errors(void)
{
 const enum host_fail failures[]={HOST_FAIL_DMA,HOST_FAIL_PCM,HOST_FAIL_REGISTER};
 for(size_t i=0;i<ARRAY_SIZE(failures);i++){
  reset_host();host_fail_stage=failures[i];assert(probe(&test_device)<0);
  assert(!test_device.drvdata);host_release_managed();
  assert(!host_clocks_enabled && !host_dma_allocated);
  assert(host_dma_frees==(failures[i]==HOST_FAIL_DMA?0:1));
 }
 reset_host();host_larb=BIT(2);assert(probe(&test_device)<0);
 host_release_managed();assert(!host_clocks_enabled && !host_dma_allocated);
 reset_host();host_dma_addr=0x1000;assert(probe(&test_device)<0);
 host_release_managed();assert(!host_clocks_enabled && !host_dma_allocated && host_dma_frees==1);
 puts("PASS: production probe cleanup on blocked DMA, allocation, address, PCM and card-register errors");
}

static const struct snd_kcontrol_new *control_named(const char *name)
{
 const struct snd_kcontrol_new *match=NULL;
 for(size_t n=0;n<host_control_count;n++)if(!strcmp(host_controls[n]->name,name)){
  assert(!match);match=host_controls[n];
 }
 assert(match);return match;
}
static void test_gain(void)
{
 struct audio *a=fixture();
 const struct snd_kcontrol_new *c=control_named("Speaker Playback Volume");
 struct snd_kcontrol k={.private_data=a,.private_value=c->private_value};
 struct snd_ctl_elem_info info={0};struct snd_ctl_elem_value value={0};
 assert(c->info(&k,&info)==0);
 assert(info.type==SNDRV_CTL_ELEM_TYPE_INTEGER && info.count==1);
 assert(info.value.integer.min==0 && info.value.integer.max==MAX_SPEAKER_GAIN);
 assert(c->get(&k,&value)==0 && value.value.integer.value[0]==DEFAULT_SPEAKER_GAIN);
 int calls=host_i2c_calls;size_t writes=host_mmio_count;
 value.value.integer.value[0]=-1;assert(c->put(&k,&value)==-EINVAL);
 value.value.integer.value[0]=MAX_SPEAKER_GAIN+1;assert(c->put(&k,&value)==-EINVAL);
 assert(calls==host_i2c_calls && writes==host_mmio_count);
 for(long v=0;v<=MAX_SPEAKER_GAIN;v++){
  value.value.integer.value[0]=v;int rc=c->put(&k,&value);assert(rc==0 || rc==1);
  value.value.integer.value[0]=-1;assert(c->get(&k,&value)==0 && value.value.integer.value[0]==v);
  assert(c->put(&k,&value)==0);
 }
 assert_speaker_masks();
 puts("PASS: actual ALSA gain callback validates range 0..8, preserves state on invalid input and reads back selected gain");

 a=fixture();c=control_named("Speaker Playback Volume");
 k.private_data=a;k.private_value=c->private_value;
 assert(amp_on(a)==0);calls=host_i2c_calls;
 value.value.integer.value[0]=2;assert(c->put(&k,&value)==1);
 int n=host_i2c_calls-calls;assert(n>0);
 assert((host_pmic[0x47]&7)==1 && (host_pmic[0x4d]&7)==1);
 assert(a->amp_on && (host_pmic[0x46]&1) && (host_pmic[0x4c]&1));
 size_t gain_l=SIZE_MAX,gain_r=SIZE_MAX,enable_l=SIZE_MAX,enable_r=SIZE_MAX;
 for(size_t i=0;i<host_pmic_count;i++){
  if(host_pmic_log[i].reg==0x47&&(host_pmic_log[i].value&7)==1)gain_l=i;
  if(host_pmic_log[i].reg==0x4d&&(host_pmic_log[i].value&7)==1)gain_r=i;
  if(host_pmic_log[i].reg==0x46&&(host_pmic_log[i].value&1))enable_l=i;
  if(host_pmic_log[i].reg==0x4c&&(host_pmic_log[i].value&1))enable_r=i;
 }
 assert(gain_l<enable_l&&gain_r<enable_r);
 value.value.integer.value[0]=8;assert(c->put(&k,&value)==1);
 assert((host_pmic[0x47]&7)==5 && (host_pmic[0x4d]&7)==5);
 assert_speaker_masks();
 for(int fail=1;fail<=n;fail++){
  a=fixture();c=control_named("Speaker Playback Volume");
  k.private_data=a;k.private_value=c->private_value;
  assert(amp_on(a)==0);host_i2c_fail_at=host_i2c_calls+fail;
  value.value.integer.value[0]=2;assert(c->put(&k,&value)<0);
  assert(a->fault && !a->amp_on && !(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
  value.value.integer.value[0]=-1;
  assert(c->get(&k,&value)==0 && value.value.integer.value[0]==DEFAULT_SPEAKER_GAIN);
  assert_speaker_masks();
 }
#if !PD10_AUDIO_PROFILE_SOURCE || PD10_AUDIO_SOURCE_PCM_READY
 {
  const u32 old_sdm=0x00007f05,old_src2_gain=0x12345678;
  struct snd_pcm_hw_params p={.bytes=8192};
  a=fixture();c=control_named("Speaker Playback Volume");
  k.private_data=a;k.private_value=c->private_value;
  host_afe[0x168/4]=old_sdm;host_afe[0x10c/4]=old_src2_gain;
  value.value.integer.value[0]=4;assert(c->put(&k,&value)==1);
  assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
  assert(prepare_pcm_checked()==0);
  assert((host_afe[0x168/4]&0x3f)==0x10 && (host_afe[0x10c/4]>>16)==0xffff && (host_pmic[0x47]&7)==3);
  value.value.integer.value[0]=0;assert(c->put(&k,&value)==1);
  assert((host_afe[0x10c/4]>>16)==0 && (host_pmic[0x47]&7)==0);
  value.value.integer.value[0]=8;assert(c->put(&k,&value)==1);
  assert((host_afe[0x168/4]&0x3f)==0x1e && (host_afe[0x10c/4]>>16)==0xffff && (host_pmic[0x47]&7)==5);
  assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
  assert((host_afe[0x168/4]&0xff)==(old_sdm&0xff) && host_afe[0x10c/4]==old_src2_gain && !a->fault);
  a=prepared();c=control_named("Speaker Playback Volume");
  k.private_data=a;k.private_value=c->private_value;
  host_bad_mmio=&host_afe[0x168/4];host_bad_mmio_mask=0x3f;
  value.value.integer.value[0]=4;assert(c->put(&k,&value)==-EIO);
  assert(a->fault && !a->amp_on && !(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
  host_bad_mmio=NULL;assert(pcm_close(&test_stream)==0);
 }
#endif
 puts("PASS: actual active-gain I2C failures disable both channels, latch fault and retain the prior selected gain");
}

static void test_step_executor(void)
{
 struct audio *a=fixture();const u32 original=0xaabbcccd;
 host_abb[0x324/4]=original;
 const struct pd10_audio_step stages[]={
  {.offset=0x324,.bank=PD10_AUDIO_BANK_ABB,.mask=0xffff,.value=0x52},
  {.offset=0x324,.bank=PD10_AUDIO_BANK_ABB,.mask=0xffff,.value=0x57},
 };
 host_bad_mmio=&host_abb[0x324/4];host_bad_mmio_mask=1;host_bad_mmio_at=2;
 assert(apply_steps(a,stages,ARRAY_SIZE(stages))==-EIO);
 assert(a->undo_count==2 && (host_abb[0x324/4]&0xffff)==0x56);
 restore_profile(a);
 assert(a->undo_count==0 && !a->fault && host_abb[0x324/4]==original);
 const struct pd10_audio_step invalid[]={
  {.offset=0x324,.bank=255,.mask=1,.value=1},
  {.offset=0x325,.bank=PD10_AUDIO_BANK_ABB,.mask=1,.value=1},
  {.offset=0x1000,.bank=PD10_AUDIO_BANK_ABB,.mask=1,.value=1},
  {.offset=0x324,.bank=PD10_AUDIO_BANK_ABB,.mask=0,.value=0},
  {.offset=0x324,.bank=PD10_AUDIO_BANK_ABB,.mask=1,.value=2},
  {.offset=0x324,.bank=PD10_AUDIO_BANK_ABB,.mask=1,.value=1,.delay_us=50001},
 };
 size_t writes=host_mmio_count;
 for(size_t i=0;i<ARRAY_SIZE(invalid);i++)assert(apply_step(a,&invalid[i],true)==-EINVAL);
 assert(!a->undo_count && writes==host_mmio_count);
 host_bad_mmio=NULL;
 for(unsigned int i=0;i<MAX_PROFILE_STEPS;i++)assert(apply_step(a,&stages[i%2],true)==0);
 writes=host_mmio_count;assert(apply_step(a,&stages[0],true)==-E2BIG);
 assert(a->undo_count==MAX_PROFILE_STEPS && writes==host_mmio_count);
 restore_profile(a);assert(host_abb[0x324/4]==original && !a->fault);
 puts("PASS: actual step journal restores partially failed repeated writes and rejects invalid fields/overflow before MMIO");

 a=fixture();host_afe[0x118/4]=original;host_afe[0x100/4]=original;
 const struct pd10_audio_step one_bit={
  .offset=0x118,.bank=PD10_AUDIO_BANK_AFE,.mask=1,.value=0,
 };
 assert(apply_step(a,&one_bit,true)==0);a->source_path=true;a->profile_on=true;
 test_close_path(a);
 assert(host_afe[0x118/4]==original && host_afe[0x100/4]==original && !a->fault);
 puts("PASS: actual poweroff intersects masks with the journal and preserves unsaved fields/registers");

 a=fixture();
 const struct pd10_audio_step settling={
  .offset=0x304,.bank=PD10_AUDIO_BANK_ABB,.mask=1,.value=1,.delay_us=100,
 };
 host_delayed_mmio=&host_abb[0x304/4];
 assert(apply_step(a,&settling,true)==0 && host_ns==100*NSEC_PER_USEC);
 assert(!a->failure.error && host_abb[0x304/4]==1);
 host_delayed_mmio=NULL;restore_profile(a);
 assert(!a->fault && host_abb[0x304/4]==0);
 puts("PASS: a documented profile settle interval precedes readback instead of rejecting an in-flight write");
}

static void test_active_diagnostics(void)
{
 struct audio *a=prepared();char text[4096];
 assert(a->active.mode==AUDIO_ACTIVE_NONE);
 assert(audio_diagnostics_show(&test_device.dev,NULL,text)>0);
 assert(strstr(text,"LAST_ACTIVE_VALID=0 ATTEMPT=0 MODE=NONE"));
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 u64 started=host_ns;
 assert(a->active.mode==AUDIO_ACTIVE_PCM && a->active.attempt==a->attempt);
 assert(a->active.variant==0 && a->active.buffer_bytes==8192 && a->active.amp_on);
 tick_cursor(a,2048,12000);tick_cursor(a,6144,21000);tick_cursor(a,1024,16000);
 assert(a->active.polls==3 && a->active.moving_polls==3 && a->active.observed_bytes==9216);
 assert(!a->active.invalid_polls && !a->active.late_polls && !a->active.xruns);
 assert(a->active.last_ns-a->active.first_ns==49000*NSEC_PER_USEC);
 assert(a->active.max_poll_ns==21000*NSEC_PER_USEC);
 assert(a->active.timer_calls==3 && a->active.period_elapsed==3 && !a->active.work_calls);
 assert(a->active.measured_ns==49000*NSEC_PER_USEC);
 assert(a->active.dac0==host_afe[DAC0/4] && a->active.dac1==host_afe[DAC1/4]);
 assert(a->active.conn1==host_afe[0x024/4] && a->active.conn2==host_afe[0x028/4]);
 assert(a->active.src2==host_afe[0x108/4] && a->active.src2_gain==host_afe[0x10c/4]);
 assert(a->active.sdm_gain==host_afe[0x168/4] && a->active.top_control==host_afe[TOP_CONTROL/4]);
 assert(a->active.sc_clk==host_pll && a->active.larb==host_larb);
 /* The final pre-STOP cursor is retained, but is not counted as another
  * poll or an inferred DMA transfer after the last measured poll. */
 host_advance_us(1000);host_afe[DL1_CUR/4]=(u32)a->dma+2048;
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0);
 struct audio_active retained;memcpy(&retained,&a->active,sizeof(retained));
 assert(retained.first_ns==started && retained.last_ns==host_ns);
 assert(retained.cur==(u32)a->dma+2048 && retained.observed_bytes==9216);
 assert((retained.dac0&DL1_ENABLE)==DL1_ENABLE && retained.amp_on);
 assert(pcm_sync_stop(&test_stream)==0 && pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 assert(!a->running_stream && !a->amp_on && !a->saved && !a->fault);
 assert(!(host_afe[DAC0/4]&DL1_ENABLE) && host_afe[DL1_BASE/4]==0 && host_afe[DL1_END/4]==0);
 assert(retained.base==(u32)a->dma && retained.end==(u32)a->dma+8191);
 /* sync_stop cancels the queued worker and mutes synchronously. All
  * retained hardware evidence stays byte-identical across that update. */
 assert(retained.work_queued==1 && retained.work_cancelled==0);
 assert(a->active.work_cancelled==1 && !a->active.work_calls);
 retained.work_cancelled++;
 assert(!memcmp(&retained,&a->active,sizeof(retained)));
 int calls=host_i2c_calls;size_t writes=host_mmio_count,abb_reads=host_abb_reads;
 for(int n=0;n<2;n++){
  host_advance_us(100000);
  ssize_t length=audio_diagnostics_show(&test_device.dev,NULL,text);
  assert(length>0 && length<(ssize_t)sizeof(text));
  assert(strstr(text,"AUDIO_DIAG_VERSION=5") && strstr(text,"RUNNING=0 AMP_ON=0"));
  assert(strstr(text,"LAST_ACTIVE_VALID=1 ATTEMPT=1 MODE=PCM PCM_VARIANT=0 AMP_ON=1"));
  assert(strstr(text,"POLLS=3 MOVING_POLLS=3 INVALID_CURSOR_POLLS=0 LATE_POLLS=0 CURSOR_GAP_XRUNS=0 XRUNS=0 OBSERVED_BYTES=9216"));
  assert(strstr(text,"ELAPSED_NS=50000000 MAX_POLL_NS=21000000"));
  assert(strstr(text,"OUTPUT_AUDIBILITY=UNVERIFIED"));
  assert(!memcmp(&retained,&a->active,sizeof(retained)));
 }
 assert(host_i2c_calls==calls && host_mmio_count==writes && host_abb_reads==abb_reads);
 struct snd_pcm_hw_params p={.bytes=8192};
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0 && prepare_pcm_checked()==0);
 assert(a->attempt==retained.attempt+1 && a->active.mode==AUDIO_ACTIVE_NONE);
 assert(!a->active.polls && !a->active.observed_bytes);
 assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 assert(a->active.mode==AUDIO_ACTIVE_NONE);
 puts("PASS: active route/gains/cursor observations survive STOP, mute, restore and idle reads; a fresh attempt clears evidence without claiming audibility");
}

static void test_diagnostics(void)
{
 struct audio *a=fixture();struct snd_pcm_hw_params p={.bytes=8192};char text[4096];
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_i2c_fail_reg=0x46;
 assert(prepare_pcm_checked()==-EIO && a->fault && !a->saved && !a->undo_count);
 assert(a->failure.error==-EREMOTEIO && a->failure.bank==BANK_PMIC && a->failure.reg==0x46);
 assert(!strcmp(a->failure.phase,"initial-amplifier-mute") && !strcmp(a->failure.operation,"pmic-read"));
 u32 attempt=a->failure.attempt;int calls=host_i2c_calls;size_t writes=host_mmio_count,abb_reads=host_abb_reads;
 assert(prepare_pcm_checked()==-EIO && a->failure.attempt==attempt && host_i2c_calls==calls);
 assert(audio_diagnostics_show(&test_device.dev,NULL,text)>0);
 assert(strstr(text,"FAULT_LATCHED=1") && strstr(text,"BANK=MT6329_BANK1 REG=046"));
 assert(strstr(text,"OUTPUT_AUDIBILITY=UNVERIFIED"));
 assert(host_i2c_calls==calls && host_mmio_count==writes && host_abb_reads==abb_reads);
 puts("PASS: actual diagnostics preserve the initial PMIC error across rollback/retry and status never writes or touches I2C");

 a=fixture();assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_bad_mmio=&host_pll;host_bad_mmio_mask=SC_CLKREQ2MD;
 assert(prepare_pcm_checked()==-EIO && !a->fault && !a->undo_count && !a->amp_on);
 assert(a->failure.bank==BANK_SC && a->failure.reg==0x300 && a->failure.expected==SC_CLKREQ2MD);
 assert(!strcmp(a->failure.phase,"request-abb-bus-clock") && !strcmp(a->failure.operation,"clock-request-readback"));
 host_bad_mmio=NULL;assert(prepare_pcm_checked()==0);
 assert(!a->failure.error && a->previous_failure.error==-EIO);
 assert(a->previous_failure.bank==BANK_SC);
 assert(audio_diagnostics_show(&test_device.dev,NULL,text)>0);
 assert(strstr(text,"FIRST_ERROR_ATTEMPT=0 PHASE=none OP=none ERRNO=0") &&
        strstr(text,"PREVIOUS_ERROR_ATTEMPT=1 PHASE=request-abb-bus-clock"));
 puts("PASS: actual diagnostics distinguish SC_CLK_CON failure and retain previous attempt after successful retry");

 a=fixture();assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_delayed_mmio=&host_pll;
 assert(prepare_pcm_checked()==0 && host_ns>=1000*NSEC_PER_USEC);
 assert(!a->failure.error && host_pll&SC_CLKREQ2MD);
 host_delayed_mmio=NULL;test_close_path(a);
 assert(!a->fault && !a->amp_on);
 puts("PASS: SC_CLK_CON readback waits for the existing clock settle interval");

 a=fixture();struct snd_kcontrol k={.private_data=a};struct snd_ctl_elem_value value={0};
 value.value.integer.value[0]=1;host_tone_stop_stuck=true;
 assert(tone_put(&k,&value)==-EIO && a->fault && a->tone_on && !a->amp_on);
 assert(!(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1) && !(host_afe[DAC0/4]&DL1_ENABLE));
 assert(!strcmp(a->failure.phase,"stop-generator") && !strcmp(a->failure.operation,"tone-stop-readback"));
 assert(a->failure.bank==BANK_AFE && a->failure.reg==TOP_CONTROL && a->failure.observed&TONE_ENABLE);
 assert(a->last_failure.error && !strcmp(a->last_failure.operation,"restore-readback"));
 struct audio_active retained;memcpy(&retained,&a->active,sizeof(retained));
 assert(retained.mode==AUDIO_ACTIVE_TONE && retained.top_control&TONE_ENABLE);
 assert((retained.dac0&DL1_ENABLE)==BIT(0) && !retained.polls && !retained.observed_bytes);
 calls=host_i2c_calls;writes=host_mmio_count;
 assert(tone_put(&k,&value)==-EIO && calls==host_i2c_calls && writes==host_mmio_count);
 assert(!memcmp(&retained,&a->active,sizeof(retained)));
 puts("PASS: a failed generator STOP cannot be reported completed or retried, and rollback retains the first cause");
}

#if PD10_AUDIO_PROFILE_SOURCE
#if PD10_AUDIO_SOURCE_PCM_READY
static void assert_source_pcm_route(void)
{
 assert((host_afe[DAC1/4]&0x0018000f)==0x0008000a); /* master, 48k, stereo */
 assert(host_afe[0x024/4]&BIT(27));
 assert(host_afe[0x028/4]&BIT(17));
 assert(host_afe[0x030/4]&BIT(31));
 assert(host_afe[0x108/4]==0x83000603); /* complete 48k SRC setup, no inherited boot bits */
 assert(host_afe[0x10c/4]==0xffffffff); /* stock PD10 full SRC2 gain */
 /* Reserved AFE+0x100 must not be written. ABB FIFO is separate. */
 assert((host_abb[0x100/4]&0x8020)==0x8020);
 assert(!(host_afe[TOP_CONTROL/4]&TONE_ENABLE));
 assert(host_afe[0x168/4]==0x1e); /* stock PD10 0 dB SDM gain, stale bits 15:8 cleared */
}
static size_t first_mmio_value(void *addr,u32 mask,u32 value)
{
 for(size_t i=0;i<host_mmio_count;i++)
  if(host_mmio_log[i].addr==addr && (host_mmio_log[i].value&mask)==value)return i;
 return SIZE_MAX;
}
static void test_pd10_live_variants(void)
{
 struct snd_pcm_hw_params p={.bytes=8192};
 for(int variant=0;variant<3;variant++){
  struct audio *a=fixture();
  struct snd_pcm *device=variant==0?&host_pcm:variant==1?&host_pcm_late:&host_pcm_settled;
  assert(device->private_data==a && device->device==variant && device->ops==&ops);
  test_stream.pcm=device;
  host_dac0_bit12=true;host_afe[0x100/4]=0;
  /* Match the exact failed register from the physical PD10. */
  host_bad_mmio=&host_afe[0x100/4];host_bad_mmio_mask=BIT(0);
  assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
  struct snd_pcm_substream competing=test_stream;competing.pcm=&host_pcm;
  assert(pcm_open(&competing)==-EBUSY);
  assert(prepare_pcm_checked()==0);assert_source_pcm_route();
  assert(a->pcm_variant==(unsigned)variant && host_afe[DAC0/4]==(BIT(0)|BIT(12)));
  size_t afe=first_mmio_value(&host_afe[DAC0/4],3,BIT(0));
  size_t src=first_mmio_value(&host_afe[0x108/4],0xf300063b,0x83000603);
  assert(afe<SIZE_MAX && src<SIZE_MAX && (variant?afe<src:src<afe));
  if(variant==1)assert(host_mmio_log[src].when-host_mmio_log[afe].when<200*NSEC_PER_USEC);
  if(variant==2)assert(host_mmio_log[src].when-host_mmio_log[afe].when>=200*NSEC_PER_USEC);
  assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
  assert(host_afe[DAC0/4]==(DL1_ENABLE|BIT(12)));
  assert(a->active.mode==AUDIO_ACTIVE_PCM && a->active.variant==(unsigned)variant);
  assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0 && pcm_sync_stop(&test_stream)==0);
  assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
  assert(host_afe[DAC0/4]==BIT(12) && !a->fault && !a->amp_on);
  for(size_t i=0;i<host_mmio_count;i++)assert(host_mmio_log[i].addr!=&host_afe[0x100/4]);
  /* Reopening normal PCM after an alternate route cannot inherit the variant. */
  test_stream.pcm=&host_pcm;
  assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
  assert(prepare_pcm_checked()==0 && a->pcm_variant==0);
  assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 }
 for(int variant=1;variant<=2;variant++){
  struct audio *a=fixture();test_stream.pcm=variant==1?&host_pcm_late:&host_pcm_settled;
  host_dac0_bit12=true;host_bad_mmio=&host_afe[0x108/4];host_bad_mmio_mask=BIT(0);
  assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
  assert(prepare_pcm_checked()==-EIO);
  assert(!a->running_stream && !a->amp_on && !a->saved && !a->undo_count && !a->fault);
  assert(!(host_afe[DAC0/4]&DL1_ENABLE) && host_afe[0x108/4]==0);
  assert(a->failure.reg==0x108 && !strcmp(a->failure.phase,"prepare-src2-after-afe"));
  assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 }
 puts("PASS: physical PD10 extra DAC0 bit12, reserved SRC1, isolated B/C/D PCM routes and shared ownership");
}
static void test_stock_pcm_initialization(void)
{
 const u32 incoming_src2=0x0f000000,incoming_gain=0x12340000;
 const u32 incoming_sdm=0x00007f00,incoming_conn4=0x005500aa;
 const u16 failing_regs[]={0x030,0x168,0x10c,0x108};
 const u32 failing_masks[]={BIT(31),0x00007f00,0x0000ffff,0x0c000000};
 /* First execute a complete stream; then fail each new field's readback.
  * The initial SRC2/SDM bits reproduce the stale state in the PD10 logs. */
 for(size_t n=0;n<=ARRAY_SIZE(failing_regs);n++) {
  struct audio *a=fixture();
  struct snd_pcm_hw_params p={.bytes=8192};
  host_afe[0x108/4]=incoming_src2;host_afe[0x10c/4]=incoming_gain;
  host_afe[0x168/4]=incoming_sdm;host_afe[0x030/4]=incoming_conn4;
  for(size_t i=0;i<ARRAY_SIZE(host_abb);i++)host_abb[i]=0x12340000U|(u32)i;
  u32 old_abb[ARRAY_SIZE(host_abb)];
  memcpy(old_abb,host_abb,sizeof(old_abb));
  assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
  if(n) {
   host_bad_mmio=&host_afe[failing_regs[n-1]/4];host_bad_mmio_mask=failing_masks[n-1];
   assert(prepare_pcm_checked()==-EIO);
   assert(a->failure.reg==failing_regs[n-1] && !strcmp(a->failure.operation,"profile-readback"));
   assert(!a->amp_on && !a->running_stream && !a->saved && !a->undo_count && !a->fault);
  } else {
   assert(prepare_pcm_checked()==0);assert_source_pcm_route();
   assert(host_afe[0x030/4]==(incoming_conn4|BIT(31)));
   assert(a->undo_count<MAX_PROFILE_STEPS);
   assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
   assert(a->active.src2==0x83000603 && a->active.src2_gain==0xffffffff);
   assert(a->active.sdm_gain==0x1e && a->active.conn4==(incoming_conn4|BIT(31)));
   /* A separate user of another CONN4 field must survive masked undo. */
   host_afe[0x030/4]^=BIT(5);
   assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0);
   assert(pcm_sync_stop(&test_stream)==0);
  }
  assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
  assert(!a->fault && !a->amp_on && !a->undo_count && !a->saved);
  assert(host_afe[0x108/4]==incoming_src2 && host_afe[0x10c/4]==incoming_gain);
  assert(host_afe[0x168/4]==incoming_sdm);
  assert(host_afe[0x030/4]==(n?incoming_conn4:(incoming_conn4^BIT(5))));
  assert(!memcmp(old_abb,host_abb,sizeof(old_abb)));
 }
 puts("PASS: stock-informed PCM clears dirty SRC2/SDM, initializes gain/CONN4, journals full rollback and rejects each failed field");
}
static void test_source_pcm(void)
{
 struct audio *a=fixture();
 const struct snd_kcontrol_new *tone=control_named("Speaker Test Tone");
 struct snd_kcontrol kt={.private_data=a,.private_value=tone->private_value};
 struct snd_ctl_elem_value value={0};value.value.integer.value[0]=1;
 struct snd_pcm_hw_params p={.bytes=8192};
 const u32 ul_original=0xc5214567,src1_original=0x5a5a1234;
 host_afe[0x118/4]=ul_original;host_afe[0x100/4]=src1_original;
 host_afe[DAC1/4]=0xcdd4ffff;host_afe[0x108/4]=0x10000038;
 host_afe[TOP_CONTROL/4]=TONE_ENABLE; /* Must be disabled for PCM. */
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 assert(tone->put(&kt,&value)==-EBUSY);
 assert(prepare_pcm_checked()==0);assert_source_pcm_route();
 assert(host_afe[0x118/4]==ul_original && host_afe[DAC0/4]==BIT(0));
 assert(host_afe[0x100/4]==src1_original);
 size_t stage1=first_mmio_value(&host_abb[0x324/4],0xffff,0x52);
 size_t stage2=first_mmio_value(&host_abb[0x324/4],0xffff,0x57);
 size_t power=first_mmio_value(&host_abb[0x400/4],0xffff,0x102b);
 size_t conn1=first_mmio_value(&host_afe[0x024/4],BIT(27),BIT(27));
 size_t conn2=first_mmio_value(&host_afe[0x028/4],BIT(17),BIT(17));
 size_t dac=first_mmio_value(&host_afe[DAC1/4],0x0018000f,0x0008000a);
 size_t src=first_mmio_value(&host_afe[0x108/4],0xf300063b,0x83000603);
 size_t dma=first_mmio_value(&host_afe[DL1_BASE/4],~0U,(u32)a->dma);
 assert(stage1<stage2 && stage2<power && power<conn1 && conn1<conn2 &&
        conn2<dac && dac<src && src<dma && dma<SIZE_MAX);
 for(size_t i=0;i<host_mmio_count;i++){
  if(host_mmio_log[i].addr==&host_afe[TOP_CONTROL/4])assert(!(host_mmio_log[i].value&TONE_ENABLE));
  if(host_mmio_log[i].addr==&host_afe[DAC0/4])assert(!(host_mmio_log[i].value&BIT(1)));
  assert(host_mmio_log[i].addr!=&host_afe[0x118/4]);
  assert(host_mmio_log[i].addr!=&host_afe[0x100/4]);
 }
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);assert_source_pcm_route();
 assert(tone->put(&kt,&value)==-EBUSY && a->running_stream);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0 && pcm_sync_stop(&test_stream)==0);
 assert(tone->put(&kt,&value)==-EBUSY); /* Open PCM still owns the path after STOP. */
 assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 assert(host_afe[0x118/4]==ul_original && host_afe[0x100/4]==src1_original);
 assert(tone->put(&kt,&value)==1);
 assert(!a->stream && !a->amp_on && !a->running_stream && !a->fault);
 assert(host_afe[0x118/4]==ul_original && host_afe[0x100/4]==src1_original);
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 assert(prepare_pcm_checked()==0);assert_source_pcm_route();
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);assert_source_pcm_route();
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0 && pcm_sync_stop(&test_stream)==0);
 assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 assert(host_afe[0x118/4]==ul_original && host_afe[0x100/4]==src1_original);
 puts("PASS: actual source PCM routing/master/stereo/SRC/unmute order, tone-off playback and PCM->STOP/close->tone->PCM ownership");

 a=fixture();host_afe[0x118/4]=ul_original;
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 host_bad_mmio=&host_afe[0x028/4];host_bad_mmio_mask=BIT(17);
 assert(prepare_pcm_checked()==-EIO);
 assert(!a->amp_on && !a->running_stream && !a->saved && !a->undo_count);
 assert(!host_afe[0x024/4] && !host_afe[0x028/4] && !host_afe[DAC0/4]);
 assert(host_afe[0x118/4]==ul_original && !(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
 puts("PASS: actual source PCM route readback failure rolls back before amplifier/DMA activation without touching tone-only register");
}
#endif
static void test_source_tone(void)
{
 struct audio *a=fixture();
 const struct snd_kcontrol_new *tone=control_named("Speaker Test Tone");
 const struct snd_kcontrol_new *ready=control_named("PCM Playback Ready");
 struct snd_kcontrol kt={.private_data=a,.private_value=tone->private_value};
 struct snd_kcontrol kr={.private_data=a,.private_value=ready->private_value};
 struct snd_ctl_elem_value value={0};struct snd_ctl_elem_info info={0};
 assert(ready->get(&kr,&value)==0 && value.value.integer.value[0]==PD10_AUDIO_SOURCE_PCM_READY);
 assert(!ready->put);assert(tone->info(&kt,&info)==0 && info.type==SNDRV_CTL_ELEM_TYPE_BOOLEAN);
 assert(tone->get(&kt,&value)==0 && value.value.integer.value[0]==0);
 value.value.integer.value[0]=2;assert(tone->put(&kt,&value)==-EINVAL);
 value.value.integer.value[0]=1;a->stream=&test_stream;
 assert(tone->put(&kt,&value)==-EBUSY);a->stream=NULL;
 a->running_stream=&test_stream;assert(tone->put(&kt,&value)==-EBUSY);a->running_stream=NULL;
 a->saved=true;assert(tone->put(&kt,&value)==-EBUSY);a->saved=false;
 assert(!a->amp_on && !host_pmic_count);
 /* Each register starts with distinct content, including nonzero upper
  * halfwords, so a rollback to an intermediate CON9 value cannot pass. */
 for(size_t i=0;i<ARRAY_SIZE(host_abb);i++)host_abb[i]=0xa53c0000U|(u32)i;
 for(size_t i=0;i<ARRAY_SIZE(host_afe);i++)host_afe[i]=0x20800000U|(u32)i;
 host_afe[DAC0/4]=host_afe[IRQ_CON/4]=host_afe[DL1_CUR/4]=0;
 host_afe[0x100/4]|=1; /* Reserved AFE+0x100 is never owned. */
 host_dac0_bit12=true;
 u32 old_abb[ARRAY_SIZE(host_abb)],old_afe[ARRAY_SIZE(host_afe)];
 memcpy(old_abb,host_abb,sizeof(old_abb));memcpy(old_afe,host_afe,sizeof(old_afe));
 u64 before=host_ns;assert(tone->put(&kt,&value)>=0);
 assert(host_ns-before>=500*NSEC_PER_MSEC);
 assert(!a->running_stream && !a->amp_on && !a->saved && !a->profile_on);
 assert(a->active.mode==AUDIO_ACTIVE_TONE && a->active.amp_on && !a->active.buffer_bytes);
 assert(a->active.top_control&TONE_ENABLE && (a->active.dac0&DL1_ENABLE)==BIT(0));
 assert(a->active.last_ns-a->active.first_ns==TEST_TONE_MS*NSEC_PER_MSEC);
 assert(!a->active.polls && !a->active.moving_polls && !a->active.observed_bytes && !a->active.xruns);
 assert(!(host_afe[DAC0/4]&DL1_ENABLE) && !(host_afe[0x200/4]&BIT(30)));
 assert(host_afe[DAC0/4]&BIT(12));
 for(size_t i=0;i<ARRAY_SIZE(pd10_source_analog);i++){
  const struct pd10_audio_step *s=&pd10_source_analog[i];
  assert((host_abb[s->offset/4]&s->mask)==(old_abb[s->offset/4]&s->mask));
 }
 for(size_t i=0;i<ARRAY_SIZE(pd10_source_tone);i++){
  const struct pd10_audio_step *s=&pd10_source_tone[i];
  u32 *now=s->bank==PD10_AUDIO_BANK_AFE?host_afe:host_abb;
  u32 *old=s->bank==PD10_AUDIO_BANK_AFE?old_afe:old_abb;
  assert((now[s->offset/4]&s->mask)==(old[s->offset/4]&s->mask));
 }
 size_t first=SIZE_MAX,second=SIZE_MAX;
 for(size_t i=0;i<host_mmio_count;i++)if(host_mmio_log[i].addr==&host_abb[0x324/4]){
  if((host_mmio_log[i].value&0xffff)==0x52 && first==SIZE_MAX)first=i;
  if((host_mmio_log[i].value&0xffff)==0x57 && second==SIZE_MAX)second=i;
 }
 assert(first<second && second<SIZE_MAX);
 assert(host_abb[0x324/4]==old_abb[0x324/4]);assert_speaker_masks();
 assert(host_afe[0x100/4]==old_afe[0x100/4]);
#if !PD10_AUDIO_SOURCE_PCM_READY
 assert(pcm_open(&test_stream)<0 && !a->stream);
#endif
 puts("PASS: source tone executes actual ordered steps for bounded interval, restores repeated register and preserves unsaved SRC1");

 a=fixture();tone=control_named("Speaker Test Tone");kt.private_data=a;kt.private_value=tone->private_value;
 value.value.integer.value[0]=1;host_bad_mmio=&host_abb[0x304/4];host_bad_mmio_mask=0xffff;
 assert(tone->put(&kt,&value)<0);
 assert(!a->amp_on && !a->running_stream && !(host_pmic[0x46]&1) && !(host_pmic[0x4c]&1));
 puts("PASS: source tone readback fault prevents amplifier enable and unwinds the actual sequence");
}
#endif
#if PD10_AUDIO_PROFILE_SOURCE && PD10_AUDIO_SOURCE_PCM_READY
static struct audio *transport_fixture(unsigned int device)
{
 reset_host();host_transport=true;
 assert(probe(&test_device)==0 && host_card && host_irq_handler);
 struct audio *a=host_card->private_data;
 test_stream.private_data=a;test_stream.pcm=&host_pcm_transport[device-3];
 assert(test_stream.pcm->device==(int)device && host_clocks_enabled==1 && !host_irq_enabled);
 struct snd_pcm_hw_params p={.bytes=8192};
 assert(pcm_open(&test_stream)==0 && pcm_hw_params(&test_stream,&p)==0);
 return a;
}
static void transport_cleanup(struct audio *a)
{
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_STOP)==0);
 assert(pcm_sync_stop(&test_stream)==0);
 assert(pcm_hw_free(&test_stream)==0);
 assert(pcm_close(&test_stream)==0);
 assert(!a->fault && !a->running_stream && !a->amp_on && !a->sram_clocks_on);
 assert(!host_irq_enabled && host_clocks_enabled==1);
}
static void reprepare_during_copy(void)
{
 assert(prepare_pcm_checked()==0);
}
static void test_transport(void)
{
 struct audio *a=transport_fixture(3);
 assert(prepare_pcm_checked()==0);
 assert(host_afe[DL1_BASE/4]==AUDIO_SRAM_PA && host_afe[DL1_END/4]==AUDIO_SRAM_PA+8191);
 assert(host_clocks_enabled==2 && host_sram[2048]==0xa5a5a5a5U);
 u32 sample=0x1234fedc;
 /* Linux 5.19 calls copy_user(0, byte_offset, byte_count) before start
  * threshold triggers PCM. A partial write need only align to a frame. */
 assert(!a->running_stream && a->active.mode==AUDIO_ACTIVE_NONE);
 assert(sram_ops.copy_user(&test_stream,0,4,&sample,4)==0 && host_sram[1]==sample);
 assert(sram_ops.copy_user(&test_stream,0,0,&sample,4)==0 && host_sram[0]==sample);
 assert(a->active.copy_calls==2 && a->active.copy_prestart_bytes==8);
 u32 full_period[512]={0x44332211};
 struct snd_pcm_substream wrong=test_stream;
 assert(sram_ops.copy_user(&wrong,0,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"stream-owner"));
 a->sram_clocks_on=false;
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"clocks-off"));
 a->sram_clocks_on=true;
 a->fault=true;
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"fault"));
 a->fault=false;
 test_runtime.dma_bytes=4096;
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"dma-bytes"));
 test_runtime.dma_bytes=8192;
 assert(sram_ops.copy_user(&test_stream,1,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"channel"));
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==0);
 assert(!a->active.copy_error && a->active.copy_prestart_bytes==2056);
 assert(sram_copy_kernel(&test_stream,-1,8188,&sample,4)==0 && host_sram[2047]==sample);
 assert(sram_copy_kernel(&test_stream,-1,8192,&sample,4)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"length"));
 assert(sram_copy_kernel(&test_stream,-1,8196,&sample,4)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"offset"));
 assert(sram_copy_kernel(&test_stream,-1,2,&sample,4)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"alignment"));
 host_copy_fault=true;
 assert(sram_copy_user(&test_stream,-1,4,&sample,4)==-EFAULT && host_sram[1]==0);
 host_copy_fault=false;
 assert(sram_fill_silence(&test_stream,-1,8188,4)==0 && host_sram[2047]==0);
 host_copy_interleave=reprepare_during_copy;
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==-EINVAL);
 assert(!strcmp(a->active.copy_error,"prepare-changed"));
 assert(!a->active.copy_prestart_bytes && !host_sram[0]);
 host_copy_interleave=NULL;
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==0);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,2048,12000);assert(host_elapsed==1 && !host_xruns);
 transport_cleanup(a);

 a=transport_fixture(3);host_smi_switch=BIT(2);
 assert(prepare_pcm_checked()==-EBUSY && !a->running_stream && !a->amp_on);
 assert(host_sram[0]==0xa5a5a5a5U && host_clocks_enabled==1);
 assert(host_smi_switch==BIT(2));
 assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);

 for(unsigned int device=4;device<=5;device++) {
  a=transport_fixture(device);
  host_afe[IRQ_CON/4]=0x10000;host_afe[IRQ_CNT1/4]=1234;
  assert(prepare_pcm_checked()==0 && host_irq_enabled);
  assert(host_afe[IRQ_CNT1/4]==512 && !(host_afe[IRQ_CON/4]&IRQ1_ON));
  if(device==5){
   u32 frames[512]={0x1234fedc};
   assert(!(host_afe[DAC0/4]&BIT(1)) && !host_elapsed);
   assert(sram_ops.copy_user(&test_stream,0,frames_to_bytes(test_stream.runtime,0),
                            frames,frames_to_bytes(test_stream.runtime,512))==0);
   assert(host_sram[0]==frames[0] && a->active.copy_prestart_bytes==2048);
  }
  assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
  assert(host_afe[IRQ_CON/4]&IRQ1_ON);
  assert(a->poll.pending && a->poll.expires==host_ns+PD10_POLL_NS && a->active.timer_arms==1);
  tick_cursor(a,2048,12000);assert(host_elapsed==0 && !host_xruns);
  host_afe[IRQ_STATUS/4]=IRQ1_ON|BIT(3);
  assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED);
  assert(host_afe[IRQ_STATUS/4]==BIT(3));
  assert(host_elapsed==1 && !host_xruns && a->irq_count==1);
  assert(a->active.irq_calls==1 && a->active.timer_calls==1);
  tick_cursor(a,2048,10000);assert(host_elapsed==1 && a->active.timer_calls==2);
  /* ACKed AFE IRQ1 must report a period even with stale/invalid CUR and
   * no timer callback or workqueue dispatch. The position comes from CNT1. */
  for(unsigned irq=2;irq<=5;irq++){
   host_advance_us(10667);
   if(irq==3)host_afe[DL1_CUR/4]=0;
   host_afe[IRQ_STATUS/4]=IRQ1_ON;
   assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED);
   assert(host_elapsed==irq && a->active.period_elapsed==irq && !host_xruns);
   assert(pcm_pointer(&test_stream)==(irq*512)%2048);
  }
  assert(a->active.irq_bytes==5*2048 && a->active.invalid_polls && !a->active.work_calls);
  assert(a->active.observed_bytes==2048 && a->active.timer_calls==2);
  transport_cleanup(a);
  assert(host_afe[IRQ_CON/4]==0x10000 && host_afe[IRQ_CNT1/4]==1234);
  assert(!a->poll.pending && a->active.work_queued==1 &&
         a->active.work_cancelled==1 && !a->active.work_calls);
  if(device==5)assert(sram_ops.copy_user(&test_stream,0,0,&sample,4)==-EINVAL);
 }
 a=transport_fixture(4);assert(prepare_pcm_checked()==0);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 host_advance_us(10667);
 host_afe[DL1_CUR/4]=0;host_afe[IRQ_STATUS/4]=IRQ1_ON;
 assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED);
 assert(host_elapsed==1 && a->active.period_elapsed==1 && !host_xruns);
 assert(!a->active.timer_calls && !a->active.work_calls && pcm_pointer(&test_stream)==512);
 transport_cleanup(a);

 a=transport_fixture(5);assert(prepare_pcm_checked()==0);
 assert(sram_ops.copy_user(&test_stream,0,0,full_period,2048)==0);
 assert(a->prepared_stream==&test_stream && !a->running_stream);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 host_period_callback=stop_in_elapsed;
 host_advance_us(10667);
 host_afe[IRQ_STATUS/4]=IRQ1_ON;
 assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED);
 assert(!host_irq_enabled && !a->running_stream && a->active.irq_periods==1);
 assert(a->active.irq_bytes==2048 && a->active.period_elapsed==1 && !a->active.timer_calls);
 assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED && host_elapsed==1);
 assert(!host_irq_syncs);
 assert(pcm_sync_stop(&test_stream)==0 && host_irq_syncs==1);
 assert(pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 assert(host_irq_syncs==2 && !a->prepared_stream && !a->stream && !a->poll.pending);

 a=transport_fixture(4);assert(prepare_pcm_checked()==0);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 tick_cursor(a,2048,60000);assert(host_xruns==1 && !a->running_stream && !host_irq_enabled);
 assert(pcm_sync_stop(&test_stream)==0 && pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 a=transport_fixture(5);assert(prepare_pcm_checked()==0);
 assert(pcm_trigger(&test_stream,SNDRV_PCM_TRIGGER_START)==0);
 host_irq_stuck=true;host_afe[IRQ_STATUS/4]=IRQ1_ON;
 assert(host_irq_handler(123,host_irq_data)==IRQ_HANDLED && !host_irq_enabled);
 assert(host_xruns==1 && !a->running_stream && a->irq_failed && !a->poll.pending);
 host_irq_stuck=false;
 assert(pcm_sync_stop(&test_stream)==0 && pcm_hw_free(&test_stream)==0 && pcm_close(&test_stream)==0);
 puts("PASS: SYSRAM ownership, guarded copy, DMA pointer, IRQ1 event, watchdog, storm mask, restoration");
}
#endif

int main(void)
{
 setvbuf(stdout,NULL,_IONBF,0);
#if !PD10_AUDIO_PROFILE_SOURCE || PD10_AUDIO_SOURCE_PCM_READY
 test_constraint_lifecycle();
#endif
 test_pmic();test_amp();test_gain();test_step_executor();
 test_diagnostics();
#if PD10_AUDIO_PROFILE_SOURCE
 test_source_tone();
#if PD10_AUDIO_SOURCE_PCM_READY
 test_source_pcm();test_stock_pcm_initialization();test_pd10_live_variants();test_transport();
#endif
#endif
#if !PD10_AUDIO_PROFILE_SOURCE || PD10_AUDIO_SOURCE_PCM_READY
 test_pcm_parameters();test_prepare();test_start_stop();
 test_periods();test_callback_dispatch();test_active_diagnostics();test_unconfirmed_stop();test_probe_errors();
#endif
 reset_host();
 puts("PASS: actual production audio-driver C executed on host doubles; hardware sound remains unmeasured");
 return 0;
}
