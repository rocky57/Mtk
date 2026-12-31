/* SPDX-License-Identifier: GPL-2.0-only */
/* Test doubles for compiling the production audio driver on a host.  They
 * model API contracts and injected failures; they do not model analogue sound. */
#ifndef PD10_AUDIO_HOST_H
#define PD10_AUDIO_HOST_H
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/types.h>
#include <time.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;
typedef uint64_t dma_addr_t;
typedef unsigned long snd_pcm_uframes_t;
typedef unsigned long ktime_t;
typedef int irqreturn_t;
#define IRQ_HANDLED 1
#define IRQF_TRIGGER_LOW 8U
#define IRQF_NO_AUTOEN 1U
#define __iomem
#define __user
#define BIT(n) (1U << (n))
#define GENMASK(h,l) ((~0U << (l)) & (~0U >> (31-(h))))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define lower_32_bits(v) ((u32)(v))
#define upper_32_bits(v) ((u32)((u64)(v)>>32))
#define DMA_BIT_MASK(n) ((1ULL << (n)) - 1)
#define container_of(p,t,m) ((t *)((char *)(p)-offsetof(t,m)))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#define min_t(t,a,b) min((t)(a),(t)(b))
#define max_t(t,a,b) max((t)(a),(t)(b))
#define clamp(v,l,h) min(max((v),(l)),(h))
#define DIV_ROUND_UP(n,d) (((n)+(d)-1)/(d))
#define GFP_KERNEL 0
#define THIS_MODULE NULL
#define EPROBE_DEFER 517
#define IS_ERR(p) ((uintptr_t)(p)>=(uintptr_t)-4095)
#define PTR_ERR(p) ((int)(intptr_t)(p))
#define ERR_PTR(v) ((void *)(intptr_t)(v))
#define READ_ONCE(v) (v)
#define WRITE_ONCE(v,x) ((v)=(x))
#define HZ 100
#define NSEC_PER_SEC 1000000000ULL
#define NSEC_PER_MSEC 1000000ULL
#define NSEC_PER_USEC 1000ULL
#define USEC_PER_SEC 1000000UL
#define MSEC_PER_SEC 1000UL
#define SNDRV_PCM_INFO_INTERLEAVED 1
#define SNDRV_PCM_INFO_BLOCK_TRANSFER 2
#define SNDRV_PCM_FMTBIT_S16_LE 4
#define SNDRV_PCM_RATE_44100 8
#define SNDRV_PCM_RATE_48000 16
#define SNDRV_PCM_RATE_16000 32
#define SNDRV_PCM_HW_PARAM_BUFFER_BYTES 1
#define SNDRV_PCM_HW_PARAM_PERIOD_BYTES 2
#define SNDRV_PCM_HW_PARAM_PERIODS 3
#define SNDRV_PCM_TRIGGER_START 1
#define SNDRV_PCM_TRIGGER_STOP 2
#define SNDRV_PCM_TRIGGER_SUSPEND 3
#define SNDRV_PCM_TRIGGER_RESUME 4
#define SNDRV_PCM_STREAM_PLAYBACK 0
#define SNDRV_PCM_STREAM_CAPTURE 1
#define HRTIMER_MODE_REL 1
#define SNDRV_PCM_POS_XRUN ((snd_pcm_uframes_t)-1)
#define SNDRV_DMA_TYPE_DEV 1
#define SNDRV_CTL_ELEM_TYPE_INTEGER 2
#define SNDRV_CTL_ELEM_TYPE_BOOLEAN 1
#define SNDRV_CTL_ELEM_IFACE_MIXER 2
#define SNDRV_CTL_ELEM_ACCESS_READ 1
#define SNDRV_CTL_ELEM_ACCESS_READWRITE 3
#define SNDRV_CTL_ELEM_ACCESS_TLV_READ 16
#define DECLARE_TLV_DB_SCALE(name,min,step,mute) unsigned int name[]={min,step,mute}
#define dev_err(d,...) ((void)(d))
#define dev_warn(d,...) ((void)(d))
#define dev_info(d,...) ((void)(d))
#define dev_dbg(d,...) ((void)(d))
#define dev_err_probe(d,e,...) ((void)(d),(e))
#define MODULE_DEVICE_TABLE(t,n)
#define MODULE_INFO(t,v)
#define MODULE_LICENSE(n)
#define MODULE_PARM_DESC(n,d)
#define module_param_named(n,v,t,m)
#define module_param(v,t,m)
#define module_platform_driver(n)

