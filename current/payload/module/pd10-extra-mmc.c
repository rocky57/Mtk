// SPDX-License-Identifier: GPL-2.0-only
/* PD10 isolated legacy eMMC / SDIO (PIO and opt-in basic DMA) host port, derived from working MSDC-lab.
 * eMMC state writes restricted to verified ANDROID tail, no permanent EXT_CSD changes.
 * SDIO enumeration and validated volatile MT6620 ROM boot packets.
 * No PMIC, boot-area, partition-table, or firmware writes. */
#include <linux/module.h>
#include <linux/clk.h>
#include <linux/version.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#include <linux/ktime.h>
#include <linux/hrtimer.h>
#include <linux/workqueue.h>
#include <linux/kthread.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/completion.h>
#include <linux/scatterlist.h>
#include <linux/dma-mapping.h>
#include <linux/mmc/host.h>
#include <linux/mmc/mmc.h>
#include <linux/mmc/card.h>
#include "pd10-extra-policy.h"
#include "pd10-sdio-runtime.h"
#include "pd10-emmc-state.h"
#include "pd10-read-policy.h"
static unsigned int emmc_max_hz=PD10_SAFE_HZ;
module_param(emmc_max_hz,uint,0400);
MODULE_PARM_DESC(emmc_max_hz,"Legacy eMMC read cap, 1..26 MHz; qualified reads only");
static bool emmc_state_rw;
module_param(emmc_state_rw,bool,0400);
MODULE_PARM_DESC(emmc_state_rw,"Allow only PD10 ANDROID state/scratch writes on verified eMMC");
static unsigned int sdio_max_hz=1000000;
module_param(sdio_max_hz,uint,0400);
MODULE_PARM_DESC(sdio_max_hz,"SDIO-only maximum clock, 1..25 MHz; default known 1 MHz");
static bool wlan_runtime;
module_param(wlan_runtime,bool,0400);
MODULE_PARM_DESC(wlan_runtime,"MT6620 runtime CMD52/CMD53 (native WLAN driver only)");
#include <linux/slab.h>
#include <linux/regulator/consumer.h>
#include <linux/gpio/consumer.h>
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
#define SDIOIRQ BIT(7)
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
#define DMA_SA 0x90
#define DMA_CTRL 0x98
#define DMA_CFG 0x9c
#define DMA_START BIT(0)
#define DMA_STOP BIT(1)
#define DMA_ACTIVE BIT(0)
#define DMA_DESC_CHECK BIT(1)
#include "pd10-dma-policy.h"
#define VERSION 0x100
#define ECO 0x104
struct pd10_host {
 struct mmc_host *mmc;
 void __iomem *base;
 struct clk *clock;
 bool sdio;
 bool wmt_hold,host_added,emmc_wide;
 struct mutex wmt_lock;
 bool ext_seen,cache_active,write_failed,multi_started,ota_recovery_unlocked,ota_full_unlocked,state_rw;
 bool reinit_cid_ok;
 struct mutex layout_lock;
 struct pd10_emmc_layout layout;
 unsigned int layout_generation,ext_refreshes;
 u8 part_config;
 u32 eco;
 unsigned long parent_hz;
 struct work_struct work;
 struct task_struct *sdio_poll_task;
 spinlock_t int_lock;
 struct completion dma_done;
 int irq;
 u32 dma_int_sta;
 bool dma_irq_broken;
 atomic_t sdio_irq_en;
 atomic_t sdio_hw_irqs;
 atomic_t dma_hw_irqs;
 atomic_t sdio_poll_runs;
 unsigned long sdio_last_xfer;
 struct mmc_request *mrq;
 int ios_err;
 unsigned int hz;
 unsigned int init_attempt;
 bool seen_response;
 bool sampled_falling;
 bool first_user_read;
 unsigned int io_limit;
 bool read_qualified,read_multi;
 u8 reference[512],probe_buf[512];
 struct device *dma_dev;
 void *dma_buf;
 dma_addr_t dma_addr;
 bool dma_poisoned;
 u8 buf[PD10_SDIO_RUNTIME_MAX];
};
static inline u32 rd(struct pd10_host *h, unsigned int r) { return readl(h->base+r); }
static inline void wr(struct pd10_host *h, unsigned int r, u32 v) { writel(v,h->base+r); }
static void change(struct pd10_host *h, unsigned int r, u32 mask, u32 v)
{ wr(h,r,(rd(h,r)&~mask)|(v&mask)); }
static int fifo_clear(struct pd10_host *h)
{
 u32 v;
 change(h,FIFO,CLR,CLR);
 if(readl_poll_timeout_atomic(h->base+FIFO,v,!(v&CLR),10,100000)){
  dev_err(mmc_dev(h->mmc),"MSDC-lab FIFO clear timeout CFG=%08x FIFO=%08x\n",rd(h,CFG),v);return -ETIMEDOUT;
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
  dev_err(mmc_dev(h->mmc),"MSDC-lab reset timeout CFG=%08x FIFO=%08x\n",v,rd(h,FIFO));return -ETIMEDOUT;
 }
 wr(h,INTEN,0);
 wr(h,INT,h->sdio?(rd(h,INT)&~SDIOIRQ):rd(h,INT));
 change(h,CFG,MODE|PIO|CKDRVEN,MODE|PIO|CKDRVEN);
 return fifo_clear(h);
}
static int pd10_hw_init(struct pd10_host *h)
{
 int rc; u32 patch; unsigned int i;
 h->eco=rd(h,ECO); if(h->eco>255) return -ENODEV;
 dev_info(mmc_dev(h->mmc),"MSDC-lab version=%08x eco=%u pads-before=%08x/%08x/%08x\n",rd(h,VERSION),h->eco,rd(h,PAD0),rd(h,PAD1),rd(h,PAD2));
 dev_info(mmc_dev(h->mmc),"MSDC-lab before reset CFG=%08x FIFO=%08x PS=%08x\n",rd(h,CFG),rd(h,FIFO),rd(h,PS));
 rc=reset_host(h);
 if(rc){
  u32 v,div=DIV_ROUND_UP(h->parent_hz,4*400000U);
  /* One bounded retry with a known low source clock. No other
   * register blocks, PLLs or controllers are reset. */
  dev_warn(mmc_dev(h->mmc),"MSDC-lab reset/FIFO retry at <=400kHz\n");
  change(h,CFG,MODE|CKPDN|DIVMASK|MODMASK,MODE|CKPDN|(div<<8));
  if(readl_poll_timeout_atomic(h->base+CFG,v,v&CKSTB,10,100000)){
   dev_err(mmc_dev(h->mmc),"MSDC-lab retry clock unstable CFG=%08x\n",v);return -ETIMEDOUT;
  }
  rc=reset_host(h);if(rc)return rc;
 }
 dev_info(mmc_dev(h->mmc),"MSDC-lab reset/FIFO OK CFG=%08x FIFO=%08x\n",rd(h,CFG),rd(h,FIFO));
 change(h,PS,BIT(0),0); /* fixed/non-removable device, no CD pin */
 /* Stock platform data: host0 drive 0, host3 drive 4 for all groups. */
 for(i=0;i<3;i++) wr(h,PAD0+4*i,(i?0x000e0000:0x000d0000)|(h->sdio?0x44:0));
 wr(h,TUNE,0); wr(h,RDDLY0,0); wr(h,RDDLY1,0); wr(h,IOCON,BIT(1)|BIT(2)); h->sampled_falling=true;
 patch=0x003c000f|BIT(30); if(h->eco>=4) patch|=BIT(6);
 wr(h,PATCH0,patch); if(h->eco>=4) {
  /* Stock MSDC-lab ECO > 3 uses two separate field writes. */
  change(h,PATCH1,0x07,0x02);
  change(h,PATCH1,0x38,0x08);
 }
 change(h,SDC_CFG,BIT(19)|BIT(20),h->sdio?(BIT(19)|BIT(20)):0);
 dev_info(mmc_dev(h->mmc),"MSDC-lab pad/patch initialized %08x/%08x/%08x patch=%08x/%08x\n",rd(h,PAD0),rd(h,PAD1),rd(h,PAD2),rd(h,PATCH0),rd(h,PATCH1));
 return 0;
}
static int clock_set(struct pd10_host *h,unsigned int hz)
{
 u32 v,div;
 if (!hz) { change(h,CFG,CKPDN,0); h->hz=0; h->mmc->actual_clock=0; return 0; }
 hz=min(hz,h->sdio?clamp(sdio_max_hz,1000000U,25000000U):h->io_limit);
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
  dev_err_ratelimited(mmc_dev(h->mmc),"MSDC-lab CKSTB timeout CFG=%08x div=%u hz=%u\n",v,div,hz);return -ETIMEDOUT;
 }
 change(h,CFG,MODE|PIO|CKDRVEN|CKPDN,MODE|PIO|CKDRVEN|CKPDN);
 v=rd(h,CFG);
 if ((v&(MODE|PIO|CKDRVEN|CKPDN|CKSTB|DIVMASK|MODMASK)) !=
     (MODE|PIO|CKDRVEN|CKPDN|CKSTB|(div<<8))) {
  dev_err(mmc_dev(h->mmc),"MSDC-lab clock readback mismatch CFG=%08x div=%u\n",v,div);
  return -EIO;
 }
 h->hz=hz;
 /* Rate derived from the mux and the nominal hardware source rate. */
 h->mmc->actual_clock=h->parent_hz/(4*div);
 return 0;
}
static void pd10_set_ios(struct mmc_host *mmc,struct mmc_ios *ios)
{
 struct pd10_host *h=mmc_priv(mmc);
 if(h->dma_poisoned){h->ios_err=-EIO;return;}
 if (ios->power_mode==MMC_POWER_OFF || !ios->clock) {
  if(!h->sdio&&ios->power_mode==MMC_POWER_OFF){h->io_limit=PD10_SAFE_HZ;h->read_qualified=false;h->read_multi=false;}
  clock_set(h,0); h->ios_err=0; return;
 }
 /* Stock host0 is wired for eight DAT pins. Linux MMC core verifies
  * EXT_CSD after the width switch; retain legacy timings and clock. */
 if (ios->bus_width!=MMC_BUS_WIDTH_1 &&
     !((h->sdio||h->emmc_wide)&&ios->bus_width==MMC_BUS_WIDTH_4)&&
     !(h->emmc_wide&&ios->bus_width==MMC_BUS_WIDTH_8)) { h->ios_err=-EINVAL; return; }
 change(h,PAD1,BIT(16)|BIT(17),BIT(17)); change(h,PAD2,BIT(16)|BIT(17),BIT(17));
 change(h,SDC_CFG,GENMASK(17,16)|GENMASK(31,24),0xff000000 | (ios->bus_width==MMC_BUS_WIDTH_8?BIT(17):ios->bus_width==MMC_BUS_WIDTH_4?BIT(16):0));
 h->ios_err=clock_set(h,ios->clock);
 if (h->ios_err) dev_err_ratelimited(mmc_dev(mmc),"clock setup failed %d\n",h->ios_err);
 else if (ios->clock<=400000) {
  /* More than 74 idle clocks at identification speed, after pads
   * and the card rail are ready; no extra card commands. */
  usleep_range(2000,3000);
  dev_info(mmc_dev(mmc),"MSDC-lab ios %u/%uHz CFG=%08x PS=%08x SDC_CFG=%08x IOCON=%08x\n",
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
 change(h,PS,BIT(0),0);wr(h,IOCON,iocon);wr(h,SDC_CFG,sdc);wr(h,TUNE,tune);
 wr(h,RDDLY0,delay0);wr(h,RDDLY1,delay1);
 for(i=0;i<3;i++) wr(h,PAD0+4*i,pads[i]);
 wr(h,PATCH0,p0); if(h->eco>=4) change(h,PATCH1,0x3f,p1&0x3f);
 if(hz){rc=clock_set(h,hz);if(rc)goto fail;}
 wr(h,INT,h->sdio?(rd(h,INT)&~SDIOIRQ):rd(h,INT));
 if(h->sdio && h->irq>0 && atomic_read(&h->sdio_irq_en)){
  unsigned long flags;
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,SDIOIRQ,SDIOIRQ);
  spin_unlock_irqrestore(&h->int_lock,flags);
 }
 rc=readl_poll_timeout(h->base+STS,v,!(v&GENMASK(1,0)),10,100000);
 dev_info_ratelimited(mmc_dev(h->mmc),"MSDC-lab recovery %d CFG=%08x STS=%08x PS=%08x INT=%08x\n",rc,rd(h,CFG),rd(h,STS),rd(h,PS),rd(h,INT));
 if(!rc) return 0;
fail:
 dev_err_ratelimited(mmc_dev(h->mmc),"MSDC-lab recovery failed %d\n",rc);
 h->ios_err=rc; return rc;
}
static int response_type(struct mmc_command *c)
{
 /* The vendor controller requires R1B for CMD7 selection even when the
  * MMC core requests plain R1. De-selection (arg=0) has no response. */
 if(c->opcode==MMC_SELECT_CARD)return c->arg?7:0;
 if (!(c->flags&MMC_RSP_PRESENT)) return 0;
 if (c->flags&MMC_RSP_136) return 2;
 if (c->flags&MMC_RSP_BUSY) return 7;
 if (!(c->flags&MMC_RSP_CRC)) return 3;
 return 1;
}
/* Short busy-poll (<=500 us) for fast CMD/FIFO/DMA edges, then usleep_range. */
static int pd10_poll_fast(void __iomem *reg,u32 mask,bool any_set,u32 *out,unsigned int busy_us,unsigned int timeout_us)
{
 ktime_t end=ktime_add_us(ktime_get(),timeout_us);
 unsigned int waited=0, cap=busy_us>500U?500U:busy_us;
 u32 v;
 for(;;){
  v=readl(reg);
  if(any_set?!!(v&mask):!(v&mask)){*out=v;return 0;}
  if(!ktime_before(ktime_get(),end)){*out=v;return -ETIMEDOUT;}
  if(waited<cap){
   udelay(5);waited+=5;
   if((waited%100U)==0)cond_resched();
  }else usleep_range(50,100);
 }
}
static int pio_transfer(struct pd10_host *h,struct mmc_data *d)
{
 unsigned int n=d->blksz*d->blocks, pos=0, avail, k, before;
 bool write=!!(d->flags&MMC_DATA_WRITE), done=false;
 ktime_t deadline=ktime_add_ms(ktime_get(),2000);
 u32 st,f,v;
 unsigned int loops=h->sdio?100000:1000000;
 if(write&&!h->sdio)dev_dbg(mmc_dev(h->mmc),"%s PIO write data begin bytes=%u\n",h->sdio?"SDIO HIF":"eMMC",n);
 while (loops-- && ktime_before(ktime_get(),deadline)) {
  before=pos;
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
   if(write && pd10_poll_fast(h->base+FIFO,255U<<16,false,&v,2000,1000000))return -ETIMEDOUT;
   if((h->sdio||d->blocks==1)&&pd10_poll_fast(h->base+STS,BIT(0),false,&v,2000,1000000))return -ETIMEDOUT;
   /* Re-read after the final FIFO access and idle wait. The earlier
    * sample can miss a late CRC/timeout while those bytes complete. */
   st=rd(h,INT);
   if(st&DATTO)return -ETIMEDOUT;
   if(st&DATCRC)return -EILSEQ;
   /* SDIO does not use SD-memory DAT0 programming busy. */
   if(write&&!h->sdio)dev_dbg(mmc_dev(h->mmc),"%s PIO write done bytes=%u PS=%08x\n",h->sdio?"SDIO HIF":"eMMC",pos,rd(h,PS));
   return 0;
  }
  if (done && pos<n && !avail) return -EIO;
  if(pos==before || pos==n){udelay(2);cond_resched();}else cond_resched();
 }
 return -ETIMEDOUT;
}
/* MT6575 vendor basic DMA: mode selected before command, start after
 * command response; length lives in CTRL[31:16], not a later SoC register.
 * Only a bounded, coherent 32-bit bounce buffer can be addressed. */
