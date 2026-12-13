// SPDX-License-Identifier: GPL-2.0-only
/* PD10 MSDC1 legacy-SDR PIO SD host. Qualified multiblock reads;
 * single-block CID-gated writes, no DMA, voltage switching or UHS. */
#include <linux/module.h>
#include <linux/clk.h>
#include <linux/version.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#include <linux/ktime.h>
#include <linux/workqueue.h>
#include <linux/scatterlist.h>
#include <linux/mmc/host.h>
#include <linux/mmc/mmc.h>
#include <linux/mmc/card.h>
#include <linux/slab.h>
#include <linux/regulator/consumer.h>
#include <linux/smp.h>
#include "pd10-read-policy.h"
#define CFG 0x00
#define IOCON 0x04
#define PS 0x08
#define INT 0x0c
#define INTEN 0x10
#define FIFO 0x14
#define TX 0x18
#define RX 0x1c
#define SDC_CFG 0x30
#define CMD 0x34
#define ARG 0x38
#define STS 0x3c
#define RESP0 0x40
#define BLKNUM 0x50
#define MODE BIT(0)
#define CKPDN BIT(1)
#define RST BIT(2)
#define PIO BIT(3)
#define CKDRVEN BIT(4)
#define CKSTB BIT(7)
#define DIVMASK GENMASK(15,8)
#define MODMASK GENMASK(17,16)
#define CMDOK BIT(8)
#define CMDTO BIT(9)
#define CMDCRC BIT(10)
#define XFER BIT(12)
#define DATTO BIT(14)
#define DATCRC BIT(15)
#define CLR BIT(31)
#define FIFO_BYTES 128
#define PATCH0 0xb0
#define PATCH1 0xb4
#define PAD0 0xe0
#define PAD1 0xe4
#define PAD2 0xe8
#define TUNE 0xec
#define RDDLY0 0xf0
#define RDDLY1 0xf4
#define VERSION 0x100
#define ECO 0x104
/* First runtime block-I/O failure, captured before W1C or host recovery.
 * One request worker publishes it once; sysfs never observes a partial copy. */
struct pd10_sd_failure {
 const char *phase;
 unsigned long long uptime_ms;
 unsigned int opcode,arg,failed_opcode,failed_arg,blocks,blksz,bytes,clock;
 int error,cmd_error,data_error,stop_error;
 bool write,internal;
 u32 cfg,int_status,sts,ps,fifo,response,cmd_response,stop_response;
};
struct pd10_host {
 struct mmc_host *mmc;
 void __iomem *base;
 struct clk *clock;
 struct regulator *vmmc,*vqmmc;
 u32 eco;
 unsigned long parent_hz;
 struct work_struct work;
 struct mmc_request *mrq;
 int ios_err;
 unsigned int hz;
 unsigned int init_attempt;
 bool seen_response;
 bool sampled_falling;
 unsigned int io_limit;
 bool read_qualified,read_multi,multi_started;
 u32 stop_oor_ignored,stop_oor_last_resp;
 struct pd10_sd_failure first_failure;
 u8 reference[512],probe_buf[512];
 u8 buf[PD10_READ_BLOCKS*512];
};
static unsigned int sd_max_hz=12000000U;
module_param(sd_max_hz,uint,0400);
MODULE_PARM_DESC(sd_max_hz,"Qualified legacy SD read clock cap, 1..12 MHz");
static bool allow_writes;
static bool cycle_vmch=true;
static bool force_scan;
module_param(force_scan,bool,0644);
MODULE_PARM_DESC(force_scan,"Diagnostic override only: scan even if CD reports absent");
module_param(cycle_vmch,bool,0444);
MODULE_PARM_DESC(cycle_vmch,"Controlled VMCH-only card reset before first scan");
static char write_cid[33];
module_param_string(write_cid,write_cid,sizeof(write_cid),0600);
module_param(allow_writes, bool, 0644);
MODULE_PARM_DESC(allow_writes, "Allow SD single block writes (dedicated log card only)");
static inline u32 rd(struct pd10_host *h, unsigned int r) { return readl(h->base+r); }
static inline void wr(struct pd10_host *h, unsigned int r, u32 v) { writel(v,h->base+r); }
static void pd10_record_failure(struct pd10_host *h,struct mmc_command *c,const char *phase,int error)
{
 struct mmc_request *m=h->mrq;
 struct pd10_sd_failure *f=&h->first_failure;
 /* CMD8/CMD5 probing may fail normally. Retain the first actual block
  * request incident, including an internal read-qualification probe. */
 if(!error||READ_ONCE(f->phase)||!h->mmc->card||!m||!m->data||
    (m->cmd->opcode!=MMC_READ_SINGLE_BLOCK&&m->cmd->opcode!=MMC_READ_MULTIPLE_BLOCK&&
     m->cmd->opcode!=MMC_WRITE_BLOCK))return;
 f->uptime_ms=ktime_to_ms(ktime_get());
 f->opcode=m->cmd->opcode;f->arg=m->cmd->arg;
 f->failed_opcode=c->opcode;f->failed_arg=c->arg;f->error=error;
 f->cmd_error=m->cmd->error;f->data_error=m->data->error;
 f->stop_error=m->stop?m->stop->error:0;
 /* exec_cmd() has not returned its command error to the caller yet. */
 if(c==m->stop)f->stop_error=error;
 else if(c==m->cmd&&!f->data_error)f->cmd_error=error;
 /* internal=1: error/failed_cmd describe the qualification probe;
  * cmd/data/stop errors, dimensions and bytes still belong to original mrq. */
 f->internal=c!=m->cmd&&c!=m->stop;
 f->write=!!(m->data->flags&MMC_DATA_WRITE);
 f->blocks=m->data->blocks;f->blksz=m->data->blksz;
 f->bytes=m->data->bytes_xfered;f->clock=h->mmc->actual_clock;
 f->cfg=rd(h,CFG);f->int_status=rd(h,INT);f->sts=rd(h,STS);
 f->ps=rd(h,PS);f->fifo=rd(h,FIFO);f->response=rd(h,RESP0);
 f->cmd_response=m->cmd->resp[0];f->stop_response=m->stop?m->stop->resp[0]:0;
 smp_store_release(&f->phase,phase);
 dev_warn(mmc_dev(h->mmc),"SD FIRST FAILURE phase=%s err=%d CMD%u arg=%08x failed_CMD%u failed_arg=%08x write=%u internal=%u blocks=%u blksz=%u bytes=%u clock=%u cmd_err=%d data_err=%d stop_err=%d CFG=%08x INT=%08x STS=%08x PS=%08x FIFO=%08x RESP=%08x cmd_resp=%08x stop_resp=%08x\n",
   phase,error,f->opcode,f->arg,f->failed_opcode,f->failed_arg,f->write,f->internal,
   f->blocks,f->blksz,f->bytes,f->clock,f->cmd_error,f->data_error,f->stop_error,
   f->cfg,f->int_status,f->sts,f->ps,f->fifo,f->response,f->cmd_response,f->stop_response);
}
static int pd10_failure_status(struct pd10_host *h,char *buf,int offset)
{
 const struct pd10_sd_failure *f=&h->first_failure;
 const char *phase=smp_load_acquire(&f->phase);
 if(!phase)return sysfs_emit_at(buf,offset,"SD_FIRST_FAILURE=none\n");
 return sysfs_emit_at(buf,offset,"SD_FIRST_FAILURE phase=%s uptime_ms=%llu err=%d cmd=%u arg=%08x failed_cmd=%u failed_arg=%08x write=%u internal=%u blocks=%u blksz=%u bytes=%u clock=%u cmd_err=%d data_err=%d stop_err=%d CFG=%08x INT=%08x STS=%08x PS=%08x FIFO=%08x RESP=%08x cmd_resp=%08x stop_resp=%08x\n",
   phase,f->uptime_ms,f->error,f->opcode,f->arg,f->failed_opcode,f->failed_arg,f->write,f->internal,
   f->blocks,f->blksz,f->bytes,f->clock,f->cmd_error,f->data_error,f->stop_error,
   f->cfg,f->int_status,f->sts,f->ps,f->fifo,f->response,f->cmd_response,f->stop_response);
}
static void change(struct pd10_host *h, unsigned int r, u32 mask, u32 v)
{ wr(h,r,(rd(h,r)&~mask)|(v&mask)); }
static int fifo_clear(struct pd10_host *h)
{
 u32 v;
 change(h,FIFO,CLR,CLR);
 if(readl_poll_timeout_atomic(h->base+FIFO,v,!(v&CLR),10,100000)){
  dev_err(mmc_dev(h->mmc),"MSDC1 FIFO clear timeout CFG=%08x FIFO=%08x\n",rd(h,CFG),v);return -ETIMEDOUT;
 }
 return 0;
}
static int reset_host(struct pd10_host *h)
{
 u32 v;
 /* Stock msdc_drv_probe sets MODE before asserting reset. The old
  * order could leave the controller in MS mode during reset. */
 change(h,CFG,MODE,MODE);
 change(h,CFG,RST,RST);
 if (readl_poll_timeout_atomic(h->base+CFG,v,!(v&RST),10,100000)){
  dev_err(mmc_dev(h->mmc),"MSDC1 reset timeout CFG=%08x FIFO=%08x\n",v,rd(h,FIFO));return -ETIMEDOUT;
 }
 wr(h,INTEN,0);
 wr(h,INT,rd(h,INT));
 change(h,CFG,MODE|PIO|CKDRVEN,MODE|PIO|CKDRVEN);
 return fifo_clear(h);
}
/* Stock board flags include CD_PIN_EN. Read actual CDSTS, but do not
 * enable an interrupt or wakeup source in this polling-only driver. */