struct device_node { int dummy; };
struct device { struct device_node *of_node; void *drvdata; };
struct attribute { int dummy; };
struct device_attribute { struct attribute attr; };
struct attribute_group { struct attribute **attrs; };
#define DEVICE_ATTR_RO(name) struct device_attribute dev_attr_##name
static int __attribute__((format(printf,2,3))) sysfs_emit(char *buf, const char *format, ...)
{
 va_list ap;va_start(ap,format);int n=vsnprintf(buf,4096,format,ap);va_end(ap);
 assert(n>=0 && n<4096);return n;
}
static void *dev_get_drvdata(struct device *d) { return d->drvdata; }
static int devm_device_add_group(struct device *d,const struct attribute_group *g)
{ assert(d->drvdata && g && g->attrs);return 0; }
struct platform_device { struct device dev; void *drvdata; };
struct clk_bulk_data { int dummy; };
struct i2c_adapter { int dummy; };
struct i2c_msg { u16 addr,flags,len; u8 *buf; };
#define I2C_M_RD 1
struct snd_dma_buffer {
 struct { int type; struct device *dev; } dev;
 void *area; dma_addr_t addr; size_t bytes;
};
struct snd_pcm_hardware {
 unsigned int info,formats,rates,rate_min,rate_max,channels_min,channels_max;
 size_t buffer_bytes_max,period_bytes_min,period_bytes_max;
 unsigned int periods_min,periods_max;
};
struct snd_pcm_runtime {
 struct snd_pcm_hardware hw;
 void *dma_area; dma_addr_t dma_addr; size_t dma_bytes;
 snd_pcm_uframes_t period_size,buffer_size;
 unsigned int channels,rate;
 bool periods_integer;
};
struct snd_pcm;
struct snd_pcm_substream { struct snd_pcm_runtime *runtime; void *private_data; struct snd_pcm *pcm; };
struct snd_pcm_hw_params { size_t bytes; };
struct snd_pcm_ops {
 int (*open)(struct snd_pcm_substream *);
 int (*close)(struct snd_pcm_substream *);
 int (*ioctl)(struct snd_pcm_substream *,unsigned int,void *);
 int (*hw_params)(struct snd_pcm_substream *,struct snd_pcm_hw_params *);
 int (*hw_free)(struct snd_pcm_substream *);
 int (*prepare)(struct snd_pcm_substream *);
 int (*trigger)(struct snd_pcm_substream *,int);
 int (*sync_stop)(struct snd_pcm_substream *);
 int (*ack)(struct snd_pcm_substream *);
 snd_pcm_uframes_t (*pointer)(struct snd_pcm_substream *);
 int (*copy_user)(struct snd_pcm_substream *,int,unsigned long,void *,unsigned long);
 int (*copy_kernel)(struct snd_pcm_substream *,int,unsigned long,void *,unsigned long);
 int (*fill_silence)(struct snd_pcm_substream *,int,unsigned long,unsigned long);
};
struct snd_card {
 void *private_data;
 char driver[32],shortname[32],longname[80];
 void (*private_free)(struct snd_card *);
};
struct snd_pcm { void *private_data; const struct snd_pcm_ops *ops; int device; };
struct snd_kcontrol { void *private_data; unsigned long private_value; };
struct snd_ctl_elem_info {
 unsigned int type,count;
 union { struct { long min,max,step; } integer; } value;
};
struct snd_ctl_elem_value { union { struct { long value[128]; } integer; } value; };
struct snd_kcontrol_new {
 unsigned int iface,index,access;
 const char *name;
 int (*info)(struct snd_kcontrol *,struct snd_ctl_elem_info *);
 int (*get)(struct snd_kcontrol *,struct snd_ctl_elem_value *);
 int (*put)(struct snd_kcontrol *,struct snd_ctl_elem_value *);
 union { const unsigned int *p; } tlv;
 unsigned long private_value;
};
struct of_device_id { const char *compatible; };
struct platform_driver {
 int (*probe)(struct platform_device *);
 void (*shutdown)(struct platform_device *);
 struct { const char *name; const struct of_device_id *of_match_table;
          bool suppress_bind_attrs; } driver;
};