static int dma_transfer(struct pd10_host *h,struct mmc_data *d,unsigned int n)
{
 u32 st=0,v;int rc,stop_rc;
 bool write=!!(d->flags&MMC_DATA_WRITE);
 wr(h,DMA_SA,lower_32_bits(h->dma_addr));
 change(h,DMA_CFG,DMA_DESC_CHECK,0);
 wr(h,DMA_CTRL,pd10_dma_ctrl(n));
 dma_wmb();
 if(h->sdio && h->irq>0 && !h->dma_irq_broken){
  unsigned long flags;
  reinit_completion(&h->dma_done);
  h->dma_int_sta=0;
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,XFER|DATTO|DATCRC,XFER|DATTO|DATCRC);
  spin_unlock_irqrestore(&h->int_lock,flags);
  wr(h,DMA_CTRL,pd10_dma_ctrl(n)|DMA_START);
  if(wait_for_completion_timeout(&h->dma_done,msecs_to_jiffies(20))){
   st=READ_ONCE(h->dma_int_sta);
   rc=0;
  }else{
   spin_lock_irqsave(&h->int_lock,flags);
   change(h,INTEN,XFER|DATTO|DATCRC,0);
   spin_unlock_irqrestore(&h->int_lock,flags);
   h->dma_irq_broken=true;
   rc=pd10_poll_fast(h->base+INT,XFER|DATTO|DATCRC,true,&st,4000,2000000);
  }
 }else{
  wr(h,DMA_CTRL,pd10_dma_ctrl(n)|DMA_START);
  rc=pd10_poll_fast(h->base+INT,XFER|DATTO|DATCRC,true,&st,4000,2000000);
 }
 if(st&DATTO)rc=-ETIMEDOUT;else if(st&DATCRC)rc=-EILSEQ;
 wr(h,DMA_CTRL,pd10_dma_ctrl(n)|DMA_STOP);
 stop_rc=pd10_poll_fast(h->base+DMA_CFG,DMA_ACTIVE,false,&v,1000,100000);
 if(stop_rc){
  /* Never reuse or free memory while the engine might own it. */
  h->dma_poisoned=true;h->ios_err=-EIO;
  dev_err(mmc_dev(h->mmc),"MSDC DMA did not stop; host and buffer quarantined until reboot\n");
  return -EIO;
 }
 change(h,CFG,PIO,PIO);
 /* Catch errors that arrived while the engine was stopping. */
 st|=rd(h,INT);wr(h,INT,st&(XFER|DATTO|DATCRC));
 if(st&DATTO)rc=-ETIMEDOUT;else if(st&DATCRC)rc=-EILSEQ;
 if(!rc && !(st&XFER))rc=-EIO;
 if(rc)dev_err_ratelimited(mmc_dev(h->mmc),"MSDC DMA data failure err=%d INT(snapshot)=%08x STS=%08x FIFO=%08x bytes=%u\n",
   rc,st,rd(h,STS),rd(h,FIFO),n);
 /* For CMD18/CMD25 the card remains in DATA/RCV until CMD12. */
 if(!rc&&(h->sdio||d->blocks==1))rc=pd10_poll_fast(h->base+STS,BIT(0),false,&v,2000,1000000);
 if(!rc&&!write){dma_rmb();memcpy(h->buf,h->dma_buf,n);}
 if(!rc)dev_dbg(mmc_dev(h->mmc),"MSDC basic DMA transfer complete bytes=%u write=%u\n",n,write);
 return rc;
}
static void dma_release(struct pd10_host *h)
{
 if(h->dma_buf&&!h->dma_poisoned)
  dma_free_coherent(h->dma_dev,sizeof(h->buf),h->dma_buf,h->dma_addr);
}
static void pd10_invalidate_ext_csd(struct pd10_host *h)
{
 h->reinit_cid_ok=false;
 mutex_lock(&h->layout_lock);
 h->ext_seen=false;h->cache_active=true;h->layout.valid=0;
 h->layout.mbr_lba=PD10_MBR_UNKNOWN;
 mutex_unlock(&h->layout_lock);
}
static int exec_cmd(struct pd10_host *h, struct mmc_command *c, struct mmc_data *d)
{
 u32 v,raw,resp=response_type(c),busy;
 unsigned int n=0;
 bool trace=(c->opcode==0 || c->opcode==1 || c->opcode==2 || c->opcode==5 || c->opcode==8 || c->opcode==3 || c->opcode==9 || c->opcode==7) && !h->mmc->card;
 bool write=d && (d->flags&MMC_DATA_WRITE),use_dma=false;
 bool fast_pio=!h->sdio && (READ_ONCE(h->ota_recovery_unlocked) || READ_ONCE(h->ota_full_unlocked) || h->state_rw);
 int rc;
 if(!h->sdio && c->opcode==6) trace=true;
 if(!h->sdio&&(c->opcode==18||c->opcode==25)&&(!d||d->blksz!=512||d->blocks<2||(c->opcode==25&&!h->dma_buf&&(!fast_pio||d->blocks>PD10_READ_BLOCKS))))return -EOPNOTSUPP;
 if(h->dma_poisoned)return -EIO;
 if (h->ios_err || !h->hz) return h->ios_err ?: -EIO;
 /* Reject all unsupported or persistent commands before touching MMIO. */
 rc=pd10_extra_policy(h->sdio,c->opcode,c->arg,!!d,write,h->ext_seen,h->part_config);
 if(rc&&pd10_emmc_wide_ok(h->emmc_wide,h->sdio,c->opcode,c->arg,!!d,write,h->ext_seen,h->part_config))rc=0;
 if(!h->sdio&&write&&d){
  struct mmc_card *card=h->mmc->card;
  if(card&&mmc_card_mmc(card)&&!strcmp(card->cid.prod_name,"M4G1FB")&&
     !card->ext_csd.cache_ctrl&&(
       pd10_emmc_write_ok_at(emmc_state_rw&&!h->write_failed&&h->layout.valid,
         h->ext_seen&&!(h->part_config&7),mmc_card_is_blockaddr(card),!h->cache_active,
         card->ext_csd.sectors,c->opcode,c->arg,d->blksz,d->blocks,!!h->dma_buf,h->layout.mbr_lba) ||
       pd10_emmc_recovery_write_ok_at(READ_ONCE(h->ota_recovery_unlocked)&&!h->write_failed&&h->layout.valid,
         h->ext_seen&&!(h->part_config&7),mmc_card_is_blockaddr(card),!h->cache_active,
         card->ext_csd.sectors,c->opcode,c->arg,d->blksz,d->blocks,!!h->dma_buf,h->layout.mbr_lba) ||
       pd10_emmc_full_ota_write_ok_at(READ_ONCE(h->ota_full_unlocked)&&!h->write_failed&&h->layout.valid,
         h->ext_seen&&!(h->part_config&7),mmc_card_is_blockaddr(card),!h->cache_active,
         card->ext_csd.sectors,c->opcode,c->arg,d->blksz,d->blocks,!!h->dma_buf,h->layout.mbr_lba)))rc=0;
 }
 if(h->sdio&&wlan_runtime){
  bool runtime_ok=pd10_sdio_runtime_ok(c->opcode,c->arg,!!d,write,d?d->blksz:0,d?d->blocks:0);
  /* CMD53 runtime never falls back to the diagnostic read whitelist.
   * CMD52 still permits the standard CCCR/FBR setup in the base policy. */
  if(c->opcode==53)rc=runtime_ok?0:-EPERM;
  else if(c->opcode==52&&runtime_ok)rc=0;
 }
 if(rc){
  if(!h->sdio && c->opcode==6)
   dev_info_ratelimited(mmc_dev(h->mmc),"eMMC CMD6 POLICY blocked arg=%08x index=%u value=%u set=%u err=%d ext=%u part=%u (not sent)\n",c->arg,(c->arg>>16)&255,(c->arg>>8)&255,c->arg&255,rc,h->ext_seen,h->part_config&7);
  return rc;
 }
 if(!h->sdio && c->opcode==6)
  dev_info(mmc_dev(h->mmc),"eMMC CMD6 POLICY allowed arg=%08x\n",c->arg);
 if(c->opcode==0){
  h->init_attempt++;pd10_invalidate_ext_csd(h);
  usleep_range(2000,3000);
 }
 if (d) {
  if(!d->blocks||d->blocks>h->mmc->max_blk_count||!d->blksz||d->blksz>512)return -EINVAL;
  n=d->blksz*d->blocks;
  if(n>sizeof(h->buf)||(!h->sdio&&(d->blksz!=512||(c->opcode!=18&&c->opcode!=25&&d->blocks!=1))))return -EINVAL;
  if(write) {
   if(sg_copy_to_buffer(d->sg,d->sg_len,h->buf,n)!=n)return -EIO;
   if(h->sdio&&!(wlan_runtime&&pd10_sdio_runtime_ok(c->opcode,c->arg,1,1,d->blksz,d->blocks)) &&
      !pd10_fw_wire_ok(c->arg,h->buf,n,d->blksz,d->blocks))return -EPERM;
  }else if((d->blocks!=1||n>512)&&!((!h->sdio&&c->opcode==18)||
      (h->sdio&&wlan_runtime&&pd10_sdio_runtime_ok(c->opcode,c->arg,1,0,d->blksz,d->blocks))))return -EOPNOTSUPP;
  use_dma=h->dma_buf&&pd10_dma_eligible(c->opcode,n,h->sdio);
  if(!h->sdio&&c->opcode==25&&!use_dma&&(!fast_pio||d->blocks>PD10_READ_BLOCKS))return -EOPNOTSUPP;
  if(use_dma){
   if(rd(h,DMA_CFG)&DMA_ACTIVE){h->dma_poisoned=true;h->ios_err=-EIO;return -EIO;}
   if(write)memcpy(h->dma_buf,h->buf,n);
  }
  if(fifo_clear(h)) return -ETIMEDOUT;
  wr(h,BLKNUM,d->blocks);
 }
 busy=(c->opcode==MMC_STOP_TRANSMISSION || c->opcode==MMC_SEND_STATUS)?BIT(1):GENMASK(1,0);
 rc=pd10_poll_fast(h->base+STS,busy,false,&v,1000,100000);
 if(rc) {
  dev_warn_ratelimited(mmc_dev(h->mmc),"CMD%u NOT SENT: pre-command busy STS=%08x INT=%08x PS=%08x\n",c->opcode,v,rd(h,INT),rd(h,PS));
  if(recover_host(h)) return rc;
  rc=pd10_poll_fast(h->base+STS,busy,false,&v,1000,100000);if(rc)return rc;
 }
 if(use_dma)change(h,CFG,PIO,0);
 wr(h,INT,h->sdio?(rd(h,INT)&~SDIOIRQ):rd(h,INT));
 raw=(c->opcode&63)|(resp<<7);
 if(d) raw|=(d->blocks>1?BIT(12):BIT(11))|(d->blksz<<16)|((d->flags&MMC_DATA_WRITE)?BIT(13):0);
 if(c->opcode==MMC_STOP_TRANSMISSION) raw|=BIT(14);
 if(trace)dev_info_ratelimited(mmc_dev(h->mmc),"MMC/SDIO CMD%u TX try=%u raw=%08x arg=%08x cfg=%08x ps=%08x\n",c->opcode,h->init_attempt,raw,c->arg,rd(h,CFG),rd(h,PS));
 wr(h,ARG,c->arg);
 if(!h->sdio&&(c->opcode==18||c->opcode==25))h->multi_started=true;
 wr(h,CMD,raw);
 rc=pd10_poll_fast(h->base+INT,CMDOK|CMDTO|CMDCRC,true,&v,2000,500000);
 if(rc || (v&(CMDTO|CMDCRC))) {
  int err=(rc || (v&CMDTO))?-ETIMEDOUT:-EILSEQ;
  dev_warn_ratelimited(mmc_dev(h->mmc),"MMC/SDIO CMD%u %s err=%d INT=%08x STS=%08x PS=%08x RESP=%08x\n",c->opcode,rc?"software timeout":"hardware error",err,v,rd(h,STS),rd(h,PS),rd(h,RESP0));
  wr(h,INT,v&(CMDOK|CMDTO|CMDCRC));
  if(!h->sdio&&(c->opcode==18||c->opcode==25))change(h,CFG,PIO,PIO);
  else recover_host(h);
  if(trace&&(c->opcode==8||c->opcode==55))
   dev_info_ratelimited(mmc_dev(h->mmc),"MSDC-lab response diagnostic CMD%u CD=%u CMDline=%u DAT=%x CFG=%08x\n",c->opcode,!!(rd(h,PS)&BIT(1)),!!(rd(h,PS)&BIT(24)),(rd(h,PS)>>16)&15,rd(h,CFG));
  return err;
 }
 if((c->opcode==1||c->opcode==5)&&resp&&!h->seen_response&&!h->mmc->card){h->seen_response=true;dev_info(mmc_dev(h->mmc),"MSDC-lab CARD RESPONSE CMD%u parent=%lu edge=%s\n",c->opcode,h->parent_hz,h->sampled_falling?"falling":"rising");}
 if(trace)dev_info_ratelimited(mmc_dev(h->mmc),"MMC/SDIO CMD%u OK INT=%08x RESP=%08x PS=%08x\n",c->opcode,v,rd(h,RESP0),rd(h,PS));
 if(resp==2) { c->resp[0]=rd(h,RESP0+12); c->resp[1]=rd(h,RESP0+8); c->resp[2]=rd(h,RESP0+4); c->resp[3]=rd(h,RESP0); }
 else if(resp) c->resp[0]=rd(h,RESP0);
 if(!h->sdio&&c->opcode==MMC_ALL_SEND_CID&&h->mmc->card)
  h->reinit_cid_ok=!memcmp(c->resp,h->mmc->card->raw_cid,sizeof(c->resp));
 wr(h,INT,v&(CMDOK|CMDTO|CMDCRC));
 /* R5 is not an ordinary successful data response. Avoid a 2-second
  * FIFO wait after a rejected CMD53, and reset only this host. */
 if(h->sdio&&(c->opcode==52||c->opcode==53)){
  rc=pd10_sdio_r5_error(c->resp[0]);
  if(rc){dev_warn_ratelimited(mmc_dev(h->mmc),"SDIO CMD%u R5 rejected arg=%08x resp=%08x err=%d\n",c->opcode,c->arg,c->resp[0],rc);if(d)recover_host(h);return rc;}
 }
 if(!h->sdio&&d&&(R1_STATUS(c->resp[0])||c->resp[0]&R1_SWITCH_ERROR)){
  if(c->opcode==18||c->opcode==25){h->multi_started=false;change(h,CFG,PIO,PIO);}
  recover_host(h);return -EIO;
 }
 if(d) {
  if(h->sdio && c->opcode==53) WRITE_ONCE(h->sdio_last_xfer,jiffies);
  rc=use_dma?dma_transfer(h,d,n):pio_transfer(h,d);
  if(!rc && !h->sdio && c->opcode==8 && n==512) {
   mutex_lock(&h->layout_lock);
   pd10_emmc_decode_layout(h->buf,&h->layout);
   h->part_config=h->buf[179]; h->cache_active=!!h->buf[33]; h->ext_seen=true;
   h->layout_generation++;
   mutex_unlock(&h->layout_lock);
   dev_info(mmc_dev(h->mmc),"eMMC EXT_CSD rev=%u partition_access=%u sectors=%u\n",h->buf[192],h->part_config&7,(unsigned int)h->buf[212]|((unsigned int)h->buf[213]<<8)|((unsigned int)h->buf[214]<<16)|((unsigned int)h->buf[215]<<24));
  }
  if(!rc && !(d->flags&MMC_DATA_WRITE) && sg_copy_from_buffer(d->sg,d->sg_len,h->buf,n)!=n) rc=-EIO;
  if(!rc && !h->sdio && c->opcode==17 && !h->first_user_read){
   h->first_user_read=true;
   dev_info(mmc_dev(h->mmc),"eMMC user-area read PASS bytes=%u (%s; not a write test)\n",n,use_dma?"DMA":"PIO");
  }
  d->error=rc; d->bytes_xfered=rc?0:n;
  if(rc) { dev_err_ratelimited(mmc_dev(h->mmc),"CMD%u %s failed %d arg=%08x blocks=%u blksz=%u INT=%08x STS=%08x FIFO=%08x\n",c->opcode,use_dma?"DMA":"PIO",rc,c->arg,d->blocks,d->blksz,rd(h,INT),rd(h,STS),rd(h,FIFO)); if(!h->dma_poisoned&&c->opcode!=18&&c->opcode!=25)recover_host(h); }
  return 0; /* command itself succeeded; data error reported separately */
 }
 if(resp==7) {
  rc=pd10_poll_fast(h->base+STS,BIT(0),false,&v,2000,1000000);
  if(!rc)rc=pd10_poll_fast(h->base+PS,BIT(16),true,&v,2000,1000000);
  if(!rc && !h->sdio && c->opcode==6 && ((c->arg>>16)&255)==179 &&
     !R1_STATUS(c->resp[0]) && !(c->resp[0]&R1_SWITCH_ERROR)){
   mutex_lock(&h->layout_lock);
   h->part_config=(c->arg>>8)&255;h->layout.user_partition=h->part_config&7;
   h->layout.valid=!h->layout.user_partition&&h->layout.mbr_lba!=PD10_MBR_UNKNOWN;
   h->layout_generation++;
   mutex_unlock(&h->layout_lock);
  }
  return rc;
 }
 return 0;
}
/* Linux 5.19 mmc_init_card(oldcard) skips mmc_read_ext_csd(). After CMD0
 * our command policy correctly invalidates the old partition/cache state,
 * but previously never refreshed it: the next ERASE_GROUP_DEF CMD6 was
 * blocked with -EPERM and all later reads failed. Read the actual device
 * after its CID has been verified and CMD7 reselected it. This runs inside
 * our serialized worker, never via nested mmc_wait_for_req() on the host. */
