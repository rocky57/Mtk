// SPDX-License-Identifier: GPL-2.0-only
/* PD10 native ALSA playback. Register profile taken from verified stock
 * playback, not from idle /proc/audio. MT6329 amp operations are derived
 * from exact PD10 stock kernel. No capture, modem or arbitrary MMIO access. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/i2c.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <linux/spinlock.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include "pd10-audio-profile.h"
#if PD10_AUDIO_PROFILE_READY
#define TOP 0x000
#define DAC0 0x010
#define DAC1 0x014
#define DL1_BASE 0x040
#define DL1_CUR 0x044
#define DL1_END 0x048
#define IRQ_CON 0x3a0
#define DL1_ENABLE (BIT(0)|BIT(1))
#define MAX_BYTES 12288U
#define DMA_BYTES 16384U
/* We poll CUR rather than relying on unvalidated legacy IRQ routing. The
 * original clockevent workaround disallows hrtimer; use delayed work. */
struct pd10_reg { u16 offset; u32 mask,value; };
#include "pd10-audio-profile-regs.h"
struct audio {
 struct device *dev; void __iomem *afe,*abb,*larb,*pll;
 struct i2c_adapter *i2c; struct clk_bulk_data *clks; int nclk;
 struct snd_pcm_substream *stream; struct delayed_work poll; struct work_struct amp_stop_work;
 spinlock_t lock; bool running,fault,profile_on,amp_on;
 u32 afe_saved[ARRAY_SIZE(pd10_afe_profile)],abb_saved[ARRAY_SIZE(pd10_abb_profile)];
 u32 saved_top,saved_pll,saved_base,saved_end,saved_dac1;
 void *dma_area; dma_addr_t dma; struct snd_dma_buffer dmabuf; size_t bytes; unsigned int last,carry;
 unsigned int stagnant; bool saved;
};
static const struct snd_pcm_hardware hw={
 .info=SNDRV_PCM_INFO_INTERLEAVED|SNDRV_PCM_INFO_BLOCK_TRANSFER,
 .formats=SNDRV_PCM_FMTBIT_S16_LE,
 .rates=PD10_AUDIO_RATE==44100?SNDRV_PCM_RATE_44100:SNDRV_PCM_RATE_48000,
 .rate_min=PD10_AUDIO_RATE,.rate_max=PD10_AUDIO_RATE,.channels_min=2,.channels_max=2,
 .buffer_bytes_max=MAX_BYTES,.period_bytes_min=2048,.period_bytes_max=6144,
 .periods_min=2,.periods_max=6,
};
static int pmic_read(struct audio *a,u8 reg,u8 *val)
{
 struct i2c_msg m[2]={{.addr=0x61,.len=1,.buf=&reg},{.addr=0x61,.flags=I2C_M_RD,.len=1,.buf=val}};
 int rc=i2c_transfer(a->i2c,m,2);return rc==2?0:rc<0?rc:-EIO;
}
static int pmic_update(struct audio *a,u8 reg,u8 mask,u8 value)
{
 u8 old,new,buf[2],check;int rc;struct i2c_msg m={.addr=0x61,.len=2,.buf=buf};
 rc=pmic_read(a,reg,&old);if(rc)return rc;new=(old&~mask)|(value&mask);
 if(new==old)return 0;
 buf[0]=reg;buf[1]=new;rc=i2c_transfer(a->i2c,&m,1);
 if(rc!=1)return rc<0?rc:-EIO;
 rc=pmic_read(a,reg,&check);return rc?rc:(check&mask)==(new&mask)?0:-EIO;
}
static int amp_off(struct audio *a)
{
 int l=pmic_update(a,0x46,1,0),r=pmic_update(a,0x4c,1,0),g;
 /* Do not gate clock before both channels have been disabled. */
 if(l||r){a->fault=true;dev_err(a->dev,"speaker shutdown unconfirmed (%d,%d)\n",l,r);return -EIO;}
 g=pmic_update(a,0x15,2,2);if(g){a->fault=true;return g;}a->amp_on=false;return 0;
}
static void amp_stop_work(struct work_struct *work)
{
 struct audio *a=container_of(work,struct audio,amp_stop_work);
 amp_off(a);
}
static int amp_on(struct audio *a)
{
 int rc;
 /* Original Speaker_Init: mode=0 (class D), trim disable, vol=4,
  * bypass=1. Match the stock gain code; userland initially attenuates PCM. */
 if((rc=amp_off(a)))return rc;
 if((rc=pmic_update(a,0x46,0x14,0))||(rc=pmic_update(a,0x4c,0x14,0))||
    (rc=pmic_update(a,0x47,7,4))||(rc=pmic_update(a,0x4d,7,4))||
    (rc=pmic_update(a,0x55,0x0c,4))||(rc=pmic_update(a,0x4b,0x40,0))||
    (rc=pmic_update(a,0x51,0x40,0))||(rc=pmic_update(a,0x15,2,0))||
    (rc=pmic_update(a,0x46,1,1))||(rc=pmic_update(a,0x4c,1,1))){amp_off(a);return rc;}
 a->amp_on=true;msleep(55);return 0;
}
static int apply(void __iomem *base,const struct pd10_reg *regs,u32 *saved,size_t n)
{
 size_t i;u32 v;
 for(i=0;i<n;i++)saved[i]=readl(base+regs[i].offset);
 for(i=0;i<n;i++){
  v=(readl(base+regs[i].offset)&~regs[i].mask)|(regs[i].value&regs[i].mask);
  writel(v,base+regs[i].offset);
  if((readl(base+regs[i].offset)&regs[i].mask)!=(v&regs[i].mask))return -EIO;
 }
 return 0;
}
static void restore(void __iomem *base,const struct pd10_reg *regs,u32 *saved,size_t n)
{
 while(n--){u32 cur=readl(base+regs[n].offset);writel((cur&~regs[n].mask)|(saved[n]&regs[n].mask),base+regs[n].offset);}
}
static void stop_locked(struct audio *a)
{ writel(readl(a->afe+DAC0)&~DL1_ENABLE,a->afe+DAC0);readl(a->afe+DAC0);a->running=false; }
static int verify_stop(struct audio *a)
{
 u32 cur=readl(a->afe+DL1_CUR);msleep(25);
 if((readl(a->afe+DAC0)&DL1_ENABLE)||cur!=readl(a->afe+DL1_CUR)){
  a->fault=true;dev_err(a->dev,"DL1 stop not confirmed: DMA quarantined\n");return -EIO;
 }return 0;
}
static void close_path(struct audio *a)
{
 unsigned long flags;
 spin_lock_irqsave(&a->lock,flags);stop_locked(a);spin_unlock_irqrestore(&a->lock,flags);
 cancel_delayed_work_sync(&a->poll);
 cancel_work_sync(&a->amp_stop_work);
 if(amp_off(a))a->fault=true;
 if(verify_stop(a))return; /* Keep coherent DMA and mappings for this boot. */
 if(a->profile_on){restore(a->afe,pd10_afe_profile,a->afe_saved,ARRAY_SIZE(pd10_afe_profile));restore(a->abb,pd10_abb_profile,a->abb_saved,ARRAY_SIZE(pd10_abb_profile));a->profile_on=false;}
 if(a->saved){writel(a->saved_base,a->afe+DL1_BASE);writel(a->saved_end,a->afe+DL1_END);writel(a->saved_dac1,a->afe+DAC1);a->saved=false;}
 /* Shared ABB source remains enabled rather than gating modem/RTC users. */
}
static void poll_pcm(struct work_struct *work)
{
 struct audio *a=container_of(to_delayed_work(work),struct audio,poll);
 struct snd_pcm_substream *s;unsigned long flags;u32 cur,pos,delta,period;bool elapsed=false,xrun=false;
 spin_lock_irqsave(&a->lock,flags);s=a->stream;
 if(!s||!a->running)goto out;
 cur=readl(a->afe+DL1_CUR);
 if(cur<a->dma||cur-a->dma>=a->bytes){if(++a->stagnant>=8)xrun=true;goto next;}
 pos=(cur-a->dma)&~3U;delta=(pos+a->bytes-a->last)%a->bytes;a->last=pos;
 if(delta)a->stagnant=0;else if(++a->stagnant>=8)xrun=true;
 a->carry+=delta;period=frames_to_bytes(s->runtime,s->runtime->period_size);
 if(a->carry>=period){a->carry%=period;elapsed=true;}
next:
 if(xrun){stop_locked(a);a->fault=true;}
 else schedule_delayed_work(&a->poll,1);
out:
 spin_unlock_irqrestore(&a->lock,flags);
 if(xrun){snd_pcm_stop_xrun(s);schedule_work(&a->amp_stop_work);dev_err(a->dev,"DL1 cursor did not advance; stopped\n");}
 else if(elapsed)snd_pcm_period_elapsed(s);
}
static int pcm_open(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s);int rc;
 if(a->fault)return -EIO;
 if(readl(a->larb)&BIT(2))return -EIO;
 if(readl(a->afe+DAC0)||(readl(a->afe+IRQ_CON)&0xf))return -EBUSY;
 s->runtime->hw=hw;
 rc=snd_pcm_hw_constraint_step(s->runtime,0,SNDRV_PCM_HW_PARAM_BUFFER_BYTES,32);if(rc)return rc;
 rc=snd_pcm_hw_constraint_step(s->runtime,0,SNDRV_PCM_HW_PARAM_PERIOD_BYTES,32);if(rc)return rc;
 rc=snd_pcm_hw_constraint_integer(s->runtime,SNDRV_PCM_HW_PARAM_PERIODS);if(rc)return rc;
 a->stream=s;return 0;
}
static int pcm_hw_params(struct snd_pcm_substream *s,struct snd_pcm_hw_params *p)
{
 struct audio *a=snd_pcm_substream_chip(s);size_t n=params_buffer_bytes(p);
 if(a->fault||!n||n>MAX_BYTES||n&31)return -EINVAL;
 snd_pcm_set_runtime_buffer(s,&a->dmabuf);s->runtime->dma_bytes=n;
 return 0;
}
static int pcm_hw_free(struct snd_pcm_substream *s)
{struct audio *a=snd_pcm_substream_chip(s);if(a->saved||a->profile_on)close_path(a);snd_pcm_set_runtime_buffer(s,NULL);return a->fault?-EIO:0;}
static int pcm_close(struct snd_pcm_substream *s)
{struct audio *a=snd_pcm_substream_chip(s);if(a->saved||a->profile_on)close_path(a);a->stream=NULL;return 0;}
static int pcm_prepare(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s);int rc;u32 v;
 if(a->saved||a->profile_on)close_path(a);
 if(a->fault||!s->runtime->dma_bytes||s->runtime->dma_bytes>MAX_BYTES)return -EIO;
 if(readl(a->afe+DAC0)||(readl(a->afe+IRQ_CON)&0xf))return -EBUSY;
 a->saved_top=readl(a->afe+TOP);a->saved_pll=readl(a->pll);
 a->saved_base=readl(a->afe+DL1_BASE);a->saved_end=readl(a->afe+DL1_END);a->saved_dac1=readl(a->afe+DAC1);a->saved=true;
 /* Exact stock AudDrv_ANA_Clk_On -> analog_clock_enable(1), bit25
  * at VA f0006300 = PA c0006300. Do not write other PLL fields. */
 v=a->saved_pll|BIT(25);writel(v,a->pll);readl(a->pll);usleep_range(1000,2000);
 writel(a->saved_top&~(BIT(2)|BIT(16)),a->afe+TOP);readl(a->afe+TOP);
 if((readl(a->afe+TOP)&(BIT(2)|BIT(16)))||!(readl(a->pll)&BIT(25))){rc=-EIO;goto fail;}
 rc=apply(a->abb,pd10_abb_profile,a->abb_saved,ARRAY_SIZE(pd10_abb_profile));
 if(rc){restore(a->abb,pd10_abb_profile,a->abb_saved,ARRAY_SIZE(pd10_abb_profile));goto fail;}
 rc=apply(a->afe,pd10_afe_profile,a->afe_saved,ARRAY_SIZE(pd10_afe_profile));
 if(rc){restore(a->afe,pd10_afe_profile,a->afe_saved,ARRAY_SIZE(pd10_afe_profile));restore(a->abb,pd10_abb_profile,a->abb_saved,ARRAY_SIZE(pd10_abb_profile));goto fail;}
 a->profile_on=true;a->bytes=s->runtime->dma_bytes;a->last=a->carry=a->stagnant=0;
 memset(a->dma_area,0,a->bytes);dma_wmb();
 writel(lower_32_bits(a->dma),a->afe+DL1_BASE);writel(lower_32_bits(a->dma)+a->bytes-1,a->afe+DL1_END);
 if(readl(a->afe+DL1_BASE)!=lower_32_bits(a->dma)||readl(a->afe+DL1_END)!=lower_32_bits(a->dma)+a->bytes-1){rc=-EIO;goto fail;}
 /* Amp remains muted until profile and DMA pointers have passed readback. */
 rc=amp_on(a);if(rc)goto fail;return 0;