static unsigned long jiffies;
static unsigned long host_ns;
static int host_spin_depth,host_mutex_depth;
typedef struct { bool locked; } spinlock_t;
struct mutex { bool locked; };
static void spin_lock_init(spinlock_t *l) { l->locked=false; }
static void host_spin_lock(spinlock_t *l) {
 assert(!l->locked);l->locked=true;host_spin_depth++;
}
static void host_spin_unlock(spinlock_t *l) {
 assert(l->locked);l->locked=false;host_spin_depth--;
}
#define spin_lock(l) host_spin_lock(l)
#define spin_unlock(l) host_spin_unlock(l)
#define spin_lock_irqsave(l,f) do {(f)=0;host_spin_lock(l);}while(0)
#define spin_unlock_irqrestore(l,f) do {(void)(f);host_spin_unlock(l);}while(0)
static void mutex_init(struct mutex *m) { m->locked=false; }
static void mutex_lock(struct mutex *m) {
 assert(!host_spin_depth && !m->locked);m->locked=true;host_mutex_depth++;
}
static void mutex_unlock(struct mutex *m) {
 assert(m->locked);m->locked=false;host_mutex_depth--;
}
static unsigned long msecs_to_jiffies(unsigned int ms) { return DIV_ROUND_UP(ms*HZ,1000); }
static unsigned long usecs_to_jiffies(unsigned int us) { return DIV_ROUND_UP(us*HZ,1000000); }
static unsigned int jiffies_to_msecs(unsigned long t) { return t*1000/HZ; }
static unsigned int jiffies_to_usecs(unsigned long t) { return t*1000000/HZ; }
static u64 jiffies_to_nsecs(unsigned long t) { return t*NSEC_PER_SEC/HZ; }
#define time_after(a,b) ((long)((b)-(a))<0)
#define time_after_eq(a,b) ((long)((a)-(b))>=0)
static u64 ktime_get_ns(void) { return host_ns; }
static u64 ktime_get_mono_fast_ns(void) { return host_ns; }
static ktime_t ktime_get(void) { return host_ns; }
static s64 ktime_to_ns(ktime_t t) { return t; }
static ktime_t ktime_sub(ktime_t a,ktime_t b) { return a-b; }
static u64 div_u64(u64 n,u32 d) { assert(d);return n/d; }
static u64 div64_u64(u64 n,u64 d) { assert(d);return n/d; }
static u64 mul_u64_u64_div_u64(u64 a,u64 b,u64 div) { assert(div);return (unsigned __int128)a*b/div; }
static void host_advance_us(unsigned long us) {
 host_ns+=us*1000;jiffies=host_ns/(NSEC_PER_SEC/HZ);
}

struct work_struct { void (*func)(struct work_struct *); bool pending; };
#define INIT_WORK(w,f) do {(w)->func=(f);(w)->pending=false;}while(0)
static bool schedule_work(struct work_struct *w) {
 bool old=w->pending;w->pending=true;return !old;
}
struct workqueue_struct { unsigned int dummy; };
static struct workqueue_struct host_unbound_wq;
#define system_unbound_wq (&host_unbound_wq)
static bool queue_work(struct workqueue_struct *queue,struct work_struct *work) {
 assert(queue==system_unbound_wq);return schedule_work(work);
}
enum hrtimer_restart { HRTIMER_NORESTART, HRTIMER_RESTART };
#define HRTIMER_MODE_ABS 0
struct hrtimer {
 enum hrtimer_restart (*function)(struct hrtimer *);
 bool pending, active;
 ktime_t expires;
};
static ktime_t ns_to_ktime(u64 ns) { return ns; }
static ktime_t ktime_add_ns(ktime_t time,u64 ns) { return time+ns; }
static ktime_t hrtimer_get_expires(const struct hrtimer *t) { return t->expires; }
static void hrtimer_init(struct hrtimer *t,int clock,int mode) {
 assert(clock==CLOCK_MONOTONIC && (mode==HRTIMER_MODE_ABS||mode==HRTIMER_MODE_REL));memset(t,0,sizeof(*t));
}
static void hrtimer_start(struct hrtimer *t,ktime_t expires,int mode) {
 assert((mode==HRTIMER_MODE_ABS&&expires>host_ns)||(mode==HRTIMER_MODE_REL&&expires>0));
 t->expires=(mode==HRTIMER_MODE_REL)?(host_ns+expires):expires;t->pending=true;
}
static int hrtimer_try_to_cancel(struct hrtimer *t) {
 if(t->active)return -1;
 bool old=t->pending;t->pending=false;return old;
}
static int hrtimer_cancel(struct hrtimer *t) {
 assert(!host_spin_depth && !t->active);return hrtimer_try_to_cancel(t);
}
static u64 hrtimer_forward_now(struct hrtimer *t,ktime_t interval) {
 assert(t->active && host_ns>=t->expires);
 u64 steps=(host_ns-t->expires)/interval+1;t->expires+=steps*interval;return steps;
}
static void host_run_timer(struct hrtimer *t) {
 assert(t->pending && !t->active && host_ns>=t->expires);
 t->pending=false;t->active=true;t->pending=t->function(t)==HRTIMER_RESTART;t->active=false;
}
static bool cancel_work_sync(struct work_struct *w) {
 assert(!host_spin_depth);bool old=w->pending;w->pending=false;return old;
}
static bool flush_work(struct work_struct *w) {
 assert(!host_spin_depth);bool old=w->pending;
 if(old){w->pending=false;w->func(w);}return old;
}
static void host_run_work(struct work_struct *w) {
 assert(w->pending);w->pending=false;w->func(w);
}