static int pd10_reselect_ext_csd(struct pd10_host *h,struct mmc_command *select)
{
 struct mmc_command cmd={.opcode=MMC_SEND_EXT_CSD,.flags=MMC_RSP_R1|MMC_CMD_ADTC};
 struct mmc_data data={.blksz=512,.blocks=1,.flags=MMC_DATA_READ,
   .timeout_ns=1000000000U};
 struct scatterlist sg;
 int rc;
 if(h->sdio||select->opcode!=MMC_SELECT_CARD||!select->arg||!h->mmc->card||h->ext_seen)return 0;
 if(!h->reinit_cid_ok)return -ENODEV;
 sg_init_one(&sg,h->probe_buf,512);data.sg=&sg;data.sg_len=1;
 rc=exec_cmd(h,&cmd,&data);
 if(!rc)rc=data.error;
 if(!rc&&(data.bytes_xfered!=512||!h->ext_seen||
    h->probe_buf[192]!=h->mmc->card->ext_csd.rev||
    h->layout.raw_sectors!=h->mmc->card->ext_csd.sectors))rc=-EIO;
 if(rc){
  mutex_lock(&h->layout_lock);h->ext_seen=false;h->layout.valid=0;
  h->layout.mbr_lba=PD10_MBR_UNKNOWN;mutex_unlock(&h->layout_lock);
  dev_err(mmc_dev(h->mmc),"eMMC reselect EXT_CSD refresh failed %d; state remains invalid\n",rc);
  return rc;
 }
 h->ext_refreshes++;
 dev_info(mmc_dev(h->mmc),"eMMC reselect EXT_CSD refreshed: generation=%u partition=%u cache=%u\n",
   h->layout_generation,h->part_config&7,h->cache_active);
 return 0;
}
/* Qualify faster legacy SDR reads using the same single sector, before
 * allowing the block layer to batch requests. Caller keeps its original
 * slow-speed data; probes have their own SG and cannot alter the request.
 * CRC/timeout or data mismatch latches off faster/multiblock reads. */