static void cd_enable(struct pd10_host *h)
{
 change(h,PS,BIT(0)|GENMASK(15,12),BIT(0)|(8U<<12));
}
static void cd_report(struct pd10_host *h,const char *phase)
{
 u32 ps=rd(h,PS);
 dev_info(mmc_dev(h->mmc),"MSDC1 CD %s: enabled=%u raw=%u (%s) CMD=%u DAT=%x PS=%08x\n",phase,!!(ps&BIT(0)),!!(ps&BIT(1)),ps&BIT(1)?"HIGH":"LOW",!!(ps&BIT(24)),(ps>>16)&15,ps);
}
static int pd10_hw_init(struct pd10_host *h)
{
 int rc; u32 patch; unsigned int i;
 h->eco=rd(h,ECO); if(h->eco>255) return -ENODEV;
 dev_info(mmc_dev(h->mmc),"MSDC1 version=%08x eco=%u pads-before=%08x/%08x/%08x\n",rd(h,VERSION),h->eco,rd(h,PAD0),rd(h,PAD1),rd(h,PAD2));
 dev_info(mmc_dev(h->mmc),"MSDC1 before reset CFG=%08x FIFO=%08x PS=%08x\n",rd(h,CFG),rd(h,FIFO),rd(h,PS));
 rc=reset_host(h);
 if(rc){
  u32 v,div=DIV_ROUND_UP(h->parent_hz,4*400000U);
  /* One bounded retry with a known low source clock. No other
   * register blocks, PLLs or controllers are reset. */
  dev_warn(mmc_dev(h->mmc),"MSDC1 reset/FIFO retry at <=400kHz\n");
  change(h,CFG,MODE|CKPDN|DIVMASK|MODMASK,MODE|CKPDN|(div<<8));
  if(readl_poll_timeout_atomic(h->base+CFG,v,v&CKSTB,10,100000)){
   dev_err(mmc_dev(h->mmc),"MSDC1 retry clock unstable CFG=%08x\n",v);return -ETIMEDOUT;
  }
  rc=reset_host(h);if(rc)return rc;
 }
 dev_info(mmc_dev(h->mmc),"MSDC1 reset/FIFO OK CFG=%08x FIFO=%08x\n",rd(h,CFG),rd(h,FIFO));
 cd_enable(h);
 /* Exact PD10 msdc1_hw drive values: zero is a valid drive level,
  * not an unset value. Preserve stock pad pull/input/Schmitt settings. */
 for(i=0;i<3;i++) wr(h,PAD0+4*i,i?0x000e0000:0x000d0000);
 wr(h,TUNE,0); wr(h,RDDLY0,0); wr(h,RDDLY1,0); wr(h,IOCON,BIT(1)|BIT(2)); h->sampled_falling=true;
 patch=0x003c000f|BIT(30); if(h->eco>=4) patch|=BIT(6);
 wr(h,PATCH0,patch); if(h->eco>=4) {
  /* Stock MSDC1 ECO > 3 uses two separate field writes. */
  change(h,PATCH1,0x07,0x02);
  change(h,PATCH1,0x38,0x08);
 }
 change(h,SDC_CFG,BIT(19)|BIT(20),BIT(19));
 dev_info(mmc_dev(h->mmc),"MSDC1 pad/patch initialized %08x/%08x/%08x patch=%08x/%08x\n",rd(h,PAD0),rd(h,PAD1),rd(h,PAD2),rd(h,PATCH0),rd(h,PATCH1));
 return 0;
}
static int clock_set(struct pd10_host *h,unsigned int hz)
{
 u32 v,div;
 if (!hz) { change(h,CFG,CKPDN,0); h->hz=0; h->mmc->actual_clock=0; return 0; }
 hz=min(hz,h->io_limit);
 div=DIV_ROUND_UP(h->parent_hz,4*hz);
 if (!div || div>255) return -EINVAL;
 change(h,CFG,CKPDN,0);
 /* Stock msdc_clk_stable first programs a neighbouring divider,
  * waits CKSTB, then programs the requested divider. */
 change(h,CFG,DIVMASK|MODMASK,((div==255?254:div+1)<<8));
 if (readl_poll_timeout_atomic(h->base+CFG,v,v&CKSTB,10,100000))
  return -ETIMEDOUT;
 change(h,CFG,DIVMASK|MODMASK,div<<8);
 if (readl_poll_timeout_atomic(h->base+CFG,v,v&CKSTB,10,100000)){
  dev_err_ratelimited(mmc_dev(h->mmc),"MSDC1 CKSTB timeout CFG=%08x div=%u hz=%u\n",v,div,hz);return -ETIMEDOUT;
 }
 change(h,CFG,MODE|PIO|CKDRVEN|CKPDN,MODE|PIO|CKDRVEN|CKPDN);
 v=rd(h,CFG);
 if ((v&(MODE|PIO|CKDRVEN|CKPDN|CKSTB|DIVMASK|MODMASK)) !=
     (MODE|PIO|CKDRVEN|CKPDN|CKSTB|(div<<8))) {
  dev_err(mmc_dev(h->mmc),"MSDC1 clock readback mismatch CFG=%08x div=%u\n",v,div);
  return -EIO;
 }
 h->hz=hz;
 /* Rate derived from the mux and the nominal hardware source rate. */
 h->mmc->actual_clock=h->parent_hz/(4*div);
 return 0;
}
/* Only attempt a card power cycle before mmc_add_host; VGP stays on.
 * Linux regulator refcounting prevents disabling a rail with another
 * registered consumer. Dedicated CMD/DAT pulls are held low while off. */