static u32 host_afe[1024],host_abb[1024],host_pll,host_larb;
static u32 host_sram[0x7800/4],host_smi_switch;
static bool host_transport,host_irq_enabled,host_copy_fault,host_irq_stuck;
static void (*host_copy_interleave)(void);
static irqreturn_t (*host_irq_handler)(int,void *);
static void *host_irq_data;
static void *host_bad_mmio;
static u32 host_bad_mmio_mask;
static unsigned long host_bad_mmio_at;
static bool host_move_on_sleep;
static bool host_tone_stop_stuck;
static void *host_delayed_mmio;
static u32 host_delayed_value;
static u64 host_delayed_until_ns;
static bool host_require_pcm_before_amp,host_afe_enable_seen,host_afe_enable_readback,host_dac0_bit12;
static u32 host_expected_dma_base,host_expected_dma_end;
static u64 host_afe_enable_ns;
static struct { void *addr; u32 old,value; u64 when; } host_mmio_log[4096];
static size_t host_mmio_count,host_abb_reads;
static u32 readl(const void *p) {
 if((uintptr_t)p>=(uintptr_t)host_abb &&
    (uintptr_t)p<(uintptr_t)host_abb+sizeof(host_abb))host_abb_reads++;
 if(p==host_delayed_mmio && host_delayed_until_ns && host_ns>=host_delayed_until_ns) {
  *(u32 *)host_delayed_mmio=host_delayed_value;host_delayed_until_ns=0;
 }
 u32 value=*(const u32 *)p;
 if(p==&host_afe[0x010/4] && host_afe_enable_seen && (value&3U)==BIT(0))host_afe_enable_readback=true;
 return value;
}
static void writel(u32 v,void *p) {
 u32 old=*(u32 *)p;
 assert(host_mmio_count<ARRAY_SIZE(host_mmio_log));
 host_mmio_log[host_mmio_count].addr=p;
 host_mmio_log[host_mmio_count].old=*(u32 *)p;
 host_mmio_log[host_mmio_count].when=host_ns;
 host_mmio_log[host_mmio_count++].value=v;
 if(p==host_bad_mmio && (!host_bad_mmio_at || host_mmio_count==host_bad_mmio_at))
  v=(v&~host_bad_mmio_mask)|(*(u32 *)p&host_bad_mmio_mask);
 if(host_tone_stop_stuck && p==&host_afe[0x200/4] && (old&BIT(30)) && !(v&BIT(30)))v|=BIT(30);
 if(p==host_delayed_mmio) {
  host_delayed_value=v;host_delayed_until_ns=host_ns+100*NSEC_PER_USEC;v=old;
 }
 if(host_dac0_bit12 && p==&host_afe[0x010/4] && (v&BIT(0)))v|=BIT(12);
 *(u32 *)p=v;
 if(p==&host_afe[0x3a8/4] && !host_irq_stuck)host_afe[0x3a4/4]&=~v;
 if(p==&host_afe[0x010/4] && !(old&BIT(0)) && (v&3U)==BIT(0)){
  host_afe_enable_seen=true;host_afe_enable_readback=false;host_afe_enable_ns=host_ns;
 }
}
static void dma_wmb(void) { }
static void wmb(void) { }
static void memset_io(void *p,int v,size_t n) { memset(p,v,n); }
static void memcpy_toio(void *p,const void *q,size_t n) { memcpy(p,q,n); }
static unsigned long copy_from_user(void *p,const void *q,unsigned long n) {
 if(host_copy_fault)return n;
 assert(!host_spin_depth);
 memcpy(p,q,n);
 if(host_copy_interleave)host_copy_interleave();
 return 0;
}
static void msleep(unsigned int ms) {
 assert(!host_spin_depth);host_advance_us(ms*1000);
 if(host_move_on_sleep)host_afe[0x44/4]+=4;
}
static void usleep_range(unsigned long lo,unsigned long hi) {
 assert(!host_spin_depth && hi>=lo);host_advance_us(lo);
}
static void udelay(unsigned long us) { host_advance_us(us); }