static void pd10_downgrade(struct pd10_host *h)
{
 h->io_limit=PD10_SAFE_HZ;h->read_qualified=true;h->read_multi=false;
 if(h->dma_poisoned)return; /* quarantined DMA must not be reset */
 if(h->hz>PD10_SAFE_HZ||h->ios_err){
  if(h->ios_err)h->ios_err=recover_host(h);
  if(!h->ios_err)h->ios_err=clock_set(h,PD10_SAFE_HZ);
  if(h->ios_err)h->ios_err=recover_host(h);
 }
 dev_warn_ratelimited(mmc_dev(h->mmc),"PD10 storage fallback: 1 MHz (existing transport retained)\n");
}
static void pd10_qualify_reads(struct pd10_host *h,struct mmc_command *c,struct mmc_data *d)
{
 unsigned int goal,step;
 struct scatterlist sg;
 if(h->sdio||h->dma_poisoned||h->read_qualified||!h->mmc->card||!d||
    (c->opcode!=MMC_READ_SINGLE_BLOCK&&c->opcode!=MMC_READ_MULTIPLE_BLOCK)||
    d->blksz!=512||!d->blocks||d->error||c->error||d->bytes_xfered!=d->blocks*512U)return;
 goal=min(h->mmc->ios.clock,h->mmc->f_max);
 if(goal<=PD10_SAFE_HZ)return;
 memcpy(h->reference,h->buf,512);
 sg_init_one(&sg,h->probe_buf,512);
 while(h->io_limit<goal){
  struct mmc_command cmd={.opcode=MMC_READ_SINGLE_BLOCK,.arg=c->arg,.flags=c->flags};
  struct mmc_data probe=*d;
  int rc;
  step=pd10_read_step(h->io_limit,goal);
  h->io_limit=step;
  rc=clock_set(h,step);
  if(rc){h->ios_err=rc;pd10_downgrade(h);return;}
  probe.sg=&sg;probe.sg_len=1;probe.blocks=1;probe.error=0;probe.bytes_xfered=0;
  rc=exec_cmd(h,&cmd,&probe);
  if(rc||probe.error||probe.bytes_xfered!=512||memcmp(h->reference,h->probe_buf,512)){
   pd10_downgrade(h);return;
  }
 }
 h->read_qualified=true;h->read_multi=true;
 dev_info(mmc_dev(h->mmc),"PD10 storage read qualified: clock=%u Hz, max_blocks=%u DMA=%u wide=%u; writes remain at <=1 MHz\n",h->mmc->actual_clock,h->mmc->max_blk_count,!!h->dma_buf,h->emmc_wide);
}
static int pd10_read_quirk(struct mmc_card *card,unsigned int direction,int blocks)
{
 struct pd10_host *h=mmc_priv(card->host);
 if(h->sdio||h->dma_buf)return blocks;
 if(direction==MMC_DATA_WRITE&&(READ_ONCE(h->ota_recovery_unlocked)||READ_ONCE(h->ota_full_unlocked)||h->state_rw)&&READ_ONCE(h->read_multi))
  return blocks>(int)PD10_READ_BLOCKS?(int)PD10_READ_BLOCKS:blocks;
 return pd10_read_multi_count(READ_ONCE(h->read_multi),direction==MMC_DATA_READ,blocks);
}
/* Change clock only when crossing read/write phases, not for each sector.
 * Faster reads do not constitute a validated faster write path; only the
 * readback-SHA256-verified RECOVERY OTA gate may reuse qualified h->io_limit. */