static int pd10_card_reset(struct pd10_host *h)
{
 int rc,on,enable_rc=0,io_on;u32 pad1=rd(h,PAD1),pad2=rd(h,PAD2);
 if(!cycle_vmch){cd_report(h,"before scan (no VMCH cycle)");return 0;}
 change(h,CFG,CKPDN,0);
 change(h,PAD1,BIT(16)|BIT(17),BIT(16));
 change(h,PAD2,BIT(16)|BIT(17),BIT(16));
 rc=regulator_disable(h->vmmc);
 if(rc){dev_warn(mmc_dev(h->mmc),"MSDC1 VMCH cycle skipped: disable=%d\n",rc);goto restore;}
 on=regulator_is_enabled(h->vmmc);
 dev_info(mmc_dev(h->mmc),"MSDC1 VMCH cycle off status=%d\n",on);
 if(on==0)msleep(40);
 /* Balance the disable even if another consumer kept the rail on. */
 enable_rc=regulator_enable(h->vmmc);
 if(enable_rc)dev_err(mmc_dev(h->mmc),"MSDC1 VMCH cycle re-enable failed=%d\n",enable_rc);
restore:
 wr(h,PAD1,pad1);wr(h,PAD2,pad2);
 msleep(25);
 on=regulator_is_enabled(h->vmmc);io_on=regulator_is_enabled(h->vqmmc);
 dev_info(mmc_dev(h->mmc),"MSDC1 VMCH cycle final status=%d VGP=%d\n",on,io_on);
 cd_enable(h);msleep(20);cd_report(h,"after power");
 if(enable_rc)return enable_rc;
 return on==1&&io_on==1?0:(on<0?on:io_on<0?io_on:-EIO);
}
static void sample_edge(struct pd10_host *h,bool falling)
{
 change(h,IOCON,BIT(1)|BIT(2),falling?(BIT(1)|BIT(2)):0);
 h->sampled_falling=falling;
}
/* Actual PD10 platform data (c065798c): 197MHz, falling/falling,
 * all drive fields zero. No speculative PLL, mux or drive sweeps. */
static int init_profile(struct pd10_host *h)
{
 unsigned int i;
 if(h->seen_response||h->mmc->card)return 0;
 if(h->parent_hz!=197000000UL)return -EIO;
 sample_edge(h,true);
 for(i=0;i<3;i++)change(h,PAD0+4*i,0x77,0);
 cd_enable(h);
 /* Allow the stock CD debounce and a continuous idle clock interval. */
 msleep(20);
 cd_report(h,"before CMD0");
 dev_info(mmc_dev(h->mmc),"MSDC1 stock profile %u parent=%lu actual=%u IOCON=%08x pads=%08x/%08x/%08x\n",h->init_attempt,h->parent_hz,h->mmc->actual_clock,rd(h,IOCON),rd(h,PAD0),rd(h,PAD1),rd(h,PAD2));
 return 0;
}
static void pd10_set_ios(struct mmc_host *mmc,struct mmc_ios *ios)
{
 struct pd10_host *h=mmc_priv(mmc);
 if (ios->power_mode==MMC_POWER_OFF || !ios->clock) {
  if(ios->power_mode==MMC_POWER_OFF){h->io_limit=PD10_SAFE_HZ;h->read_qualified=false;h->read_multi=false;}
  clock_set(h,0); h->ios_err=0; return;
 }
 /* Legacy 3.3V only; 4-bit uses the existing dedicated DAT pads. */
 if (ios->bus_width!=MMC_BUS_WIDTH_1 && ios->bus_width!=MMC_BUS_WIDTH_4) { h->ios_err=-EINVAL; return; }
 change(h,PAD1,BIT(16)|BIT(17),BIT(17)); change(h,PAD2,BIT(16)|BIT(17),BIT(17));
 change(h,SDC_CFG,GENMASK(17,16)|GENMASK(31,24),0xff000000 | (ios->bus_width==MMC_BUS_WIDTH_4?BIT(16):0));
 h->ios_err=clock_set(h,ios->clock);
 if (h->ios_err) dev_err_ratelimited(mmc_dev(mmc),"clock setup failed %d\n",h->ios_err);
 else if (ios->clock<=400000) {
  /* More than 74 idle clocks at identification speed, after pads
   * and the card rail are ready; no extra card commands. */
  usleep_range(2000,3000);
  dev_info(mmc_dev(mmc),"MSDC1 ios %u/%uHz CFG=%08x PS=%08x SDC_CFG=%08x IOCON=%08x\n",
      ios->clock,mmc->actual_clock,rd(h,CFG),rd(h,PS),rd(h,SDC_CFG),rd(h,IOCON));
 }
}
/* CMD/DAT timeout is not a terminal state. Stock msdc_command_resp and
 * msdc_command_start reset the command FSM, clear FIFO and W1C pending
 * flags. Preserve this host's settings, not shared power/clock domains. */