fail:close_path(a);return rc;
}
static int pcm_trigger(struct snd_pcm_substream *s,int cmd)
{
 struct audio *a=snd_pcm_substream_chip(s);unsigned long flags;int rc=0;
 spin_lock_irqsave(&a->lock,flags);
 switch(cmd){case SNDRV_PCM_TRIGGER_START:
  if(a->fault||!a->profile_on||!a->amp_on){rc=-EIO;break;}
  a->last=a->carry=a->stagnant=0;dma_wmb();writel(DL1_ENABLE,a->afe+DAC0);readl(a->afe+DAC0);
  if((readl(a->afe+DAC0)&DL1_ENABLE)!=DL1_ENABLE){rc=-EIO;stop_locked(a);break;}
  a->running=true;schedule_delayed_work(&a->poll,1);break;
 case SNDRV_PCM_TRIGGER_STOP:stop_locked(a);schedule_work(&a->amp_stop_work);break;
 default:rc=-EINVAL;}
 spin_unlock_irqrestore(&a->lock,flags);return rc;
}
static snd_pcm_uframes_t pcm_pointer(struct snd_pcm_substream *s)
{
 struct audio *a=snd_pcm_substream_chip(s);u32 cur=readl(a->afe+DL1_CUR);
 if(cur<a->dma||cur-a->dma>=a->bytes)return 0;
 return bytes_to_frames(s->runtime,(cur-a->dma)&~3U);
}
static const struct snd_pcm_ops ops={.open=pcm_open,.close=pcm_close,.hw_params=pcm_hw_params,.hw_free=pcm_hw_free,.prepare=pcm_prepare,.trigger=pcm_trigger,.pointer=pcm_pointer};
static void release_i2c(void *p){i2c_put_adapter(p);}
static int probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev;struct snd_card *card;struct snd_pcm *pcm;struct audio *a;struct device_node *np;int rc;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 rc=dma_set_mask_and_coherent(d,DMA_BIT_MASK(32));if(rc)return rc;
 rc=snd_devm_card_new(d,-1,"PD10",THIS_MODULE,sizeof(*a),&card);if(rc)return rc;
 a=card->private_data;a->dev=d;spin_lock_init(&a->lock);INIT_DELAYED_WORK(&a->poll,poll_pcm);INIT_WORK(&a->amp_stop_work,amp_stop_work);
 a->afe=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(a->afe))return PTR_ERR(a->afe);
 a->abb=devm_ioremap(d,0xd1140000,0x1000);if(!a->abb)return -ENOMEM;
 a->pll=devm_ioremap(d,0xc0006300,4);if(!a->pll)return -ENOMEM;
 a->larb=devm_ioremap(d,0xc20c1200,4);if(!a->larb)return -ENOMEM;
 np=of_parse_phandle(d->of_node,"speaker-i2c",0);if(!np)return -ENODEV;
 a->i2c=of_find_i2c_adapter_by_node(np);of_node_put(np);if(!a->i2c)return -EPROBE_DEFER;
 rc=devm_add_action_or_reset(d,release_i2c,a->i2c);if(rc)return rc;
 a->nclk=devm_clk_bulk_get_all(d,&a->clks);if(a->nclk!=3)return a->nclk<0?a->nclk:-EINVAL;
 rc=clk_bulk_prepare_enable(a->nclk,a->clks);if(rc)return rc;
 if(readl(a->larb)&BIT(2))return -EIO;
 /* Lifetime-owned coherent buffer. No unbind or module unload in PD10
  * config; no freeing/reuse if a hardware STOP cannot be confirmed. */
 a->dma_area=dma_alloc_coherent(d,DMA_BYTES,&a->dma,GFP_KERNEL);if(!a->dma_area)return -ENOMEM;
 if((a->dma&31)||(u64)a->dma<0x01600000ULL||(u64)a->dma+DMA_BYTES>0x1f500000ULL){rc=-EINVAL;goto free_dma;}
 a->dmabuf.dev.type=SNDRV_DMA_TYPE_DEV;a->dmabuf.dev.dev=d;a->dmabuf.area=a->dma_area;a->dmabuf.addr=a->dma;a->dmabuf.bytes=DMA_BYTES;
 rc=snd_pcm_new(card,"DL1 speaker",0,1,0,&pcm);if(rc)goto free_dma;
 pcm->private_data=a;snd_pcm_set_ops(pcm,SNDRV_PCM_STREAM_PLAYBACK,&ops);
 strscpy(card->driver,"PD10-native",sizeof(card->driver));strscpy(card->shortname,"PD10 speaker",sizeof(card->shortname));
 strscpy(card->longname,"MT6575 DL1 / MT6329 Class D",sizeof(card->longname));
 platform_set_drvdata(pdev,card);rc=snd_card_register(card);if(rc)goto free_dma;
 dev_info(d,"Native PCM registered at %d Hz; audible output requires hardware verification\n",PD10_AUDIO_RATE);return 0;
free_dma:dma_free_coherent(d,DMA_BYTES,a->dma_area,a->dma);return rc;
}
#else
static int probe(struct platform_device *pdev)
{return dev_err_probe(&pdev->dev,-EINVAL,"Native audio requires an active stock PCM profile\n");}
#endif
static void shutdown(struct platform_device *pdev)
{
#if PD10_AUDIO_PROFILE_READY
 struct snd_card *card=platform_get_drvdata(pdev);
 if(card){struct audio *a=card->private_data;if(a->saved||a->profile_on||a->amp_on)close_path(a);}
#endif
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-audio-diag"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.shutdown=shutdown,.driver={.name="pd10-audio-native",.of_match_table=ids,.suppress_bind_attrs=true}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