static int pd10_data_clock(struct pd10_host *h,struct mmc_data *d)
{
 unsigned int wanted;
 bool fast_wr;
 if(h->sdio||!d)return 0;
 if(h->ios_err)return h->ios_err;
 fast_wr=(d->flags&MMC_DATA_WRITE)&&(READ_ONCE(h->ota_recovery_unlocked)||READ_ONCE(h->ota_full_unlocked)||h->state_rw)&&READ_ONCE(h->read_qualified);
 wanted=((d->flags&MMC_DATA_WRITE)&&!fast_wr)?min(h->mmc->ios.clock,PD10_SAFE_HZ):min(h->mmc->ios.clock,h->io_limit);
 if(!wanted||wanted==h->hz)return 0;
 h->ios_err=clock_set(h,wanted);
 if(h->ios_err){int err=h->ios_err;pd10_downgrade(h);return err;}
 return 0;
}
/* MT6575 PS[16] is DAT0. Require both line release and card TRAN/READY
 * (CMD13), not just XFER_COMPL, before reporting a durable write. */
static int pd10_write_ready(struct pd10_host *h)
{
 ktime_t deadline=ktime_add_ms(ktime_get(),5000);
 u32 v;int rc;
 if(!h->mmc->card)return -ENODEV;
 rc=pd10_poll_fast(h->base+PS,BIT(16),true,&v,3000,5000000);
 if(rc)return rc;
 do {
  struct mmc_command status={.opcode=MMC_SEND_STATUS,.arg=(u32)h->mmc->card->rca<<16,
    .flags=MMC_RSP_R1|MMC_CMD_AC};
  rc=exec_cmd(h,&status,NULL);if(rc)return rc;
  v=status.resp[0];
  if(R1_STATUS(v)||(v&R1_SWITCH_ERROR))return -EIO;
  if((v&R1_READY_FOR_DATA)&&R1_CURRENT_STATE(v)==R1_STATE_TRAN)return 0;
  usleep_range(1000,2000);
 }while(ktime_before(ktime_get(),deadline));
 return -ETIMEDOUT;
}
static void pd10_work(struct work_struct *work)
{
 struct pd10_host *h=container_of(work,struct pd10_host,work);
 struct mmc_request *m=READ_ONCE(h->mrq);
 bool multi=!h->sdio&&(m->cmd->opcode==18||m->cmd->opcode==25);
 bool writing=!h->sdio&&m->data&&(m->data->flags&MMC_DATA_WRITE);
 bool block_read=!h->sdio&&m->data&&(m->data->flags&MMC_DATA_READ)&&(m->cmd->opcode==17||m->cmd->opcode==18);
 u32 status;int rc;
 h->multi_started=false;
 if(m->data)m->data->bytes_xfered=0;
 if(m->sbc){m->sbc->error=-EOPNOTSUPP;goto finish;}
 /* No CMD23 capability advertised: the core supplies CMD12 for both
  * multiblock reads and writes. Reject malformed requests before MMIO. */
 if(multi&&(!m->stop||m->stop->opcode!=MMC_STOP_TRANSMISSION||m->stop->arg)){
  m->cmd->error=-EINVAL;goto finish;
 }
 if(m->stop&&(!multi||m->stop->opcode!=MMC_STOP_TRANSMISSION||m->stop->arg)){
  m->cmd->error=-EOPNOTSUPP;goto finish;
 }
 m->cmd->error=pd10_data_clock(h,m->data);
 if(m->cmd->error)goto finish;
 m->cmd->error=exec_cmd(h,m->cmd,m->data);
 if(!m->cmd->error)m->cmd->error=pd10_reselect_ext_csd(h,m->cmd);
 if(m->stop&&h->multi_started&&!h->dma_poisoned){
  m->stop->error=exec_cmd(h,m->stop,NULL);
  if(!m->stop->error&&(R1_STATUS(m->stop->resp[0])||(m->stop->resp[0]&R1_SWITCH_ERROR)))m->stop->error=-EIO;
  if(!m->stop->error)m->stop->error=pd10_poll_fast(h->base+STS,BIT(0),false,&status,2000,1000000);
 }
 if(writing){
  if(!m->cmd->error&&!m->data->error&&(!m->stop||!m->stop->error)&&!h->dma_poisoned){
   rc=pd10_write_ready(h);if(rc)m->data->error=rc;
  }
  /* Fail closed for all subsequent writes on any ambiguous I/O failure.
   * Range/feature rejection before bus activity is not a hardware fault. */
  if(m->data->error||(!m->cmd->error&&h->dma_poisoned)||(m->stop&&m->stop->error)||
     (m->cmd->error&&m->cmd->error!=-EROFS&&m->cmd->error!=-EPERM&&m->cmd->error!=-EINVAL&&m->cmd->error!=-EOPNOTSUPP)){
   h->write_failed=true;m->data->bytes_xfered=0;
   dev_err_ratelimited(mmc_dev(h->mmc),"eMMC STATE writes latched off after I/O error; reboot required\n");
  }
 }
 if(multi&&!h->dma_poisoned&&(m->cmd->error||(m->data&&m->data->error)||m->stop->error)){
  if(m->data)m->data->bytes_xfered=0;
  recover_host(h);
 }
 if(block_read&&!h->dma_poisoned){
  if(m->cmd->error||m->data->error||(m->stop&&m->stop->error)){
   if(h->read_qualified||multi)pd10_downgrade(h);
  }else pd10_qualify_reads(h,m->cmd,m->data);
 }
 if(m->cmd->error && m->cmd->opcode!=8 && m->cmd->opcode!=5)
  dev_warn_ratelimited(mmc_dev(h->mmc),"CMD%u failed %d INT=%08x STS=%08x\n",m->cmd->opcode,m->cmd->error,rd(h,INT),rd(h,STS));
finish:
 WRITE_ONCE(h->mrq,NULL);mmc_request_done(h->mmc,m);
}
static void pd10_request(struct mmc_host *mmc,struct mmc_request *m)
{
 struct pd10_host *h=mmc_priv(mmc);
 if(WARN_ON_ONCE(READ_ONCE(h->mrq))) { m->cmd->error=-EBUSY; mmc_request_done(mmc,m); return; }
 WRITE_ONCE(h->mrq,m); schedule_work(&h->work);
}
static int pd10_get_cd(struct mmc_host *mmc){return 1;}
static int pd10_card_busy(struct mmc_host *mmc)
{ struct pd10_host *h=mmc_priv(mmc);return !(rd(h,PS)&BIT(16)); }
static void pd10_init_card(struct mmc_host *mmc,struct mmc_card *card)
{
 struct pd10_host *h=mmc_priv(mmc);
 /* HPI command semantics are not implemented by this host. Tell MMC
  * core before EXT_CSD decoding, rather than retrying a blocked CMD6. */
 if(!h->sdio&&mmc_card_mmc(card))card->quirks|=MMC_QUIRK_BROKEN_HPI;
}
static void pd10_enable_sdio_irq(struct mmc_host *mmc,int enable)
{
 struct pd10_host *h=mmc_priv(mmc);
 unsigned long flags;
 if(!h->sdio)return;
 atomic_set(&h->sdio_irq_en,enable?1:0);
 if(h->irq>0){
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,SDIOIRQ,enable?SDIOIRQ:0);
  spin_unlock_irqrestore(&h->int_lock,flags);
 }
 if(enable && !atomic_read(&h->sdio_hw_irqs) && h->sdio_poll_task)
  wake_up_process(h->sdio_poll_task);
}
static irqreturn_t pd10_sdio_irq(int irq,void *dev_id)
{
 struct pd10_host *h=dev_id;
 unsigned long flags;
 u32 st,dma_st,stray;
 bool handled=false;
 st=rd(h,INT)&rd(h,INTEN);
 dma_st=st&(XFER|DATTO|DATCRC);
 if(dma_st){
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,XFER|DATTO|DATCRC,0);
  wr(h,INT,dma_st);
  spin_unlock_irqrestore(&h->int_lock,flags);
  WRITE_ONCE(h->dma_int_sta,dma_st);
  atomic_inc(&h->dma_hw_irqs);
  complete(&h->dma_done);
  handled=true;
 }
 if(st&SDIOIRQ){
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,SDIOIRQ,0);
  wr(h,INT,SDIOIRQ);
  spin_unlock_irqrestore(&h->int_lock,flags);
  atomic_inc(&h->sdio_hw_irqs);
  mmc_signal_sdio_irq(h->mmc);
  handled=true;
 }
 stray=st&~(XFER|DATTO|DATCRC|SDIOIRQ);
 if(stray){
  spin_lock_irqsave(&h->int_lock,flags);
  change(h,INTEN,stray,0);
  wr(h,INT,stray);
  spin_unlock_irqrestore(&h->int_lock,flags);
  handled=true;
 }
 return handled?IRQ_HANDLED:IRQ_NONE;
}
static int pd10_sdio_poll_fn(void *data)
{
 struct pd10_host *h=data;
 while(!kthread_should_stop()){
  if(atomic_read(&h->sdio_hw_irqs)>0 || !atomic_read(&h->sdio_irq_en)){
   set_current_state(TASK_INTERRUPTIBLE);
   if((atomic_read(&h->sdio_hw_irqs)>0 || !atomic_read(&h->sdio_irq_en))&&!kthread_should_stop())
    schedule();
   __set_current_state(TASK_RUNNING);
   continue;
  }
  if(time_before(jiffies,READ_ONCE(h->sdio_last_xfer)+msecs_to_jiffies(200))){
   ktime_t kt=ktime_set(0,250000);
   set_current_state(TASK_INTERRUPTIBLE);
   schedule_hrtimeout_range(&kt,250000,HRTIMER_MODE_REL);
  }else{
   schedule_timeout_interruptible(msecs_to_jiffies(20));
  }
  if(!atomic_read(&h->sdio_hw_irqs)&&atomic_read(&h->sdio_irq_en)&&!kthread_should_stop()){
   atomic_inc(&h->sdio_poll_runs);
   mmc_signal_sdio_irq(h->mmc);
  }
 }
 return 0;
}
static int pd10_get_ro(struct mmc_host *mmc){struct pd10_host *h=mmc_priv(mmc);return h->sdio||h->write_failed;} /* writes gated in exec_cmd */
static const struct mmc_host_ops ops={.request=pd10_request,.set_ios=pd10_set_ios,.get_cd=pd10_get_cd,.get_ro=pd10_get_ro,.enable_sdio_irq=pd10_enable_sdio_irq,.multi_io_quirk=pd10_read_quirk,.card_busy=pd10_card_busy,.init_card=pd10_init_card};
static ssize_t emmc_layout_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 struct pd10_emmc_layout layout;
 unsigned int valid,generation;
 mutex_lock(&h->layout_lock);
 layout=h->layout;valid=h->ext_seen&&layout.valid;
 generation=h->layout_generation;
 mutex_unlock(&h->layout_lock);
 return sysfs_emit(buf,"valid=%u raw_sectors=%u boot_bytes=%u rpmb_bytes=%u gp0_mult=%u gp1_mult=%u gp2_mult=%u gp3_mult=%u mbr_lba=%u user_partition=%u generation=%u\n",
   valid,layout.raw_sectors,layout.boot_bytes,layout.rpmb_bytes,
   layout.gp_mult[0],layout.gp_mult[1],layout.gp_mult[2],layout.gp_mult[3],
   layout.mbr_lba,layout.user_partition,generation);
}
static DEVICE_ATTR_RO(emmc_layout);
static ssize_t ota_recovery_unlock_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 return sysfs_emit(buf,"%u\n",READ_ONCE(h->ota_recovery_unlocked)?1U:0U);
}
static ssize_t ota_recovery_unlock_store(struct device *dev,struct device_attribute *attr,const char *buf,size_t len)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 if(h->sdio)return -EPERM;
 if(sysfs_streq(buf,"LOCK")||sysfs_streq(buf,"0")){
  WRITE_ONCE(h->ota_recovery_unlocked,false);
  dev_info(dev,"PD10 eMMC OTA RECOVERY write gate locked\n");
  return len;
 }
 if(sysfs_streq(buf,"UNLOCK-RECOVERY-OTA")){
  mutex_lock(&h->layout_lock);
  if(h->write_failed||!h->ext_seen||!h->layout.valid){
   mutex_unlock(&h->layout_lock);
   return -EPERM;
  }
  WRITE_ONCE(h->ota_recovery_unlocked,true);
  mutex_unlock(&h->layout_lock);
  dev_info(dev,"PD10 eMMC OTA RECOVERY write gate unlocked (sectors %u..%u)\n",
    h->layout.mbr_lba+PD10_RECOVERY_REL_SECTOR,h->layout.mbr_lba+PD10_RECOVERY_END_REL-1U);
  return len;
 }
 return -EINVAL;
}
static DEVICE_ATTR_RW(ota_recovery_unlock);
static ssize_t ota_full_unlock_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 return sysfs_emit(buf,"%u\n",READ_ONCE(h->ota_full_unlocked)?1U:0U);
}
static ssize_t ota_full_unlock_store(struct device *dev,struct device_attribute *attr,const char *buf,size_t len)
{
 struct mmc_host *mmc=dev_get_drvdata(dev);
 struct pd10_host *h=mmc_priv(mmc);
 if(h->sdio)return -EPERM;
 if(sysfs_streq(buf,"LOCK")||sysfs_streq(buf,"0")){
  WRITE_ONCE(h->ota_full_unlocked,false);
  dev_info(dev,"PD10 eMMC OTA FULL write gate locked\n");
  return len;
 }
 if(sysfs_streq(buf,"UNLOCK-FULL-SYSTEM-OTA")){
  mutex_lock(&h->layout_lock);
  if(h->write_failed||!h->ext_seen||!h->layout.valid){
   mutex_unlock(&h->layout_lock);
   return -EPERM;
  }
  WRITE_ONCE(h->ota_full_unlocked,true);
  mutex_unlock(&h->layout_lock);
  dev_info(dev,"PD10 eMMC OTA FULL write gate unlocked (BOOTIMG %u..%u, SYSTEM %u..%u)\n",
    h->layout.mbr_lba+PD10_BOOTIMG_REL_SECTOR,h->layout.mbr_lba+PD10_BOOTIMG_END_REL-1U,
    h->layout.mbr_lba+PD10_SYSTEM_REL_SECTOR,h->layout.mbr_lba+PD10_SQUASH_END_REL-1U);
  return len;
 }
 return -EINVAL;
}
static DEVICE_ATTR_RW(ota_full_unlock);
static void pd10_clock_release(void *data)
{ clk_disable_unprepare(data); }
/* The GPIO numbers and ordering come from the user's stock WMT module.
 * gPwrSeqTime defaults: rtc=100ms, reset-low=10ms, PMU rise=30ms,
 * reset release=30ms. Preserve other GPIOs and never drive UART pins. */