static int recover_host(struct pd10_host *h)
{
 u32 sdc=rd(h,SDC_CFG), iocon=rd(h,IOCON), pads[3], tune=rd(h,TUNE);
 u32 delay0=rd(h,RDDLY0),delay1=rd(h,RDDLY1),p0=rd(h,PATCH0),p1=rd(h,PATCH1),v;
 unsigned int hz=h->hz,i; int rc;
 for(i=0;i<3;i++) pads[i]=rd(h,PAD0+4*i);
 rc=reset_host(h); if(rc) goto fail;
 cd_enable(h);wr(h,IOCON,iocon);wr(h,SDC_CFG,sdc);wr(h,TUNE,tune);
 wr(h,RDDLY0,delay0);wr(h,RDDLY1,delay1);
 for(i=0;i<3;i++) wr(h,PAD0+4*i,pads[i]);
 wr(h,PATCH0,p0); if(h->eco>=4) change(h,PATCH1,0x3f,p1&0x3f);
 if(hz){rc=clock_set(h,hz);if(rc)goto fail;}
 wr(h,INT,rd(h,INT));
 rc=readl_poll_timeout(h->base+STS,v,!(v&GENMASK(1,0)),10,100000);
 dev_info_ratelimited(mmc_dev(h->mmc),"MSDC1 recovery %d CFG=%08x STS=%08x PS=%08x INT=%08x\n",rc,rd(h,CFG),rd(h,STS),rd(h,PS),rd(h,INT));
 if(!rc) return 0;
fail:
 dev_err_ratelimited(mmc_dev(h->mmc),"MSDC1 recovery failed %d\n",rc);
 h->ios_err=rc; return rc;
}
static int response_type(struct mmc_command *c)
{
 /* CMD7 selection uses the controller's R1B encoding in the vendor
  * driver even when the MMC core requests plain R1. */
 if(c->opcode==MMC_SELECT_CARD)return c->arg?7:0;
 if (!(c->flags&MMC_RSP_PRESENT)) return 0;
 if (c->flags&MMC_RSP_136) return 2;
 if (c->flags&MMC_RSP_BUSY) return 7;
 if (!(c->flags&MMC_RSP_CRC)) return 3;
 return 1;
}
static int pio_transfer(struct pd10_host *h,struct mmc_data *d)
{
 unsigned int n=d->blksz*d->blocks, pos=0, avail, k;
 bool write=!!(d->flags&MMC_DATA_WRITE), done=false;
 ktime_t deadline=ktime_add_ms(ktime_get(),2000);
 u32 st,f,v;
 unsigned int loops=1000000;
 if(write)dev_info_ratelimited(mmc_dev(h->mmc),"MSDC1 PIO write data begin bytes=%u\n",n);
 while (loops-- && ktime_before(ktime_get(),deadline)) {
  st=rd(h,INT);
  if (st&DATTO) return -ETIMEDOUT;
  if (st&DATCRC) return -EILSEQ;
  if (st&XFER) done=true;
  f=rd(h,FIFO);
  avail=write ? ((f>>16)&255) : (f&255);
  if (avail>FIFO_BYTES) return -EIO;
  if (write) avail=FIFO_BYTES-avail;
  k=min(avail,n-pos);
  if (k) {
   while(k>=4) {
    if(write) {
     v=(u32)h->buf[pos]|(u32)h->buf[pos+1]<<8|(u32)h->buf[pos+2]<<16|(u32)h->buf[pos+3]<<24;
     wr(h,TX,v);
    } else {
     v=rd(h,RX); h->buf[pos]=v; h->buf[pos+1]=v>>8; h->buf[pos+2]=v>>16; h->buf[pos+3]=v>>24;
    }
    pos+=4; k-=4;
   }
   while(k && (n-pos)<4) {
    k--;
    if(write) writeb(h->buf[pos],h->base+TX);
    else h->buf[pos]=readb(h->base+RX);
    pos++;
   }
  }
  if (pos==n && done) {
   /* Wait for FIFO drain and card DAT0 programming busy, not just
    * controller XFER_COMPL. Sleep so UI and serial remain runnable. */
   if(write && readl_poll_timeout(h->base+FIFO,v,!((v>>16)&255),50,1000000))return -ETIMEDOUT;
   /* Open-ended CMD18 may remain busy until explicit CMD12. */
   if(d->blocks==1&&readl_poll_timeout(h->base+STS,v,!(v&BIT(0)),50,1000000))return -ETIMEDOUT;
   if(write && readl_poll_timeout(h->base+PS,v,v&BIT(16),100,3000000))return -ETIMEDOUT;
   /* The first status sample preceded FIFO drain and the idle waits. */
   st=rd(h,INT);
   if(st&DATTO)return -ETIMEDOUT;
   if(st&DATCRC)return -EILSEQ;
   if(write)dev_info_ratelimited(mmc_dev(h->mmc),"MSDC1 PIO write done bytes=%u PS=%08x\n",pos,rd(h,PS));
   return 0;
  }
  if (done && pos<n && !avail) return -EIO;
  if(!avail || pos==n){if(h->hz>PD10_SAFE_HZ&&pos<n){udelay(2);cond_resched();}else usleep_range(30,60);}else cond_resched();
 }
 return -ETIMEDOUT;
}
static bool write_card_allowed(struct pd10_host *h)
{
 struct mmc_card *c=h->mmc->card; char cid[33];
 if(!READ_ONCE(allow_writes)||!c||!mmc_card_sd(c)) return false;
 snprintf(cid,sizeof(cid),"%08x%08x%08x%08x",c->raw_cid[0],c->raw_cid[1],c->raw_cid[2],c->raw_cid[3]);
 return !strcmp(cid,write_cid);
}
static u32 pd10_stop_error_bits(struct pd10_host *h,struct mmc_command *c)
{
 struct mmc_request *m=h->mrq;
 u32 errors=R1_STATUS(c->resp[0]);
 /* SD Physical Layer 4.3.3 and Linux 5.19 mmc_blk_stop_err_bits():
  * an open-ended CMD18 can report OUT_OF_RANGE in CMD12 after the
  * requested data has arrived. Keep the raw response and every other
  * error bit; never extend this exception to a failed/short read,
  * CMD23-bounded request, write, or the initial data command response. */
 if(m&&c==m->stop&&c->opcode==MMC_STOP_TRANSMISSION&&!c->arg&&
    m->cmd&&m->cmd->opcode==MMC_READ_MULTIPLE_BLOCK&&!m->sbc&&
    !m->cmd->error&&m->data&&!m->data->error&&
    (m->data->flags&MMC_DATA_READ)&&!(m->data->flags&MMC_DATA_WRITE)&&
    m->data->blksz==512&&m->data->blocks>1&&m->data->blocks<=PD10_READ_BLOCKS&&
    m->data->bytes_xfered==m->data->blocks*512U)
  errors&=~R1_OUT_OF_RANGE;
 return errors;
}
static int exec_cmd(struct pd10_host *h, struct mmc_command *c, struct mmc_data *d)
{
 u32 v,raw,resp=response_type(c),busy;
 unsigned int n=0;
 bool trace=(c->opcode==0 || c->opcode==8 || c->opcode==55 || c->opcode==41 || c->opcode==2 || c->opcode==3 || c->opcode==9 || c->opcode==7) && !h->mmc->card;
 bool write=d && (d->flags&MMC_DATA_WRITE);
 int rc;
 if (h->ios_err || !h->hz) return h->ios_err ?: -EIO;
 if(c->opcode==0){h->init_attempt++;rc=init_profile(h);if(rc)return rc;}
 /* No erase, permanent card configuration, password or vendor commands. */
 switch(c->opcode) {
 case 26: case 27: case 28: case 29: case 32: case 33: case 35: case 36:
 case 38: case 42: case 56: return -EOPNOTSUPP;
 default: break;
 }
 if (d) {
  n=d->blksz*d->blocks;
  if(!d->blocks||d->blocks>PD10_READ_BLOCKS||!d->blksz||d->blksz>512||n>sizeof(h->buf))return -EINVAL;
  if(d->blocks>1&&(c->opcode!=MMC_READ_MULTIPLE_BLOCK||d->blksz!=512||write))return -EOPNOTSUPP;
  if(c->opcode==MMC_READ_MULTIPLE_BLOCK&&d->blocks<2)return -EINVAL;
  if(d->flags&MMC_DATA_WRITE) {
   if(!write_card_allowed(h) || c->opcode!=MMC_WRITE_BLOCK) return -EROFS;
   if(sg_copy_to_buffer(d->sg,d->sg_len,h->buf,n)!=n) return -EIO;
  }
  if(fifo_clear(h)) return -ETIMEDOUT;
  wr(h,BLKNUM,d->blocks);
 }
 busy=(c->opcode==MMC_STOP_TRANSMISSION || c->opcode==MMC_SEND_STATUS)?BIT(1):GENMASK(1,0);
 rc=readl_poll_timeout(h->base+STS,v,!(v&busy),10,100000);
 if(rc) {
  pd10_record_failure(h,c,"pre-command-busy",rc);
  dev_warn_ratelimited(mmc_dev(h->mmc),"CMD%u NOT SENT: pre-command busy STS=%08x INT=%08x PS=%08x\n",c->opcode,v,rd(h,INT),rd(h,PS));
  if(recover_host(h)) return rc;
  rc=readl_poll_timeout(h->base+STS,v,!(v&busy),10,100000);if(rc)return rc;
 }
 wr(h,INT,rd(h,INT));
 raw=(c->opcode&63)|(resp<<7);
 if(d) raw|=(d->blocks>1?BIT(12):BIT(11))|(d->blksz<<16)|((d->flags&MMC_DATA_WRITE)?BIT(13):0);
 if(c->opcode==MMC_STOP_TRANSMISSION) raw|=BIT(14);
 if(trace||write)dev_info_ratelimited(mmc_dev(h->mmc),"SD CMD%u TX try=%u raw=%08x arg=%08x cfg=%08x ps=%08x\n",c->opcode,h->init_attempt,raw,c->arg,rd(h,CFG),rd(h,PS));
 wr(h,ARG,c->arg);
 if(c->opcode==MMC_READ_MULTIPLE_BLOCK)h->multi_started=true;
 wr(h,CMD,raw);
 rc=readl_poll_timeout(h->base+INT,v,v&(CMDOK|CMDTO|CMDCRC),10,500000);
 if(rc || (v&(CMDTO|CMDCRC))) {
  int err=(rc || (v&CMDTO))?-ETIMEDOUT:-EILSEQ;
  pd10_record_failure(h,c,"command-response",err);
  dev_warn_ratelimited(mmc_dev(h->mmc),"SD CMD%u %s err=%d INT=%08x STS=%08x PS=%08x RESP=%08x\n",c->opcode,rc?"software timeout":"hardware error",err,v,rd(h,STS),rd(h,PS),rd(h,RESP0));
  wr(h,INT,v&(CMDOK|CMDTO|CMDCRC));
  if(c->opcode!=MMC_READ_MULTIPLE_BLOCK)recover_host(h);
  if(trace&&(c->opcode==8||c->opcode==55))
   dev_info_ratelimited(mmc_dev(h->mmc),"MSDC1 response diagnostic CMD%u CD=%u CMDline=%u DAT=%x CFG=%08x\n",c->opcode,!!(rd(h,PS)&BIT(1)),!!(rd(h,PS)&BIT(24)),(rd(h,PS)>>16)&15,rd(h,CFG));
  return err;
 }
 if((c->opcode==8||c->opcode==55)&&resp&&!h->seen_response&&!h->mmc->card){h->seen_response=true;dev_info(mmc_dev(h->mmc),"MSDC1 CARD RESPONSE CMD%u parent=%lu edge=%s\n",c->opcode,h->parent_hz,h->sampled_falling?"falling":"rising");}
 if(trace||write)dev_info_ratelimited(mmc_dev(h->mmc),"SD CMD%u OK INT=%08x RESP=%08x PS=%08x\n",c->opcode,v,rd(h,RESP0),rd(h,PS));
 if(resp==2) { c->resp[0]=rd(h,RESP0+12); c->resp[1]=rd(h,RESP0+8); c->resp[2]=rd(h,RESP0+4); c->resp[3]=rd(h,RESP0); }
 else if(resp) c->resp[0]=rd(h,RESP0);
 if(d&&(c->opcode==MMC_READ_SINGLE_BLOCK||c->opcode==MMC_READ_MULTIPLE_BLOCK||c->opcode==MMC_WRITE_BLOCK)&&R1_STATUS(c->resp[0])){
  pd10_record_failure(h,c,"command-status",-EIO);
  h->multi_started=false;recover_host(h);return -EIO;
 }
 if(c->opcode==MMC_STOP_TRANSMISSION&&pd10_stop_error_bits(h,c))
  pd10_record_failure(h,c,"stop-status",-EIO);
 wr(h,INT,v&(CMDOK|CMDTO|CMDCRC));
 if(d) {
  rc=pio_transfer(h,d);
  if(!rc && !(d->flags&MMC_DATA_WRITE) && sg_copy_from_buffer(d->sg,d->sg_len,h->buf,n)!=n) rc=-EIO;
  d->error=rc; d->bytes_xfered=rc?0:n;
  if(rc)pd10_record_failure(h,c,"pio-data",rc);
  if(rc) { dev_err_ratelimited(mmc_dev(h->mmc),"CMD%u PIO failed %d arg=%08x blocks=%u blksz=%u INT=%08x STS=%08x FIFO=%08x\n",c->opcode,rc,c->arg,d->blocks,d->blksz,rd(h,INT),rd(h,STS),rd(h,FIFO)); if(c->opcode!=MMC_READ_MULTIPLE_BLOCK)recover_host(h); }
  return 0; /* command itself succeeded; data error reported separately */
 }
 if(resp==7){
  rc=readl_poll_timeout(h->base+STS,v,!(v&BIT(0)),50,1000000);
  if(rc)pd10_record_failure(h,c,"r1b-controller-busy",rc);
  if(!rc){
   rc=readl_poll_timeout(h->base+PS,v,v&BIT(16),50,1000000);
   if(rc)pd10_record_failure(h,c,"r1b-card-busy",rc);
  }
  return rc;
 }
 return 0;
}
/* Qualify faster legacy SDR reads using the same single sector, before
 * allowing the block layer to batch requests. Caller keeps its original
 * slow-speed data; probes have their own SG and cannot alter the request.
 * CRC/timeout or data mismatch latches off faster/multiblock reads. */