static struct i2c_adapter host_i2c;
static u8 host_pmic[256];
static int host_i2c_calls,host_i2c_fail_at,host_i2c_short_at,host_i2c_fail_reg=-1;
static int host_i2c_bad_read_reg=-1,host_i2c_bad_read_after;
static struct { u8 reg,old,value; } host_pmic_log[4096];
static size_t host_pmic_count;
static int i2c_transfer(struct i2c_adapter *a,struct i2c_msg *m,int n) {
 assert(!host_spin_depth && a==&host_i2c && (n==1||n==2));
 assert(m[0].addr==0x61);host_i2c_calls++;
 if(host_i2c_calls==host_i2c_fail_at)return -EREMOTEIO;
 if(host_i2c_calls==host_i2c_short_at)return n-1;
 if(m[0].buf[0]==host_i2c_fail_reg)return -EREMOTEIO;
 if(n==2){
  assert(m[0].len==1 && m[1].len==1 && m[1].addr==0x61 && m[1].flags==I2C_M_RD);
  m[1].buf[0]=host_pmic[m[0].buf[0]];
  if(m[0].buf[0]==host_i2c_bad_read_reg && host_i2c_calls>=host_i2c_bad_read_after)
   m[1].buf[0]^=1;
 }else{
  assert(m[0].len==2 && !m[0].flags);
  if(host_require_pcm_before_amp && (m[0].buf[0]==0x46 || m[0].buf[0]==0x4c) && (m[0].buf[1]&1)){
   assert(host_afe_enable_seen && host_afe_enable_readback);
   assert(host_ns-host_afe_enable_ns>=150*NSEC_PER_USEC);
   assert((host_afe[0x010/4]&3U)==BIT(0)); /* AFE ready, DL1 DMA still off. */
   assert(host_afe[0x040/4]==host_expected_dma_base && host_afe[0x048/4]==host_expected_dma_end);
  }
  assert(host_pmic_count<ARRAY_SIZE(host_pmic_log));
  host_pmic_log[host_pmic_count].reg=m[0].buf[0];
  host_pmic_log[host_pmic_count].old=host_pmic[m[0].buf[0]];
  host_pmic_log[host_pmic_count++].value=m[0].buf[1];
  host_pmic[m[0].buf[0]]=m[0].buf[1];
 }return n;
}