struct pd10_radio {struct device *dev;struct gpio_desc *reset,*pmu185,*pmu149;struct clk *rtc;};
static void pd10_radio_off(void *data)
{
 struct pd10_radio *r=data;
 gpiod_set_value_cansleep(r->reset,0);
 gpiod_set_value_cansleep(r->pmu185,0);
 gpiod_set_value_cansleep(r->pmu149,0);
 dev_info(r->dev,"RADIO off GPIO59=%d GPIO185=%d GPIO149=%d (line readback only)\n",gpiod_get_value_cansleep(r->reset),gpiod_get_value_cansleep(r->pmu185),gpiod_get_value_cansleep(r->pmu149));
}
static int pd10_radio_on(struct device *d)
{
 struct pd10_radio *r; int rc;
 r=devm_kzalloc(d,sizeof(*r),GFP_KERNEL);if(!r)return -ENOMEM; r->dev=d;
 /* Request the three lines before changing direction/output. */
 r->reset=devm_gpiod_get(d,"radio-reset",GPIOD_ASIS);if(IS_ERR(r->reset))return PTR_ERR(r->reset);
 r->pmu185=devm_gpiod_get(d,"radio-pmu185",GPIOD_ASIS);if(IS_ERR(r->pmu185))return PTR_ERR(r->pmu185);
 r->pmu149=devm_gpiod_get(d,"radio-pmu149",GPIOD_ASIS);if(IS_ERR(r->pmu149))return PTR_ERR(r->pmu149);
 r->rtc=devm_clk_get(d,"radio32k");if(IS_ERR(r->rtc))return PTR_ERR(r->rtc);
 rc=gpiod_direction_output(r->reset,0);if(rc)return rc;
 rc=gpiod_direction_output(r->pmu185,0);if(rc)return rc;
 rc=gpiod_direction_output(r->pmu149,0);if(rc)return rc;
 msleep(100);
 rc=clk_prepare_enable(r->rtc);if(rc){pd10_radio_off(r);return rc;}
 rc=devm_add_action_or_reset(d,pd10_clock_release,r->rtc);if(rc){pd10_radio_off(r);return rc;}
 /* devres releases in reverse order: reset and PMU off before clock. */
 rc=devm_add_action_or_reset(d,pd10_radio_off,r);if(rc)return rc;
 msleep(100); /* first power-on RTC settling */
 msleep(10);  /* PMU and reset held low */
 gpiod_set_value_cansleep(r->pmu185,1);gpiod_set_value_cansleep(r->pmu149,1);
 msleep(30);
 gpiod_set_value_cansleep(r->reset,1);msleep(30);
 {int a=gpiod_get_value_cansleep(r->reset),b=gpiod_get_value_cansleep(r->pmu185),c=gpiod_get_value_cansleep(r->pmu149);
 dev_info(d,"RADIO MT6620 GPIO59=%d GPIO185=%d GPIO149=%d (readback; not SDIO pass)\n",a,b,c);
 if(a!=1||b!=1||c!=1){pd10_radio_off(r);return -EIO;}}
 return 0;
}
/* With the opt-in UART path, power the combo IC first but do not allow
 * MMC core enumeration until the WMT worker finishes firmware setup. */