static void pd10_downgrade(struct pd10_host *h)
{
 h->io_limit=PD10_SAFE_HZ;h->read_qualified=true;h->read_multi=false;
 if(h->hz>PD10_SAFE_HZ||h->ios_err){
  if(h->ios_err)h->ios_err=recover_host(h);
  if(!h->ios_err)h->ios_err=clock_set(h,PD10_SAFE_HZ);
  if(h->ios_err)h->ios_err=recover_host(h);
 }
 dev_warn_ratelimited(mmc_dev(h->mmc),"PD10 storage fallback: 1 MHz single-sector PIO\n");
}
static void pd10_qualify_reads(struct pd10_host *h,struct mmc_command *c,struct mmc_data *d)
{
 unsigned int goal,step;
 struct scatterlist sg;
 if(h->read_qualified||!h->mmc->card||!d||c->opcode!=MMC_READ_SINGLE_BLOCK||
    d->blksz!=512||d->blocks!=1||d->error||c->error||d->bytes_xfered!=512)return;
 goal=min(h->mmc->ios.clock,h->mmc->f_max);
 if(goal<PD10_SAFE_HZ)return;
 memcpy(h->reference,h->buf,512);
 sg_init_one(&sg,h->probe_buf,512);
 while(h->io_limit<goal){
  struct mmc_command cmd={.opcode=MMC_READ_SINGLE_BLOCK,.arg=c->arg,.flags=c->flags};
  struct mmc_data probe=*d;
  int rc;
  step=pd10_read_step(h->io_limit,goal);
  h->io_limit=step;
  rc=clock_set(h,step);
  if(rc){h->ios_err=rc;pd10_record_failure(h,&cmd,"qualification-clock",rc);pd10_downgrade(h);return;}
  probe.sg=&sg;probe.sg_len=1;probe.error=0;probe.bytes_xfered=0;
  rc=exec_cmd(h,&cmd,&probe);
  if(rc||probe.error||probe.bytes_xfered!=512||memcmp(h->reference,h->probe_buf,512)){
   pd10_record_failure(h,&cmd,"qualification-read",rc?:probe.error?:-EIO);
   pd10_downgrade(h);return;
  }
 }
 h->read_qualified=true;h->read_multi=true;
 dev_info(mmc_dev(h->mmc),"PD10 storage CMD17 read verified: clock=%u Hz; enabling CMD18 trials up to %u blocks PIO (not yet verified); writes remain at <=1 MHz\n",h->mmc->actual_clock,PD10_READ_BLOCKS);
}
static int pd10_read_quirk(struct mmc_card *card,unsigned int direction,int blocks)
{
 struct pd10_host *h=mmc_priv(card->host);
 return pd10_read_multi_count(READ_ONCE(h->read_multi),direction==MMC_DATA_READ,blocks);
}
/* Change clock only when crossing read/write phases, not for each sector.
 * Faster reads do not constitute a validated faster write path. */