static unsigned int host_elapsed,host_xruns;
static int host_constraint_fail,host_integer_constraint_fail;
static void *snd_pcm_substream_chip(struct snd_pcm_substream *s) { return s->private_data; }
static size_t frames_to_bytes(struct snd_pcm_runtime *r,snd_pcm_uframes_t n) {
 return n*r->channels*2;
}
static snd_pcm_uframes_t bytes_to_frames(struct snd_pcm_runtime *r,size_t n) {
 assert(r->channels);return n/(r->channels*2);
}
static size_t params_buffer_bytes(struct snd_pcm_hw_params *p) { return p->bytes; }
static void snd_pcm_set_runtime_buffer(struct snd_pcm_substream *s,struct snd_dma_buffer *b) {
 s->runtime->dma_area=b?b->area:NULL;s->runtime->dma_addr=b?b->addr:0;
 s->runtime->dma_bytes=b?b->bytes:0;
}
static int snd_pcm_hw_constraint_step(struct snd_pcm_runtime *r,unsigned int c,int p,unsigned int st) {
 assert(st==32);return host_constraint_fail;
}
static int snd_pcm_hw_constraint_integer(struct snd_pcm_runtime *r,int p) {
 /* Linux 5.19 snd_interval_setinteger(): a newly applied constraint is +1,
  * an unchanged constraint is 0, and a failure is negative. */
 assert(p==SNDRV_PCM_HW_PARAM_PERIODS);
 if(host_integer_constraint_fail)return host_integer_constraint_fail;
 if(r->periods_integer)return 0;
 r->periods_integer=true;return 1;
}
static void (*host_period_callback)(struct snd_pcm_substream *);
static void snd_pcm_period_elapsed(struct snd_pcm_substream *s) {
 assert(s && !host_spin_depth);host_elapsed++;
 if(host_period_callback)host_period_callback(s);
}
static void snd_pcm_stop_xrun(struct snd_pcm_substream *s) {
 assert(s && !host_spin_depth);host_xruns++;
}
static int snd_pcm_lib_ioctl(struct snd_pcm_substream *s,unsigned int c,void *a) { return 0; }
static void *snd_kcontrol_chip(struct snd_kcontrol *k) { return k->private_data; }
static int snd_ctl_boolean_mono_info(struct snd_kcontrol *k,struct snd_ctl_elem_info *v) {
 v->type=SNDRV_CTL_ELEM_TYPE_BOOLEAN;v->count=1;v->value.integer.min=0;v->value.integer.max=1;return 0;
}
static const struct snd_kcontrol_new *host_controls[16];
static size_t host_control_count;
static struct snd_kcontrol host_last_control;
static struct snd_kcontrol *snd_ctl_new1(const struct snd_kcontrol_new *n,void *data) {
 assert(host_control_count<ARRAY_SIZE(host_controls));host_controls[host_control_count++]=n;
 host_last_control.private_data=data;host_last_control.private_value=n->private_value;
 return &host_last_control;
}
static int snd_ctl_add(struct snd_card *c,struct snd_kcontrol *k) { return 0; }