static ssize_t wmt_start_store(struct device *d,struct device_attribute *a,const char *buf,size_t len)
{
 struct mmc_host *mmc=dev_get_drvdata(d);struct pd10_host *h=mmc_priv(mmc);int rc;
 if(!h->wmt_hold||!sysfs_streq(buf,"start"))return -EINVAL;
 mutex_lock(&h->wmt_lock);
 if(h->host_added)rc=-EALREADY;
 else {rc=mmc_add_host(mmc);if(!rc)h->host_added=true;}
 mutex_unlock(&h->wmt_lock);return rc?rc:len;
}
static DEVICE_ATTR_WO(wmt_start);
static ssize_t sdio_irq_stats_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct mmc_host *mmc=dev_get_drvdata(d);
 struct pd10_host *h=mmc_priv(mmc);
 struct device_node *gn,*sn;
 void __iomem *gic=NULL,*sys=NULL;
 u32 pol[4]={0},en[4]={0},p1[4]={0},p0[4]={0},pd[4]={0},inten_save;
 unsigned long flags;
 int i;
 gn=of_find_compatible_node(NULL,NULL,"arm,cortex-a9-gic");
 if(gn){gic=of_iomap(gn,0);of_node_put(gn);}
 sn=of_find_compatible_node(NULL,NULL,"mediatek,mt6577-sysirq");
 if(sn){sys=of_iomap(sn,0);of_node_put(sn);}
 if(sys)for(i=0;i<4;i++)pol[i]=readl(sys+i*4);
 if(gic){
  spin_lock_irqsave(&h->int_lock,flags);
  inten_save=rd(h,INTEN);
  for(i=0;i<4;i++)en[i]=readl(gic+0x104+i*4);
  wr(h,INTEN,0);(void)rd(h,INTEN);udelay(5);
  for(i=0;i<4;i++)p0[i]=readl(gic+0x204+i*4);
  wr(h,INTEN,SDIOIRQ);(void)rd(h,INTEN);udelay(5);
  for(i=0;i<4;i++)p1[i]=readl(gic+0x204+i*4);
  wr(h,INTEN,inten_save);
  spin_unlock_irqrestore(&h->int_lock,flags);
  for(i=0;i<4;i++)pd[i]=p1[i]^p0[i];
  iounmap(gic);
 }
 if(sys)iounmap(sys);
 return sysfs_emit(buf,"irq=%d hw_irqs=%d dma_hw_irqs=%d dma_irq_broken=%u poll_runs=%d irq_en=%d int=%08x inten=%08x sdc_cfg=%08x cfg=%08x ps=%08x patch=%08x/%08x pol=%08x/%08x/%08x/%08x gic_en=%08x/%08x/%08x/%08x p0_1=%08x p1_1=%08x pdiff=%08x/%08x/%08x/%08x\n",
   h->irq,atomic_read(&h->sdio_hw_irqs),atomic_read(&h->dma_hw_irqs),h->dma_irq_broken,
   atomic_read(&h->sdio_poll_runs),atomic_read(&h->sdio_irq_en),rd(h,INT),rd(h,INTEN),rd(h,SDC_CFG),
   rd(h,CFG),rd(h,PS),rd(h,PATCH0),rd(h,PATCH1),
   pol[0],pol[1],pol[2],pol[3],en[0],en[1],en[2],en[3],p0[1],p1[1],pd[0],pd[1],pd[2],pd[3]);
}
static DEVICE_ATTR_RO(sdio_irq_stats);
static int pd10_probe(struct platform_device *pdev)
{
 struct mmc_host *mmc;
 struct pd10_host *h;
 int rc;
 if(!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 mmc=mmc_alloc_host(sizeof(*h),&pdev->dev);
 if(!mmc) return -ENOMEM;
 h=mmc_priv(mmc); h->mmc=mmc; h->io_limit=PD10_SAFE_HZ; INIT_WORK(&h->work,pd10_work);
 h->sdio=of_device_is_compatible(pdev->dev.of_node,"yecon,pd10-msdc3-sdio-lab");
 h->state_rw=!h->sdio&&emmc_state_rw;
 h->emmc_wide=!h->sdio&&of_property_read_bool(pdev->dev.of_node,"yecon,emmc-wide");
 h->wmt_hold=h->sdio&&of_property_read_bool(pdev->dev.of_node,"yecon,wmt-before-sdio");
 mutex_init(&h->wmt_lock);
 spin_lock_init(&h->int_lock);
 init_completion(&h->dma_done);
 mutex_init(&h->layout_lock);h->layout.mbr_lba=PD10_MBR_UNKNOWN;
 h->base=devm_platform_ioremap_resource(pdev,0);
 if(IS_ERR(h->base)){rc=PTR_ERR(h->base);goto free;}
 h->clock=devm_clk_get(&pdev->dev,"source");
 if(IS_ERR(h->clock)){rc=dev_err_probe(&pdev->dev,PTR_ERR(h->clock),"MSDC-lab clock provider unavailable\n");goto free;}
 /* Only the SDIO instance may power the radio. Do not change the eMMC
  * path or VGP/VMCH, and do not load firmware before enumeration. */
 if(h->sdio){rc=pd10_radio_on(&pdev->dev);if(rc){dev_err_probe(&pdev->dev,rc,"RADIO power sequence failed; SDIO probe aborted\n");goto free;}}
 rc=clk_prepare_enable(h->clock);
 if(rc){dev_err(&pdev->dev,"MSDC-lab clock enable failed %d\n",rc);goto free;}
 rc=devm_add_action_or_reset(&pdev->dev,pd10_clock_release,h->clock);
 if(rc) goto free;
 h->parent_hz=clk_get_rate(h->clock);
 if(h->parent_hz!=197000000){rc=-EINVAL;goto free;}
 if(of_property_read_bool(pdev->dev.of_node,"yecon,msdc-dma")){
  if(rd(h,DMA_CFG)&DMA_ACTIVE){rc=-EBUSY;goto free;}
  h->dma_dev=&pdev->dev;
  rc=dma_set_mask_and_coherent(h->dma_dev,DMA_BIT_MASK(32));
  if(!rc)h->dma_buf=dma_alloc_coherent(h->dma_dev,sizeof(h->buf),&h->dma_addr,GFP_KERNEL);
  if(h->dma_buf&&((h->dma_addr&3)||(u64)h->dma_addr+sizeof(h->buf)>0x100000000ULL)){dma_release(h);h->dma_buf=NULL;}
  if(!h->dma_buf)dev_warn(&pdev->dev,"MSDC DMA buffer unavailable, PIO retained\n");
  else dev_info(&pdev->dev,"Experimental MT6575 basic DMA enabled\n");
 }
 rc=pd10_hw_init(h);
 if(rc){dev_err(&pdev->dev,"MSDC-lab init failed %d\n",rc);goto free;}
 dev_info(&pdev->dev,"PD10 %s legacy PIO lab\n",h->sdio?(wlan_runtime?"SDIO3 native runtime transport":"SDIO3 powered, restricted firmware boot"):(emmc_state_rw?"eMMC0 bounded state RW":"eMMC0 read-only"));
 mmc->ops=&ops; mmc->f_min=200000; mmc->f_max=h->sdio?clamp(sdio_max_hz,1000000U,25000000U):pd10_read_cap(emmc_max_hz,26000000U);
 mmc->caps=MMC_CAP_NONREMOVABLE|((h->sdio||h->emmc_wide)?MMC_CAP_4_BIT_DATA:0);
 if(h->emmc_wide)mmc->caps|=MMC_CAP_8_BIT_DATA;
 mmc->ocr_avail=MMC_VDD_32_33|MMC_VDD_33_34;
 mmc->caps2=h->sdio?(MMC_CAP2_NO_SD|MMC_CAP2_NO_MMC):(MMC_CAP2_NO_SD|MMC_CAP2_NO_SDIO);
 /* Keep the established v32.5 baseline while fixing mapping/recovery;
  * DMA and wider eMMC remain explicit, independent experimental paths. */
 mmc->max_blk_count=h->sdio?(wlan_runtime?32:9):(h->dma_buf?32:pd10_emmc_pio_blocks(mmc->f_max,h->emmc_wide));
 mmc->max_blk_size=512;
 mmc->max_req_size=h->sdio?(wlan_runtime?PD10_SDIO_RUNTIME_MAX:PD10_FW_WIRE):mmc->max_blk_count*512;
 mmc->max_seg_size=mmc->max_req_size; mmc->max_segs=h->sdio?1:PD10_READ_BLOCKS;
 if(h->sdio){
  int irq=platform_get_irq_optional(pdev,0);
  wr(h,INTEN,0);
  wr(h,INT,rd(h,INT));
  if(irq>0 && !devm_request_irq(&pdev->dev,irq,pd10_sdio_irq,0,dev_name(&pdev->dev),h)){
   h->irq=irq;
   mmc->caps|=MMC_CAP_SDIO_IRQ;
   dev_info(&pdev->dev,"PD10 SDIO3 hardware IRQ=%d enabled (poll fallback dormant on first IRQ)\n",h->irq);
  }
  h->sdio_poll_task=kthread_run(pd10_sdio_poll_fn,h,"pd10-sdio-poll");
  if(!IS_ERR(h->sdio_poll_task)){
   mmc->caps|=MMC_CAP_SDIO_IRQ;
  }else{
   h->sdio_poll_task=NULL;
  }
 }
 dev_info(&pdev->dev,"PD10 %s mode=%s wide=%u max_blk_count=%u f_max=%u\n",
   h->sdio?"SDIO3":"eMMC0",h->dma_buf?"basic-DMA":"PIO",h->emmc_wide,
   mmc->max_blk_count,mmc->f_max);
 platform_set_drvdata(pdev,mmc);
 if(h->wmt_hold){
  rc=device_create_file(&pdev->dev,&dev_attr_wmt_start);if(rc)goto free;
  dev_info(&pdev->dev,"RADIO powered; SDIO enumeration held until WMT start\n");
 }else{rc=mmc_add_host(mmc);if(rc)goto free;h->host_added=true;}
 if(h->sdio)
  (void)device_create_file(&pdev->dev,&dev_attr_sdio_irq_stats);
 if(!h->sdio){
  rc=device_create_file(&pdev->dev,&dev_attr_emmc_layout);
  if(rc){mmc_remove_host(mmc);cancel_work_sync(&h->work);h->host_added=false;goto free;}
  rc=device_create_file(&pdev->dev,&dev_attr_ota_recovery_unlock);
  if(rc){device_remove_file(&pdev->dev,&dev_attr_emmc_layout);mmc_remove_host(mmc);cancel_work_sync(&h->work);h->host_added=false;goto free;}
  rc=device_create_file(&pdev->dev,&dev_attr_ota_full_unlock);
  if(rc){device_remove_file(&pdev->dev,&dev_attr_ota_recovery_unlock);device_remove_file(&pdev->dev,&dev_attr_emmc_layout);mmc_remove_host(mmc);cancel_work_sync(&h->work);h->host_added=false;goto free;}
 }
 return 0;
free: if(h->sdio_poll_task){kthread_stop(h->sdio_poll_task);h->sdio_poll_task=NULL;}
 platform_set_drvdata(pdev,NULL); dma_release(h); mmc_free_host(mmc); return rc;
}
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6,11,0)
static void pd10_remove(struct platform_device *pdev)
#else
static int pd10_remove(struct platform_device *pdev)
#endif
{
 struct mmc_host *mmc=platform_get_drvdata(pdev);
 struct pd10_host *h=mmc_priv(mmc);
 if(h->wmt_hold)device_remove_file(&pdev->dev,&dev_attr_wmt_start);
 if(h->sdio)device_remove_file(&pdev->dev,&dev_attr_sdio_irq_stats);
 if(!h->sdio){
  device_remove_file(&pdev->dev,&dev_attr_ota_full_unlock);
  device_remove_file(&pdev->dev,&dev_attr_ota_recovery_unlock);
  device_remove_file(&pdev->dev,&dev_attr_emmc_layout);
 }
 if(h->host_added)mmc_remove_host(mmc);
 if(h->sdio_poll_task){kthread_stop(h->sdio_poll_task);h->sdio_poll_task=NULL;}
 cancel_work_sync(&h->work); dma_release(h); mmc_free_host(mmc);
#if LINUX_VERSION_CODE < KERNEL_VERSION(6,11,0)
 return 0;
#endif
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-msdc0-emmc-lab"},{.compatible="yecon,pd10-msdc3-sdio-lab"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver pd10_driver={.probe=pd10_probe,.remove=pd10_remove,.driver={.name="pd10-extra-mmc",.of_match_table=ids}};
module_platform_driver(pd10_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 bounded eMMC state RW and SDIO PIO/basic DMA");
