// SPDX-License-Identifier: GPL-2.0-only
/* Native ALSA DL1 PCM using MT6575 register offsets and DMA/IRQ path.
 * Board-specific digital format/routing still requires verified profile.
 * No analogue amplifier/PMIC initialization, no capture. */
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#define TOP 0x000
#define DAC0 0x010
#define DAC1 0x014
#define DL1_BASE 0x040
#define DL1_CUR 0x044
#define DL1_END 0x048
#define IRQ_CON 0x3a0
#define IRQ_ST 0x3a4
#define IRQ_CLR 0x3a8
#define IRQ_CNT 0x3ac
#define DL1_MAX 12288U
struct audio { void __iomem *r; struct clk *clk; struct snd_pcm_substream *s; spinlock_t lock; int irq;
 u32 dac_on,dac_rate_mask,dac_rate,irq_rate_mask,irq_rate,irq_count_max; bool running; };
static void upd(struct audio *a,u32 o,u32 mask,u32 v) { writel((readl(a->r+o)&~mask)|(v&mask),a->r+o); }
static const struct snd_pcm_hardware hw={.info=SNDRV_PCM_INFO_INTERLEAVED|SNDRV_PCM_INFO_MMAP|SNDRV_PCM_INFO_MMAP_VALID,
 .formats=SNDRV_PCM_FMTBIT_S16_LE,.rates=SNDRV_PCM_RATE_48000,.rate_min=48000,.rate_max=48000,.channels_min=2,.channels_max=2,
 .buffer_bytes_max=DL1_MAX,.period_bytes_min=256,.period_bytes_max=6144,.periods_min=2,.periods_max=48};