static struct device_node host_node;
static struct clk_bulk_data host_clks[5];
static struct snd_card *host_card;
static struct snd_pcm host_pcm, host_pcm_late, host_pcm_settled, host_pcm_transport[3];
static unsigned char host_dma[16384];
static dma_addr_t host_dma_addr=0x1800000;
static int host_clocks_enabled,host_dma_allocated,host_dma_frees;
enum host_fail { HOST_FAIL_NONE,HOST_FAIL_DMA,HOST_FAIL_PCM,HOST_FAIL_REGISTER,HOST_FAIL_CARD };
static enum host_fail host_fail_stage;
static struct {void (*fn)(void *);void *data;} host_actions[16];
static unsigned int host_action_count;
static int of_machine_is_compatible(const char *n) { return !strcmp(n,"yecon,pd10"); }
static int dma_set_mask_and_coherent(struct device *d,u64 mask) { return 0; }
static int snd_devm_card_new(struct device *d,int idx,const char *id,void *owner,size_t n,struct snd_card **c) {
 if(host_fail_stage==HOST_FAIL_CARD)return -ENOMEM;
 host_card=calloc(1,sizeof(**c)+n);assert(host_card);
 host_card->private_data=host_card+1;*c=host_card;return 0;
}
static int snd_card_free_on_error(struct device *d,int rc) { return rc; }
static void snd_card_free(struct snd_card *c) { }
static void *devm_platform_ioremap_resource(struct platform_device *p,int n) {
 if(n==0)return host_afe;
 if(host_transport && n==1)return host_sram;
 return ERR_PTR(-ENODEV);
}
static int platform_get_irq_optional(struct platform_device *p,int n) { return host_transport?123:-ENXIO; }
static int devm_request_irq(struct device *d,int irq,irqreturn_t (*handler)(int,void *),unsigned long flags,const char *name,void *data) {
 assert(irq==123 && flags==(IRQF_NO_AUTOEN|IRQF_TRIGGER_LOW) && !host_irq_enabled);host_irq_handler=handler;host_irq_data=data;return 0;
}
static void enable_irq(int irq) { assert(irq==123 && !host_irq_enabled && !host_spin_depth);host_irq_enabled=true; }
static void disable_irq_nosync(int irq) { assert(irq==123 && host_irq_enabled);host_irq_enabled=false; }
static unsigned int host_irq_syncs;
static void synchronize_irq(int irq) { assert(irq==123 && !host_spin_depth && !host_irq_enabled);host_irq_syncs++; }
static void *devm_ioremap(struct device *d,u64 addr,size_t n) {
 if(addr==0xd1140000)return host_abb;
 if(addr==0xc0006300)return &host_pll;
 if(addr==0xc20c1200)return &host_larb;
 if(addr==0xc0008030 && host_transport)return &host_smi_switch;
 assert(!"unexpected MMIO resource");return NULL;
}
static struct device_node *of_parse_phandle(struct device_node *n,const char *name,int i) {
 assert(!strcmp(name,"speaker-i2c") && i==0);return &host_node;
}
static struct i2c_adapter *of_find_i2c_adapter_by_node(struct device_node *n) { return &host_i2c; }
static void of_node_put(struct device_node *n) { }
static void i2c_put_adapter(struct i2c_adapter *a) { assert(a==&host_i2c); }
static int devm_add_action_or_reset(struct device *d,void (*fn)(void *),void *data) {
 assert(host_action_count<ARRAY_SIZE(host_actions));
 host_actions[host_action_count].fn=fn;host_actions[host_action_count++].data=data;return 0;
}
static int devm_clk_bulk_get_all(struct device *d,struct clk_bulk_data **c) { *c=host_clks;return host_transport?5:3; }
static int clk_bulk_prepare_enable(int n,struct clk_bulk_data *c) {
 assert(((n==3 && c==host_clks)||(host_transport && n==2 && c==host_clks+3)) && !host_spin_depth);host_clocks_enabled++;return 0;
}
static void clk_bulk_disable_unprepare(int n,struct clk_bulk_data *c) {
 assert(((n==3 && c==host_clks)||(host_transport && n==2 && c==host_clks+3)) && !host_spin_depth && host_clocks_enabled>0);host_clocks_enabled--;
}
static void *dma_alloc_coherent(struct device *d,size_t n,dma_addr_t *addr,int flags) {
 assert(n==sizeof(host_dma));if(host_fail_stage==HOST_FAIL_DMA)return NULL;
 host_dma_allocated++;*addr=host_dma_addr;return host_dma;
}
static void dma_free_coherent(struct device *d,size_t n,void *p,dma_addr_t addr) {
 assert(n==sizeof(host_dma) && p==host_dma && host_dma_allocated>=1);
 host_dma_allocated--;host_dma_frees++;
}
static int snd_pcm_new(struct snd_card *c,const char *name,int no,int play,int capt,struct snd_pcm **p) {
 assert(no>=0 && no<=5 && play==1 && (capt==0 || (no==0 && capt==1)));
 if(host_fail_stage==HOST_FAIL_PCM)return -ENOMEM;
 *p=no==0?&host_pcm:no==1?&host_pcm_late:no==2?&host_pcm_settled:&host_pcm_transport[no-3];(*p)->device=no;return 0;
}
static void snd_pcm_set_ops(struct snd_pcm *p,int s,const struct snd_pcm_ops *ops) { if(s==SNDRV_PCM_STREAM_PLAYBACK)p->ops=ops; }
static int snd_card_register(struct snd_card *c) { return host_fail_stage==HOST_FAIL_REGISTER?-EIO:0; }
static void platform_set_drvdata(struct platform_device *p,void *v) { p->drvdata=p->dev.drvdata=v; }
static void *platform_get_drvdata(struct platform_device *p) { return p->drvdata; }
static size_t strscpy(char *to,const char *from,size_t n) {
 size_t len=strlen(from);if(n){size_t z=min(n-1,len);memcpy(to,from,z);to[z]=0;}return len;
}
static void host_release_managed(void) {
 while(host_action_count){host_action_count--;host_actions[host_action_count].fn(host_actions[host_action_count].data);}
 if(host_card){free(host_card);host_card=NULL;}
}

#endif