static int pd10_data_clock(struct pd10_host *h,struct mmc_data *d)
{
 unsigned int wanted;
 if(!d)return 0;
 if(h->ios_err)return h->ios_err;
 wanted=(d->flags&MMC_DATA_WRITE)?min(h->mmc->ios.clock,PD10_SAFE_HZ):min(h->mmc->ios.clock,h->io_limit);
 if(!wanted||wanted==h->hz)return 0;
 h->ios_err=clock_set(h,wanted);
 if(h->ios_err){pd10_record_failure(h,h->mrq->cmd,"data-clock",h->ios_err);pd10_downgrade(h);}
 return h->ios_err;
}
static void pd10_work(struct work_struct *work)
{
 struct pd10_host *h=container_of(work,struct pd10_host,work);
 struct mmc_request *m=READ_ONCE(h->mrq);
 bool multi=m->cmd->opcode==MMC_READ_MULTIPLE_BLOCK;
 bool read=m->data&&(m->data->flags&MMC_DATA_READ);
 bool block_read=read&&(multi||m->cmd->opcode==MMC_READ_SINGLE_BLOCK);
 u32 status;
 h->multi_started=false;
 if(m->data)m->data->bytes_xfered=0;
 if(m->sbc){m->sbc->error=-EOPNOTSUPP;goto finish;}
 if(multi&&(!m->stop||m->stop->opcode!=MMC_STOP_TRANSMISSION||m->stop->arg)){m->cmd->error=-EINVAL;goto finish;}
 if(m->stop&&(!multi||m->stop->opcode!=MMC_STOP_TRANSMISSION||m->stop->arg)){m->cmd->error=-EOPNOTSUPP;goto finish;}
 m->cmd->error=pd10_data_clock(h,m->data);
 if(m->cmd->error)goto finish;
 m->cmd->error=exec_cmd(h,m->cmd,m->data);
 if(multi&&h->multi_started){
  m->stop->error=exec_cmd(h,m->stop,NULL);
  if(!m->stop->error&&pd10_stop_error_bits(h,m->stop)){
   m->stop->error=-EIO;pd10_record_failure(h,m->stop,"stop-status",m->stop->error);
  }
  if(!m->stop->error){
   m->stop->error=readl_poll_timeout(h->base+STS,status,!(status&BIT(0)),50,1000000);
   if(m->stop->error)pd10_record_failure(h,m->stop,"stop-controller-busy",m->stop->error);
  }
 }
 if(m->cmd->error||(m->data&&m->data->error)||(m->stop&&m->stop->error)){
  int error=m->cmd->error?:(m->data?m->data->error:0)?:(m->stop?m->stop->error:0);
  pd10_record_failure(h,m->stop&&m->stop->error?m->stop:m->cmd,"request",error);
  dev_warn_ratelimited(mmc_dev(h->mmc),"SD request failed CMD%u arg=%08x cmd_err=%d data_err=%d stop_err=%d cmd_resp=%08x stop_resp=%08x bytes=%u (before recovery/fallback)\n",
    m->cmd->opcode,m->cmd->arg,m->cmd->error,m->data?m->data->error:0,m->stop?m->stop->error:0,
    m->cmd->resp[0],m->stop?m->stop->resp[0]:0,m->data?m->data->bytes_xfered:0);
  if(multi){m->data->bytes_xfered=0;recover_host(h);}
  if(block_read&&(h->read_qualified||multi))pd10_downgrade(h);
 }else if(multi&&(m->stop->resp[0]&R1_OUT_OF_RANGE)){
  /* Count only fully successful requests, including all CMD12 busy
   * waits. This is diagnostic evidence, not a transfer qualification. */
  WRITE_ONCE(h->stop_oor_last_resp,m->stop->resp[0]);
  smp_store_release(&h->stop_oor_ignored,READ_ONCE(h->stop_oor_ignored)+1U);
 }else if(block_read&&!multi)pd10_qualify_reads(h,m->cmd,m->data);
 if(m->cmd->error && m->cmd->opcode!=8 && m->cmd->opcode!=5)
  dev_warn_ratelimited(mmc_dev(h->mmc),"CMD%u failed %d INT=%08x STS=%08x\n",m->cmd->opcode,m->cmd->error,rd(h,INT),rd(h,STS));
finish:
 WRITE_ONCE(h->mrq,NULL); mmc_request_done(h->mmc,m);
}
static void pd10_request(struct mmc_host *mmc,struct mmc_request *m)
{
 struct pd10_host *h=mmc_priv(mmc);
 if(WARN_ON_ONCE(READ_ONCE(h->mrq))) { m->cmd->error=-EBUSY; mmc_request_done(mmc,m); return; }
 WRITE_ONCE(h->mrq,m); schedule_work(&h->work);
}
static int pd10_get_cd(struct mmc_host *mmc)
{
 struct pd10_host *h=mmc_priv(mmc);u32 ps=rd(h,PS);
 /* Stock PD10 msdc_tasklet_card c0335b68..c0335b70: invert PS[1]. */
 return READ_ONCE(force_scan)?1:!(ps&BIT(1));
}
static int pd10_card_busy(struct mmc_host *mmc)
{ struct pd10_host *h=mmc_priv(mmc);return !(rd(h,PS)&BIT(16)); }
/* Read-only live diagnostic. No raw-register write interface. */
static ssize_t sd_status_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 u32 stop_oor_count=smp_load_acquire(&h->stop_oor_ignored);
 u32 stop_oor_resp=READ_ONCE(h->stop_oor_last_resp);
 u32 ps=rd(h,PS);
 int n=sysfs_emit(buf,"CD=%u %s CMD=%u DAT=%x PS=%08x CARD=%u FORCE=%u CLOCK=%u WIDTH=%u READ_MULTI=%u\n",
   !!(ps&BIT(1)),ps&BIT(1)?"ABSENT":"PRESENT",!!(ps&BIT(24)),(ps>>16)&15,
   ps,!!READ_ONCE(mmc->card),READ_ONCE(force_scan),mmc->actual_clock,1U<<mmc->ios.bus_width,READ_ONCE(h->read_multi));
 n+=pd10_failure_status(h,buf,n);
 return n+sysfs_emit_at(buf,n,"SD_STOP_OOR_IGNORED count=%u last_resp=%08x\n",
   stop_oor_count,stop_oor_resp);
}
static DEVICE_ATTR_RO(sd_status);
static int pd10_get_ro(struct mmc_host *mmc) { return 0; } /* writes gated in exec_cmd after marker */
static const struct mmc_host_ops ops={.request=pd10_request,.set_ios=pd10_set_ios,.get_cd=pd10_get_cd,.get_ro=pd10_get_ro,.multi_io_quirk=pd10_read_quirk,.card_busy=pd10_card_busy};
static void pd10_clock_release(void *data)
{ clk_disable_unprepare(data); }
static int pd10_probe(struct platform_device *pdev)
{
 struct mmc_host *mmc;
 struct pd10_host *h;
 int rc;
 if(!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 mmc=mmc_alloc_host(sizeof(*h),&pdev->dev);
 if(!mmc) return -ENOMEM;
 h=mmc_priv(mmc); h->mmc=mmc; h->io_limit=PD10_SAFE_HZ; INIT_WORK(&h->work,pd10_work);
 h->base=devm_platform_ioremap_resource(pdev,0);
 if(IS_ERR(h->base)){rc=PTR_ERR(h->base);goto free;}
 h->clock=devm_clk_get(&pdev->dev,"source");
 if(IS_ERR(h->clock)){rc=dev_err_probe(&pdev->dev,PTR_ERR(h->clock),"MSDC1 clock provider unavailable\n");goto free;}
 h->vmmc=devm_regulator_get_optional(&pdev->dev,"vmmc");
 if(IS_ERR(h->vmmc)){rc=dev_err_probe(&pdev->dev,PTR_ERR(h->vmmc),"VMCH rail unavailable\n");goto free;}
 h->vqmmc=devm_regulator_get_optional(&pdev->dev,"vqmmc");
 if(IS_ERR(h->vqmmc)){rc=dev_err_probe(&pdev->dev,PTR_ERR(h->vqmmc),"VGP rail unavailable\n");goto free;}
 /* Request the exact board voltages independently of PMIC registration.
  * Provider permits the verified stock VGP transition only if SW-owned. */
 rc=regulator_set_voltage(h->vqmmc,3300000,3300000);
 if(rc){dev_err(&pdev->dev,"PD10 SD VGP 3.3V request failed %d\n",rc);goto free;}
 rc=regulator_set_voltage(h->vmmc,3300000,3300000);
 if(rc){dev_err(&pdev->dev,"PD10 SD VMCH 3.3V request failed %d\n",rc);goto free;}
 if(regulator_get_voltage(h->vmmc)!=3300000 || regulator_get_voltage(h->vqmmc)!=3300000){
  rc=-EPERM;dev_err(&pdev->dev,"PD10 SD rails not both 3.3V after request\n");goto free;
 }
 rc=regulator_enable(h->vqmmc);if(rc){dev_err(&pdev->dev,"PD10 SD VGP enable failed %d\n",rc);goto free;}
 rc=regulator_enable(h->vmmc);if(rc){dev_err(&pdev->dev,"PD10 SD VMCH enable failed %d\n",rc);goto free;}
 dev_info(&pdev->dev,"PD10 SD rails enabled: VMCH=%d uV VGP=%d uV\n",regulator_get_voltage(h->vmmc),regulator_get_voltage(h->vqmmc));
 /* Rails remain enabled for bring-up; never disable a shared supply. */
 mdelay(5);
 rc=clk_prepare_enable(h->clock);
 if(rc){dev_err(&pdev->dev,"MSDC1 clock enable failed %d\n",rc);goto free;}
 rc=devm_add_action_or_reset(&pdev->dev,pd10_clock_release,h->clock);
 if(rc) goto free;
 h->parent_hz=clk_get_rate(h->clock);
 if(h->parent_hz!=197000000){rc=-EINVAL;goto free;}
 rc=pd10_hw_init(h);
 if(rc){dev_err(&pdev->dev,"MSDC1 init failed %d\n",rc);goto free;}
 rc=pd10_card_reset(h);if(rc){dev_err(&pdev->dev,"MSDC1 card reset failed %d\n",rc);goto free;}
 cd_enable(h);msleep(20);cd_report(h,"initial");
 dev_info(&pdev->dev,"MSDC1 PIO legacy SD only: cfg=%08x parent=%lu Hz; PMIC rails checked\n",rd(h,CFG),h->parent_hz);
 mmc->ops=&ops; mmc->f_min=200000; mmc->f_max=pd10_read_cap(sd_max_hz,12000000U);
 mmc->caps=MMC_CAP_4_BIT_DATA|MMC_CAP_NEEDS_POLL;
 mmc->ocr_avail=MMC_VDD_32_33|MMC_VDD_33_34;
 mmc->caps2=MMC_CAP2_NO_SDIO|MMC_CAP2_NO_MMC;
 mmc->max_blk_count=PD10_READ_BLOCKS; mmc->max_blk_size=512; mmc->max_req_size=sizeof(h->buf);
 mmc->max_seg_size=mmc->max_req_size; mmc->max_segs=PD10_READ_BLOCKS;
 platform_set_drvdata(pdev,mmc);
 rc=mmc_add_host(mmc); if(rc) goto free;
 rc=device_create_file(&pdev->dev,&dev_attr_sd_status);
 if(rc)dev_warn(&pdev->dev,"MSDC1 live status unavailable: %d\n",rc);
 return 0;
free: mmc_free_host(mmc); return rc;
}
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,11,0)
static void pd10_remove(struct platform_device *pdev)
#else
static int pd10_remove(struct platform_device *pdev)
#endif
{
 struct mmc_host *mmc=platform_get_drvdata(pdev);
 struct pd10_host *h=mmc_priv(mmc);
 device_remove_file(&pdev->dev,&dev_attr_sd_status);
 mmc_remove_host(mmc); cancel_work_sync(&h->work); mmc_free_host(mmc);
#if LINUX_VERSION_CODE < KERNEL_VERSION(6,11,0)
 return 0;
#endif
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-msdc1-pio"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver pd10_driver={.probe=pd10_probe,.remove=pd10_remove,.driver={.name="pd10-msdc-pio",.of_match_table=ids}};
module_platform_driver(pd10_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 MSDC1 qualified PIO multiblock reads and gated single writes");