static void stop_locked(struct audio *a)
{ upd(a,IRQ_CON,BIT(0),0); upd(a,DAC0,a->dac_on,0); writel(1,a->r+IRQ_CLR); a->running=false; }
static int pcm_open(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s); int ret;
 s->runtime->hw=hw;
 ret=snd_pcm_hw_constraint_step(s->runtime,0,SNDRV_PCM_HW_PARAM_BUFFER_BYTES,32); if(ret) return ret;
 ret=snd_pcm_hw_constraint_step(s->runtime,0,SNDRV_PCM_HW_PARAM_PERIOD_BYTES,32); if(ret) return ret;
 ret=snd_pcm_hw_constraint_integer(s->runtime,SNDRV_PCM_HW_PARAM_PERIODS); if(ret) return ret;
 spin_lock_irq(&a->lock); a->s=s; spin_unlock_irq(&a->lock); return 0;
}
static int pcm_close(struct snd_pcm_substream *s)
{ struct audio *a=snd_pcm_substream_chip(s); spin_lock_irq(&a->lock); stop_locked(a); a->s=NULL; spin_unlock_irq(&a->lock); synchronize_irq(a->irq); return 0; }
static int pcm_prepare(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s); struct snd_pcm_runtime *r=s->runtime;
 u64 start=r->dma_addr; u32 n=snd_pcm_lib_buffer_bytes(s); unsigned long f;
 if(!n||n>DL1_MAX||((start|n)&31)||start+n-1>0xffffffffULL||r->period_size>a->irq_count_max) return -EINVAL;
 if(readl(a->r+TOP)&BIT(2)) return -EIO;
 spin_lock_irqsave(&a->lock,f); stop_locked(a);
 writel((u32)start,a->r+DL1_BASE); writel((u32)(start+n-1),a->r+DL1_END);
 upd(a,DAC1,a->dac_rate_mask,a->dac_rate);
 upd(a,IRQ_CON,a->irq_rate_mask,a->irq_rate);
 writel(r->period_size,a->r+IRQ_CNT); spin_unlock_irqrestore(&a->lock,f); return 0;
}
static int pcm_trigger(struct snd_pcm_substream *s,int cmd)
{
 struct audio *a=snd_pcm_substream_chip(s); unsigned long f; int ret=0;
 spin_lock_irqsave(&a->lock,f);
 switch(cmd) { case SNDRV_PCM_TRIGGER_START: dma_wmb(); writel(1,a->r+IRQ_CLR); a->running=true; upd(a,IRQ_CON,BIT(0),BIT(0)); upd(a,DAC0,a->dac_on,a->dac_on); break;
 case SNDRV_PCM_TRIGGER_STOP: stop_locked(a); break; default: ret=-EINVAL; }
 spin_unlock_irqrestore(&a->lock,f); return ret;
}
static snd_pcm_uframes_t pcm_pointer(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s); u64 cur=readl(a->r+DL1_CUR),base=s->runtime->dma_addr;
 if(cur<base||cur-base>=snd_pcm_lib_buffer_bytes(s)) return 0;
 return bytes_to_frames(s->runtime,cur-base);
}
static irqreturn_t pcm_irq(int irq,void *data)
{
 struct audio *a=data; struct snd_pcm_substream *s=NULL; unsigned long f;
 spin_lock_irqsave(&a->lock,f);
 if(!(readl(a->r+IRQ_ST)&1)) { spin_unlock_irqrestore(&a->lock,f); return IRQ_NONE; }
 writel(1,a->r+IRQ_CLR); if(a->running) s=a->s; spin_unlock_irqrestore(&a->lock,f);
 if(s) snd_pcm_period_elapsed(s);
 return IRQ_HANDLED;
}
static const struct snd_pcm_ops ops={.open=pcm_open,.close=pcm_close,.prepare=pcm_prepare,.trigger=pcm_trigger,.pointer=pcm_pointer};
static void clk_off(void *v) { clk_disable_unprepare(v); }
static int probe(struct platform_device *p)
{
 struct device *dev=&p->dev; struct snd_card *card; struct snd_pcm *pcm; struct audio *a; u32 profile[6]; int ret;
 /* Explicit verified board profile: enable bits, rate mask/value, IRQ rate
  * mask/value, period counter max. Do NOT use guessed values. Digital
  * routing/codec must be initialized by board glue before enabling. */
 if(!of_property_read_bool(dev->of_node,"yecon,48k-digital-route-ready")||of_property_read_u32_array(dev->of_node,"yecon,dl1-48k-profile",profile,6)) return dev_err_probe(dev,-EINVAL,"validated DL1 board profile missing\n");
 if(!profile[0]||!profile[1]||!profile[3]||(profile[2]&~profile[1])||(profile[4]&~profile[3])||(profile[3]&1)||profile[5]<1536) return -EINVAL;
 ret=dma_set_mask_and_coherent(dev,DMA_BIT_MASK(32)); if(ret) return ret;
 ret=snd_devm_card_new(dev,-1,"PD10",THIS_MODULE,sizeof(*a),&card); if(ret) return ret;
 a=card->private_data; spin_lock_init(&a->lock);
 a->dac_on=profile[0]; a->dac_rate_mask=profile[1]; a->dac_rate=profile[2]; a->irq_rate_mask=profile[3]; a->irq_rate=profile[4]; a->irq_count_max=profile[5];
 a->r=devm_platform_ioremap_resource(p,0); if(IS_ERR(a->r)) return PTR_ERR(a->r);
 a->clk=devm_clk_get(dev,NULL); if(IS_ERR(a->clk)) return PTR_ERR(a->clk);
 ret=clk_prepare_enable(a->clk); if(ret) return ret;
 ret=devm_add_action_or_reset(dev,clk_off,a->clk); if(ret) return ret;
 if(readl(a->r+DAC0)&a->dac_on) return -EBUSY;
 a->irq=platform_get_irq(p,0); if(a->irq<0) return a->irq;
 upd(a,IRQ_CON,1,0); writel(1,a->r+IRQ_CLR);
 ret=devm_request_irq(dev,a->irq,pcm_irq,IRQF_SHARED,"pd10-dl1",a); if(ret) return ret;
 ret=snd_pcm_new(card,"DL1 playback",0,1,0,&pcm); if(ret) return ret;
 pcm->private_data=a; snd_pcm_set_ops(pcm,SNDRV_PCM_STREAM_PLAYBACK,&ops);
 ret=snd_pcm_set_managed_buffer_all(pcm,SNDRV_DMA_TYPE_DEV,dev,DL1_MAX,DL1_MAX); if(ret) return ret;
 strscpy(card->driver,"PD10-DL1",sizeof(card->driver)); strscpy(card->shortname,"PD10 AFE DL1",sizeof(card->shortname));
 strscpy(card->longname,"MT6575 digital DL1 PCM (experimental)",sizeof(card->longname));
 platform_set_drvdata(p,card); return snd_card_register(card);
}
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-alsa-v29"},{} };
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-alsa-v29",.of_match_table=ids,.suppress_bind_attrs=true}};
builtin_platform_driver(drv);
MODULE_LICENSE("GPL");
