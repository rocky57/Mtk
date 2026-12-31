// SPDX-License-Identifier: GPL-2.0-only
/* PD10 shared peripheral clock provider. Only validated consumers are exported. */
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/rtc.h>
#include <linux/interrupt.h>
#include <linux/of_irq.h>
#include <linux/reboot.h>
#include <linux/pm.h>
#define MSDC0 15
#define MSDC1 16
#define MSDC3 18
#define I2C2 30
#define RADIO32K 180
#define UART2 26
#include "pd10-uart-rate.h"
#include "pd10-audio-clocks.h"
#include "pd10-rgu-restart.h"
struct pd10_clock;
struct pd10_gate { struct clk_hw hw; struct pd10_clock *c; unsigned int id; };
struct pd10_clock {
 struct device *dev; void __iomem *peri, *wpll, *eco, *eco0, *eco3, *mm, *power, *power_status, *chip, *mdpll, *mm_mux, *rtc, *audpll, *top, *upll, *mm2, *power2, *mainpll, *rgu;
 unsigned long sd_rate;
 resource_size_t mm2_bytes;
 struct mutex rtc_lock;
 struct rtc_device *rtcdev;
 struct notifier_block restart_nb;
 bool alarm_pending;
 bool reboot_recovery;
 int rtc_irq;
 spinlock_t lock; struct pd10_gate g[40]; struct clk_hw_onecell_data *data;
};
static struct pd10_gate *to_gate(struct clk_hw *hw)
{ return container_of(hw, struct pd10_gate, hw); }
static unsigned long pd10_rate(struct clk_hw *hw, unsigned long parent)
{
 struct pd10_gate *g=to_gate(hw);struct pd10_clock *c=g->c;
 if(g->id==UART2){
  if(!c->mainpll)return 0;
  return pd10_uart_rate(readl(c->top),readl(c->top+4),readw(c->mainpll),readw(c->mainpll+4));
 }
 return to_gate(hw)->id==RADIO32K ? 32768UL : (to_gate(hw)->id==MSDC0 || to_gate(hw)->id==MSDC3) ? 197000000UL : to_gate(hw)->id == MSDC1 ? READ_ONCE(to_gate(hw)->c->sd_rate) : (to_gate(hw)->id == I2C2 || to_gate(hw)->id == 28 || to_gate(hw)->id == 29) ? 16250000 : to_gate(hw)->id == 9 ? 48000000 : 0; }
/* RTC ABB 32k + AUDPLL sequence from MT6575 vendor switch_mmsys_clksrc.
 * Do not change unrelated RTC bits, CPU PLL or memory PLL. */
static int rtc_wait(struct pd10_clock *c)
{
 u16 v; return readw_poll_timeout_atomic(c->rtc,v,!(v&BIT(6)),10,100000);
}
/* MT6620 stock WMT asks rtc_gpio_enable_32k(9). Change only the
 * clock-output gate and that ownership bit; never date, alarm or boot bits.
 * CCF serializes prepare operations, including the E1 MM clock path. */
static int rtc_commit(struct pd10_clock *c)
{
 writew(1,c->rtc+0x74);return rtc_wait(c);
}
static int pd10_radio_32k_locked(struct pd10_clock *c)
{
 u16 con,pdn; int rc;
 if((readl(c->chip)&0xffff)!=0x6575)return -ENODEV;
 rc=rtc_wait(c);if(rc)return rc;
 con=readw(c->rtc+0x78);pdn=readw(c->rtc+0x58);
 dev_info(c->dev,"RADIO 32K before CON=%04x PDN1=%04x\n",con,pdn);
 if(!(con&BIT(5))&&(pdn&BIT(9)))return 0;
 writew(0x586a,c->rtc+0x68);rc=rtc_commit(c);if(rc)return rc;
 writew(0x9136,c->rtc+0x68);rc=rtc_commit(c);if(rc)return rc;
 if(con&BIT(5)) {
  writew(con&~BIT(5),c->rtc+0x78);rc=rtc_commit(c);
  if(rc)goto lock;
 }
 writew(pdn|BIT(9),c->rtc+0x58);rc=rtc_commit(c);
 if(!rc && ((readw(c->rtc+0x78)&BIT(5)) || readw(c->rtc+0x58)!=(pdn|BIT(9))))rc=-EIO;
lock:
 /* Don't issue another write while an earlier commit is busy. */
 if(!rtc_wait(c)){int end;writew(0,c->rtc+0x68);end=rtc_commit(c);if(!rc)rc=end;}
 else if(!rc)rc=-ETIMEDOUT;
 dev_info(c->dev,"RADIO 32K result=%d CON=%04x PDN1=%04x\n",rc,readw(c->rtc+0x78),readw(c->rtc+0x58));
 return rc;
}
static int pd10_radio_32k(struct pd10_clock *c)
{
 int rc;mutex_lock(&c->rtc_lock);rc=pd10_radio_32k_locked(c);mutex_unlock(&c->rtc_lock);return rc;
}
static int mm_e1_clock_locked(struct pd10_clock *c)
{
 u16 osc=readw(c->rtc+0x4c); int rc;
 if((readl(c->top)&0x30)==0x30 && (readw(c->audpll)&1) && (osc&BIT(11))) return 0;
 writel(readl(c->top)&~0x30,c->top);
 writel(readl(c->top+0xc)&~1,c->top+0xc);
 if(!(osc&BIT(11))) {
  writew(0x1a57,c->rtc+0x4c);rc=rtc_wait(c);if(rc)return rc;
  writew(0x2b68,c->rtc+0x4c);rc=rtc_wait(c);if(rc)return rc;
  writew(osc|BIT(11),c->rtc+0x4c);rc=rtc_wait(c);if(rc)return rc;
  writew(readw(c->rtc)|0x4300|BIT(5),c->rtc);writew(1,c->rtc+0x74);rc=rtc_wait(c);if(rc)return rc;
  if(!(readw(c->rtc+0x4c)&BIT(11)))return -EIO;
 }
 writew(0x7200,c->audpll);writew(0x7201,c->audpll);msleep(10);
 if(!(readw(c->audpll)&1))return -EIO;
 writel(readl(c->top)|0x30,c->top);
 return (readl(c->top)&0x30)==0x30?0:-EIO;
}
static int mm_e1_clock(struct pd10_clock *c)
{
 int rc;mutex_lock(&c->rtc_lock);rc=mm_e1_clock_locked(c);mutex_unlock(&c->rtc_lock);return rc;
}
/* SC_PWR_CON4 sequence from MT6575 vendor enable_subsys_op. Only MM1.
 * E2/E3 use MDPLL; E1 uses RTC ABB and AUDPLL. */
static int pd10_mm1_on(struct pd10_clock *c)
{
 u32 v,chip,rev;
 bool on=!!(readl(c->power_status)&BIT(4));
 chip=readl(c->chip); rev=readl(c->chip+8);
 dev_info_once(c->dev,"MM1: chip=%08x rev=%08x power=%d mux=%04x\n",chip,rev,on,readw(c->mm_mux));
 /* Vendor E2/E3 enable_mmsys_clksrc_op; do not touch shared PLL for
  * unidentified silicon, or the E1 RTC/AUDPLL path. */
 if ((chip&0xffff)==0x6575 && (rev==0xcb00 || rev==0xcc00)) {
  if ((readw(c->mm_mux)&0xc000)!=0xc000) {
   writew(0x1310,c->mdpll); udelay(20);
   writew(readw(c->mm_mux)|0xc000,c->mm_mux);
   if ((readw(c->mm_mux)&0xc000)!=0xc000) return -EIO;
  }
 } else if ((chip&0xffff)==0x6575 && rev==0xca00) {
  int ret=mm_e1_clock(c);if(ret)return ret;
 } else if(!on) {
  dev_err(c->dev,"MM1 off and ECO not supported; no shared PLL changes\n"); return -EOPNOTSUPP;
 }
 if(on) return 0;
 dev_info(c->dev,"MM1 power on\n");
 v=readl(c->power); writel(v|BIT(7),c->power);
 v=readl(c->power); writel((v&~BIT(3))|BIT(2),c->power);
 writel(readl(c->power)&~BIT(4),c->power);
 writel(readl(c->power)&~BIT(1),c->power);
 writel(readl(c->power)|BIT(0),c->power);
 if (readl_poll_timeout(c->power_status,v,v&BIT(4),10,20000)) {
  dev_err(c->dev,"MM1 failed to power on: SC_PWR_STA=%08x; no MMIO to display\n",v);
  return -ETIMEDOUT;
 }
 return 0;
}
/* MM2 is only requested by the isolated graphics DT variants. Keep the
 * shared source and power domain on; no context-loss/power-off yet. */
static int pd10_mm2_on(struct pd10_clock *c)
{
 u32 v,chip,rev; int ret;
 if(!c->mm2||!c->power2) return -ENODEV;
 chip=readl(c->chip);rev=readl(c->chip+8);
 if((chip&0xffff)!=0x6575||(rev!=0xca00&&rev!=0xcb00&&rev!=0xcc00)) return -EOPNOTSUPP;
 /* Same verified shared multimedia source used by working LCD. */
 ret=pd10_mm1_on(c);if(ret)return ret;
 if(readl(c->power_status)&BIT(5))return 0;
 writel(readl(c->power2)|BIT(7),c->power2);
 v=readl(c->power2);writel((v&~BIT(3))|BIT(2),c->power2);
 writel(readl(c->power2)&~BIT(4),c->power2);
 writel(readl(c->power2)&~BIT(1),c->power2);
 writel(readl(c->power2)|BIT(0),c->power2);
 ret=readl_poll_timeout(c->power_status,v,v&BIT(5),10,20000);
 if(ret)dev_err(c->dev,"MM2 power-on timeout: %08x\n",v);
 return ret;
}
static int pd10_prepare(struct clk_hw *hw)
{
 struct pd10_gate *g=to_gate(hw); struct pd10_clock *c=g->c;
 unsigned long flags; u32 v,eco=0,shift=0,mux; u16 pll;
 if(g->id==RADIO32K)return pd10_radio_32k(c);
 if(g->id==UART2&&(!c->mainpll||!pd10_rate(hw,0)))return -EINVAL;
 if (g->id>=160) {
  unsigned int bit=g->id-160; int ret;
  if(g->id==PD10_AUDIO_CORE_ID && !pd10_audio_clock_has_resources(c->mm2,c->mm2_bytes)) {
   dev_err(c->dev,"Audio requires MM2 clock/AXI resource of at least 0x104 bytes\n");
   return -ENODEV;
  }
  ret=pd10_mm2_on(c); if(ret)return ret;
  if(g->id==PD10_AUDIO_CORE_ID) {
   ret=pd10_audio_clock_prepare(c->mm2,c->mm2_bytes);
   if(ret) {
    dev_err(c->dev,"MM2 audio clock preparation failed: %d CG=%08x MM2AXI=%08x\n",ret,readl(c->mm2),readl(c->mm2+PD10_AUDIO_MM2AXI_OFFSET));
    return ret;
   }
   dev_info(c->dev,"MM2 audio CORE/F26M and WAY_EN ready: CG=%08x MM2AXI=%08x\n",readl(c->mm2),readl(c->mm2+PD10_AUDIO_MM2AXI_OFFSET));
   return 0;
  }
  writel(BIT(bit),c->mm2+8);
  if(readl_poll_timeout(c->mm2,v,!(v&BIT(bit)),10,10000))return -EIO;
  dev_dbg(c->dev,"MM2 gate %u open\n",g->id);return 0;
 }
 if (g->id>=64) {
  unsigned int bank=g->id/32-2, bit=g->id%32;
  int ret=pd10_mm1_on(c); if(ret) return ret;
  writel(BIT(bit),c->mm+0x20+bank*4);
  if (readl_poll_timeout(c->mm+bank*4,v,!(v&BIT(bit)),10,10000)) return -EIO;
  dev_dbg(c->dev,"MM1 gate %u open\n",g->id); return 0;
 }
 /* WPLL enable sequence from the MT6575 vendor clock manager. Never
  * disable a shared PLL or change CPU, DRAM, or unrelated clock gates. */
 if (g->id==9) {
  u16 u=readw(c->upll);writew(u&~1,c->upll);udelay(50);
  if(readw(c->upll)&1)return -EIO;
 }
 if (g->id==MSDC0 || g->id==MSDC1 || g->id==MSDC3) {
  spin_lock_irqsave(&c->lock,flags);
  pll=readw(c->wpll); writew(pll|3,c->wpll); pll=readw(c->wpll);
  spin_unlock_irqrestore(&c->lock,flags);
  if ((pll&3)!=3) return -EIO;
  udelay(50);
 }
 spin_lock_irqsave(&c->lock,flags);
 v=readl(c->peri+4); writel(v&~BIT(g->id),c->peri+4); v=readl(c->peri+4);
 spin_unlock_irqrestore(&c->lock,flags);
 if (v&BIT(g->id)) return -EIO;
 if(g->id==MSDC0 || g->id==MSDC3) {
  /* Stock platform clock selection: shifts 0,3,5,7; source1 197MHz.
   * For ECO<=3 do not modify the shared mux. No PLL disable or rail changes. */
  eco=readl(g->id==MSDC0?c->eco0:c->eco3);
  if(eco>255)return -ENODEV;
  shift=g->id==MSDC0?0:7;
  spin_lock_irqsave(&c->lock,flags);
  mux=readl(c->peri);
  if(eco>=4)writel((mux&~(3U<<shift))|(1U<<shift),c->peri);
  v=readl(c->peri);
  spin_unlock_irqrestore(&c->lock,flags);
  if(((v>>(eco>=4?shift:0))&3)!=1)return -EIO;
  dev_info(c->dev,"MSDC%u LAB source1 197MHz ECO=%u mux=%08x\n",g->id-15,eco,v);
  return 0;
 }
 if (g->id!=MSDC1) { dev_info(c->dev,"PERI gate %u open\n",g->id); return 0; }
 /* VERSION/ECO readable only after gate is open. Do not select an
  * E1 shared mux unless it already selects the validated source 1. */
 eco=readl(c->eco); if (eco==0xffffffff || eco>255) return -ENODEV;
 mux=readl(c->peri);
 if (eco>=4) {
  shift=3;
  spin_lock_irqsave(&c->lock,flags);
  /* Stock msdc_clksrc_onoff, MSDC1 ECO > 3: clear the independent
   * source power-down bit 9 in PERI_GLOBALCON+0x0c. Preserve other
   * hosts and all other mux fields. */
  writel((readl(c->peri)&~((3U<<shift)|BIT(9)))|(1U<<shift),c->peri);
  v=readl(c->peri); spin_unlock_irqrestore(&c->lock,flags);
  if (((v>>shift)&3)!=1 || (v&BIT(9))) return -EIO;
  dev_info(c->dev,"MSDC1 source gate bit9 cleared; mux=%08x PDN0=%08x WPLL=%04x\n",v,readl(c->peri+4),readw(c->wpll));
  usleep_range(1000,1500);
 } else if ((mux&3)!=1) {
  dev_err(c->dev,"ECO=%u shared mux=%08x; refusing to alter shared E1 source\n",eco,mux);
  return -EINVAL;
 }
 WRITE_ONCE(c->sd_rate,197000000UL);
 dev_info(c->dev,"MSDC1 ECO=%u mux %08x -> %08x, source1 197MHz\n",eco,mux,readl(c->peri));
 return 0;
}
/* The PD10 stock normal driver has an independent MSDC1 mux for ECO>3.
 * Do not use shared source0 (the crash-dump clock table differs). The host
 * stops SDCLK and waits for idle before asking CCF to select source2. */
static long pd10_sd_round_rate(struct clk_hw *hw,unsigned long rate,unsigned long *parent)
{
 return rate<194500000UL?192000000L:197000000L;
}
static int pd10_sd_set_rate(struct clk_hw *hw,unsigned long rate,unsigned long parent)
{
 struct pd10_clock *c=to_gate(hw)->c;unsigned long flags;u32 before,v,sel;
 if(rate!=192000000UL&&rate!=197000000UL)return -EINVAL;
 if(rate==READ_ONCE(c->sd_rate))return 0;
 if(readl(c->peri+4)&BIT(MSDC1))return -EBUSY;
 if(readl(c->eco)<4||readl(c->eco)>255)return -EOPNOTSUPP;
 sel=rate==192000000UL?2:1;
 spin_lock_irqsave(&c->lock,flags);
 before=readl(c->peri);
 /* Gate only MSDC1's source (bit9), never the shared PLL or bus. */
 writel(before|BIT(9),c->peri);readl(c->peri);udelay(5);
 writel((before&~(3U<<3))|BIT(9)|(sel<<3),c->peri);readl(c->peri);udelay(5);
 writel((before&~((3U<<3)|BIT(9)))|(sel<<3),c->peri);v=readl(c->peri);
 if(((v>>3)&3)!=sel||(v&BIT(9))){writel(before,c->peri);spin_unlock_irqrestore(&c->lock,flags);return -EIO;}
 WRITE_ONCE(c->sd_rate,rate);
 spin_unlock_irqrestore(&c->lock,flags);
 usleep_range(1000,1500);
 dev_info(c->dev,"MSDC1 independent source%u %lu Hz mux=%08x\n",sel,rate,v);
 return 0;
}
static void pd10_unprepare(struct clk_hw *hw) { /* preserve shared clocks */ }
static const struct clk_ops ops={.prepare=pd10_prepare,.unprepare=pd10_unprepare,.recalc_rate=pd10_rate};
static const struct clk_ops sd_ops={.prepare=pd10_prepare,.unprepare=pd10_unprepare,.recalc_rate=pd10_rate,.round_rate=pd10_sd_round_rate,.set_rate=pd10_sd_set_rate};
/* Stock rtc_ops_read_time c0325f08: 16-bit counters, year since 1968.
 * Shared RTC mapping, with explicit RTC set_time and serialized clock operations.
 * Do not change alarm, power or boot configuration registers. */
struct pd10_rtc_sample { unsigned int sec,min,hour,day,month,year,stable; };
static void pd10_rtc_sample(struct pd10_clock *c,struct pd10_rtc_sample *v)
{
 unsigned int i;
 v->stable=0;
 for(i=0;i<4;i++) {
  v->sec=readw(c->rtc+0x14);v->min=readw(c->rtc+0x18);
  v->hour=readw(c->rtc+0x1c);v->day=readw(c->rtc+0x20);
  v->month=readw(c->rtc+0x28);v->year=readw(c->rtc+0x2c);
  if(v->sec==readw(c->rtc+0x14)){v->stable=1;break;}
 }
}
/* Linux RTC class, using exact MT6575 16-bit TC registers and the
 * vendor 1968-based year representation. No alarm, PDN or power writes. */
static int pd10_rtc_read_time(struct device *d,struct rtc_time *tm)
{
 struct pd10_clock *c=dev_get_drvdata(d);struct pd10_rtc_sample v;
 mutex_lock(&c->rtc_lock);pd10_rtc_sample(c,&v);mutex_unlock(&c->rtc_lock);
 if(!v.stable||v.year>127)return -EIO;
 tm->tm_sec=v.sec;tm->tm_min=v.min;tm->tm_hour=v.hour;tm->tm_mday=v.day;tm->tm_mon=(int)v.month-1;tm->tm_year=v.year+68;
 if(rtc_valid_tm(tm))return -EINVAL;
 rtc_time64_to_tm(rtc_tm_to_time64(tm),tm);return 0;
}
static int pd10_rtc_set_time(struct device *d,struct rtc_time *tm)
{
 struct pd10_clock *c=dev_get_drvdata(d);struct pd10_rtc_sample v;int rc,end;
 time64_t wanted,actual;struct rtc_time check;
 if(rtc_valid_tm(tm)||tm->tm_year<70||tm->tm_year>195)return -EINVAL;
 if((readl(c->chip)&0xffff)!=0x6575)return -ENODEV;
 wanted=rtc_tm_to_time64(tm);
 mutex_lock(&c->rtc_lock);
 rc=rtc_wait(c);if(rc)goto out;
 writew(0x586a,c->rtc+0x68);rc=rtc_commit(c);if(rc)goto relock;
 writew(0x9136,c->rtc+0x68);rc=rtc_commit(c);if(rc)goto relock;
 writew(tm->tm_year-68,c->rtc+0x2c);writew(tm->tm_mon+1,c->rtc+0x28);
 writew(tm->tm_mday,c->rtc+0x20);writew(tm->tm_hour,c->rtc+0x1c);
 writew(tm->tm_min,c->rtc+0x18);writew(tm->tm_sec,c->rtc+0x14);
 rc=rtc_commit(c);
 if(!rc){
  pd10_rtc_sample(c,&v);
  check=(struct rtc_time){.tm_sec=v.sec,.tm_min=v.min,.tm_hour=v.hour,.tm_mday=v.day,.tm_mon=(int)v.month-1,.tm_year=v.year+68};
  if(!v.stable||rtc_valid_tm(&check))rc=-EIO;
  else {actual=rtc_tm_to_time64(&check);if(actual<wanted||actual>wanted+2)rc=-EIO;}
 }
relock:
 if(!rtc_wait(c)){writew(0,c->rtc+0x68);end=rtc_commit(c);if(!rc)rc=end;}
 else if(!rc)rc=-ETIMEDOUT;
out:
 mutex_unlock(&c->rtc_lock);return rc;
}
/* MT6575 vendor mtk_rtc.c, RTC_IRQ_STA is read-clear. The alarm
 * is enabled ONLY with a board-verified named IRQ; no Android PDN2,
 * power-on alarm or wakeup bits are written by this implementation. */
#define PD10_RTC_IRQ_STA 0x04
#define PD10_RTC_IRQ_EN 0x08
#define PD10_RTC_AL_MASK 0x10
#define PD10_RTC_AL_ENABLE BIT(0)
#define PD10_RTC_AL_ONESHOT BIT(2)
static int pd10_rtc_alarm_write_begin(struct pd10_clock *c)
{
 int rc;
 rc=rtc_wait(c);if(rc)return rc;
 writew(0x586a,c->rtc+0x68);rc=rtc_commit(c);if(rc)return rc;
 writew(0x9136,c->rtc+0x68);return rtc_commit(c);
}
static int pd10_rtc_alarm_write_end(struct pd10_clock *c,int rc)
{
 int end=rtc_wait(c);
 if(!end){writew(0,c->rtc+0x68);end=rtc_commit(c);}
 return rc?rc:end;
}
static int pd10_rtc_read_alarm(struct device *d,struct rtc_wkalrm *alarm)
{
 struct pd10_clock *c=dev_get_drvdata(d);struct rtc_time *tm=&alarm->time;
 if(c->rtc_irq<=0)return -EOPNOTSUPP;
 mutex_lock(&c->rtc_lock);
 alarm->enabled=!!(readw(c->rtc+PD10_RTC_IRQ_EN)&PD10_RTC_AL_ENABLE);
 alarm->pending=c->alarm_pending;
 tm->tm_sec=readw(c->rtc+0x30)&0x3f;tm->tm_min=readw(c->rtc+0x34)&0x3f;
 tm->tm_hour=readw(c->rtc+0x38)&0x1f;tm->tm_mday=readw(c->rtc+0x3c)&0x1f;
 tm->tm_mon=(readw(c->rtc+0x44)&0x0f)-1;tm->tm_year=(readw(c->rtc+0x48)&0x7f)+68;
 mutex_unlock(&c->rtc_lock);
 return rtc_valid_tm(tm);
}
static int pd10_rtc_alarm_irq_enable(struct device *d,unsigned int on)
{
 struct pd10_clock *c=dev_get_drvdata(d);int rc;u16 v;
 if(c->rtc_irq<=0)return -EOPNOTSUPP;
 if((readl(c->chip)&0xffff)!=0x6575)return -ENODEV;
 mutex_lock(&c->rtc_lock);
 rc=pd10_rtc_alarm_write_begin(c);
 if(!rc){
  v=readw(c->rtc+PD10_RTC_IRQ_EN);
  if(on){readw(c->rtc+PD10_RTC_IRQ_STA);c->alarm_pending=false;v|=PD10_RTC_AL_ENABLE|PD10_RTC_AL_ONESHOT;}
  else v&=~PD10_RTC_AL_ENABLE;
  writew(v,c->rtc+PD10_RTC_IRQ_EN);rc=rtc_commit(c);
 }
 rc=pd10_rtc_alarm_write_end(c,rc);
 mutex_unlock(&c->rtc_lock);return rc;
}
static int pd10_rtc_set_alarm(struct device *d,struct rtc_wkalrm *alarm)
{
 struct pd10_clock *c=dev_get_drvdata(d);struct rtc_time *tm=&alarm->time;int rc;u16 en;
 if(c->rtc_irq<=0)return -EOPNOTSUPP;
 if(rtc_valid_tm(tm)||tm->tm_year<70||tm->tm_year>195)return -EINVAL;
 if((readl(c->chip)&0xffff)!=0x6575)return -ENODEV;
 mutex_lock(&c->rtc_lock);
 rc=pd10_rtc_alarm_write_begin(c);if(rc)goto finish;
 en=readw(c->rtc+PD10_RTC_IRQ_EN)&~PD10_RTC_AL_ENABLE;
 writew(en,c->rtc+PD10_RTC_IRQ_EN);rc=rtc_commit(c);if(rc)goto finish;
 readw(c->rtc+PD10_RTC_IRQ_STA);c->alarm_pending=false;
 writew(tm->tm_sec,c->rtc+0x30);writew(tm->tm_min,c->rtc+0x34);
 writew(tm->tm_hour,c->rtc+0x38);writew(tm->tm_mday,c->rtc+0x3c);
 writew(tm->tm_mon+1,c->rtc+0x44);writew(tm->tm_year-68,c->rtc+0x48);
 writew(BIT(4),c->rtc+PD10_RTC_AL_MASK);rc=rtc_commit(c);if(rc)goto finish;
 if(alarm->enabled){writew(en|PD10_RTC_AL_ONESHOT|PD10_RTC_AL_ENABLE,c->rtc+PD10_RTC_IRQ_EN);rc=rtc_commit(c);}
finish:
 rc=pd10_rtc_alarm_write_end(c,rc);mutex_unlock(&c->rtc_lock);return rc;
}
static irqreturn_t pd10_rtc_irq_thread(int irq,void *data)
{
 struct pd10_clock *c=data;u16 status;
 mutex_lock(&c->rtc_lock);status=readw(c->rtc+PD10_RTC_IRQ_STA);
 if(status&PD10_RTC_AL_ENABLE)c->alarm_pending=true;
 mutex_unlock(&c->rtc_lock);
 if(!(status&PD10_RTC_AL_ENABLE))return IRQ_NONE;
 rtc_update_irq(c->rtcdev,1,RTC_IRQF|RTC_AF);return IRQ_HANDLED;
}
static const struct rtc_class_ops pd10_rtc_ops={.read_time=pd10_rtc_read_time,.set_time=pd10_rtc_set_time,.read_alarm=pd10_rtc_read_alarm,.set_alarm=pd10_rtc_set_alarm,.alarm_irq_enable=pd10_rtc_alarm_irq_enable};
static void pd10_rtc_irq_disable(void *data)
{struct pd10_clock *c=data;disable_irq(c->rtc_irq);}
static int pd10_register_rtc(struct device *d)
{
 struct pd10_clock *c=dev_get_drvdata(d);int rc,irq;
 struct rtc_device *r=devm_rtc_allocate_device(d);
 if(IS_ERR(r))return PTR_ERR(r);
 r->ops=&pd10_rtc_ops;r->range_min=0;r->range_max=mktime64(2095,12,31,23,59,59);
 c->rtcdev=r;c->rtc_irq=0;
 /* Stock IRQ 70 is active-low behind MT6575 polarity logic. Do not
  * attach directly to an unverified GIC SPI; require explicit DT mapping. */
 irq=of_irq_get_byname(d->of_node,"rtc");
 if(irq>0){
  rc=devm_request_threaded_irq(d,irq,NULL,pd10_rtc_irq_thread,IRQF_ONESHOT|IRQF_NO_AUTOEN,"pd10-rtc",c);
  if(!rc)c->rtc_irq=irq;
  else dev_warn(d,"RTC alarm IRQ registration failed: %d\n",rc);
 }
 if(c->rtc_irq<=0)clear_bit(RTC_FEATURE_ALARM,r->features);
 rc=devm_rtc_register_device(r);
 if(!rc&&c->rtc_irq>0){
  enable_irq(c->rtc_irq);
  rc=devm_add_action_or_reset(d,pd10_rtc_irq_disable,c);
  if(rc){c->rtc_irq=0;clear_bit(RTC_FEATURE_ALARM,r->features);}
 }
 return rc;
}
static ssize_t rtc_time_show(struct device *dev, struct device_attribute *attr, char *buf)
{
 struct pd10_clock *c=dev_get_drvdata(dev);struct pd10_rtc_sample v;
 unsigned int year,month,day,limit;
 static const u8 days[]={31,28,31,30,31,30,31,31,30,31,30,31};
 mutex_lock(&c->rtc_lock);pd10_rtc_sample(c,&v);mutex_unlock(&c->rtc_lock);year=v.year;month=v.month;day=v.day;
 if(!v.stable || v.sec>59 || v.min>59 || v.hour>23 || !month || month>12 || year>127 || !day)return -EINVAL;
 year+=1968;limit=days[month-1];
 if(month==2 && !(year%4) && ((year%100)||!(year%400)))limit++;
 if(day>limit || year<2020)return -EINVAL;
 return sysfs_emit(buf,"%04u-%02u-%02u %02u:%02u:%02u\n",year,month,day,v.hour,v.min,v.sec);
}
static DEVICE_ATTR_RO(rtc_time);
static ssize_t rtc_raw_show(struct device *dev,struct device_attribute *attr,char *buf)
{
 struct pd10_clock *c=dev_get_drvdata(dev);struct pd10_rtc_sample v;
 mutex_lock(&c->rtc_lock);pd10_rtc_sample(c,&v);mutex_unlock(&c->rtc_lock);
 return sysfs_emit(buf,"STABLE=%u YEAR_RAW=%u MONTH=%u DAY=%u HOUR=%u MIN=%u SEC=%u\n",v.stable,v.year,v.month,v.day,v.hour,v.min,v.sec);
}
static DEVICE_ATTR_RO(rtc_raw);
/* MT6575 RTC_PDN1 (rtc+0x58): bits [5:4] = RTC_PDN1_RECOVERY_MASK (0x0030),
 * bit 4 = RTC_PDN1_FAC_RESET (0x0010) boots RECOVERY in uboot/lk,
 * bit 5 = RTC_PDN1_FASTBOOT (0x0020) boots BOOTLOADER/FASTBOOT.
 * Preserves BIT(9) (RADIO32K) and all unrelated bits. */
static int pd10_rtc_set_reboot_mode_locked(struct pd10_clock *c, u16 mode_bits)
{
 u16 pdn, next;
 int rc;
 if ((readl(c->chip) & 0xffff) != 0x6575)
  return -ENODEV;
 rc = rtc_wait(c);
 if (rc)
  return rc;
 pdn = readw(c->rtc + 0x58);
 next = (u16)((pdn & ~0x0030U) | (mode_bits & 0x0030U));
 writew(0x586a, c->rtc + 0x68);
 rc = rtc_commit(c);
 if (rc)
  return rc;
 writew(0x9136, c->rtc + 0x68);
 rc = rtc_commit(c);
 if (rc)
  return rc;
 writew(next, c->rtc + 0x58);
 rc = rtc_commit(c);
 if (!rc && readw(c->rtc + 0x58) != next)
  rc = -EIO;
 if (!rtc_wait(c)) {
  int end;
  writew(0, c->rtc + 0x68);
  end = rtc_commit(c);
  if (!rc)
   rc = end;
 } else if (!rc) {
  rc = -ETIMEDOUT;
 }
 return rc;
}
static ssize_t rtc_reboot_mode_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count)
{
 struct pd10_clock *c = dev_get_drvdata(dev);
 u16 mode_bits;
 bool recovery;
 int rc;
 if (sysfs_streq(buf, "recovery")) {
  mode_bits = 0x0010U;
  recovery = true;
 } else if (sysfs_streq(buf, "bootloader") || sysfs_streq(buf, "fastboot")) {
  mode_bits = 0x0020U;
  recovery = true;
 } else if (sysfs_streq(buf, "normal")) {
  mode_bits = 0U;
  recovery = false;
 } else
  return -EINVAL;
 mutex_lock(&c->rtc_lock);
 rc = pd10_rtc_set_reboot_mode_locked(c, mode_bits);
 if (!rc)
  WRITE_ONCE(c->reboot_recovery, recovery);
 mutex_unlock(&c->rtc_lock);
 return rc ? rc : (ssize_t)count;
}
static int pd10_rgu_restart(struct notifier_block *nb, unsigned long action, void *data)
{
 struct pd10_clock *c = container_of(nb, struct pd10_clock, restart_nb);
 const char *cmd = data;
 bool recovery = pd10_rgu_is_recovery_cmd(cmd, READ_ONCE(c->reboot_recovery));
 u16 mode = pd10_rgu_restart_mode_value(recovery);
 int i;
 (void)action;
 if (!c->rgu)
  return NOTIFY_DONE;
 writew(PD10_RGU_RESTART_KEY, c->rgu + PD10_RGU_RESTART);
 writew(mode, c->rgu + PD10_RGU_MODE);
 (void)readw(c->rgu + PD10_RGU_MODE);
 udelay(100);
 for (i = 0; i < 10; i++) {
  writew(PD10_RGU_SWRST_KEY, c->rgu + PD10_RGU_SWRST);
  mdelay(5);
 }
 return NOTIFY_DONE;
}
static void pd10_unregister_restart(void *data)
{
 struct pd10_clock *c = data;
 unregister_restart_handler(&c->restart_nb);
}
static struct pd10_clock *pd10_poweroff_clk;
static void pd10_rtc_power_off(void)
{
 struct pd10_clock *c = READ_ONCE(pd10_poweroff_clk);
 if (!c || !c->rtc || !c->chip || (readl(c->chip) & 0xffffU) != 0x6575U)
  return;
 pr_emerg("PD10: MT6575 RTC BBPU poweroff\n");
 (void)rtc_wait(c);
 writew(pd10_rtc_bbpu_powerdown_value(true), c->rtc + PD10_RTC_BBPU_REG);
 (void)rtc_commit(c);
 mdelay(200);
 /* Fallback if external power keeps AUTO latched: drop AUTO as well. */
 (void)rtc_wait(c);
 writew(pd10_rtc_bbpu_powerdown_value(false), c->rtc + PD10_RTC_BBPU_REG);
 (void)rtc_commit(c);
 mdelay(500);
}
static void pd10_unregister_poweroff(void *data)
{
 struct pd10_clock *c = data;
 if (pm_power_off == pd10_rtc_power_off)
  pm_power_off = NULL;
 if (READ_ONCE(pd10_poweroff_clk) == c)
  WRITE_ONCE(pd10_poweroff_clk, NULL);
}
static DEVICE_ATTR_WO(rtc_reboot_mode);
static struct attribute *pd10_clk_attrs[]={&dev_attr_rtc_time.attr,&dev_attr_rtc_raw.attr,&dev_attr_rtc_reboot_mode.attr,NULL};
static const struct attribute_group pd10_clk_group={.attrs=pd10_clk_attrs};
static int pd10_clk_probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev; struct pd10_clock *c; int i,ret;
 struct resource *mm2_resource;
 static const unsigned int ids[]={MSDC1,I2C2,3,71,72,101,132,135,136,28,9,160,177,163,162,164,174,176,179,MSDC0,MSDC3,29,178,RADIO32K,31,UART2,64,65,66,67,68,69,70,134,120,123,124,108,121,122};
 static const char * const names[]={"mt6575-pd10-msdc1","mt6575-pd10-i2c2","mt6575-pd10-pwm2","mt6575-pd10-larb1-emi","mt6575-pd10-larb0-emi","mt6575-pd10-lcd","mt6575-pd10-dpi","mt6575-pd10-larb1","mt6575-pd10-larb0","mt6575-pd10-i2c0","mt6575-pd10-usb0","mt6575-pd10-larb3-full","mt6575-pd10-larb3-half","mt6575-pd10-g2d","mt6575-pd10-gdc-share","mt6575-pd10-mfg","mt6575-pd10-g3d","mt6575-pd10-gdc-half","mt6575-pd10-mfg-half","mt6575-pd10-msdc0","mt6575-pd10-msdc3","mt6575-pd10-i2c1","mt6575-pd10-audio-core","mt6575-pd10-radio32k","mt6575-pd10-auxadc","mt6575-pd10-uart2","mt6575-pd10-vbuf","mt6575-pd10-vdec","mt6575-pd10-venc","mt6575-pd10-larb2-acp","mt6575-pd10-larb2-260m","mt6575-pd10-larb2-emi","mt6575-pd10-larb2-acp-emi","mt6575-pd10-larb2","mt6575-pd10-jpeg-dma","mt6575-pd10-jpeg-dec","mt6575-pd10-jpeg-enc","mt6575-pd10-rgb-rot0","mt6575-pd10-brz-mout","mt6575-pd10-brz"};
 if (!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 c=devm_kzalloc(d,sizeof(*c),GFP_KERNEL); if (!c) return -ENOMEM;
 c->dev=d; c->sd_rate=197000000UL; spin_lock_init(&c->lock);mutex_init(&c->rtc_lock);
 c->peri=devm_platform_ioremap_resource(pdev,0); if (IS_ERR(c->peri)) return PTR_ERR(c->peri);
 c->wpll=devm_platform_ioremap_resource(pdev,1); if (IS_ERR(c->wpll)) return PTR_ERR(c->wpll);
 c->mm=devm_platform_ioremap_resource(pdev,2); if(IS_ERR(c->mm)) return PTR_ERR(c->mm);
 c->power=devm_platform_ioremap_resource(pdev,3); if(IS_ERR(c->power)) return PTR_ERR(c->power);
 c->power_status=devm_platform_ioremap_resource(pdev,4); if(IS_ERR(c->power_status)) return PTR_ERR(c->power_status);
 c->chip=devm_platform_ioremap_resource(pdev,5); if(IS_ERR(c->chip)) return PTR_ERR(c->chip);
 c->mdpll=devm_platform_ioremap_resource(pdev,6); if(IS_ERR(c->mdpll)) return PTR_ERR(c->mdpll);
 c->mm_mux=devm_platform_ioremap_resource(pdev,7); if(IS_ERR(c->mm_mux)) return PTR_ERR(c->mm_mux);
 c->rtc=devm_platform_ioremap_resource(pdev,8);if(IS_ERR(c->rtc))return PTR_ERR(c->rtc);
 {struct pd10_rtc_sample sample;pd10_rtc_sample(c,&sample);
 dev_info(d,"RTC EARLY stable=%u year=%u month=%u day=%u hour=%u min=%u sec=%u CON=%04x BBPU=%04x PDN1=%04x POWERKEY=%04x/%04x\n",sample.stable,sample.year,sample.month,sample.day,sample.hour,sample.min,sample.sec,readw(c->rtc+0x78),readw(c->rtc),readw(c->rtc+0x58),readw(c->rtc+0x50),readw(c->rtc+0x54));}
 c->audpll=devm_platform_ioremap_resource(pdev,9);if(IS_ERR(c->audpll))return PTR_ERR(c->audpll);
 c->top=devm_platform_ioremap_resource(pdev,10);if(IS_ERR(c->top))return PTR_ERR(c->top);
 c->upll=devm_platform_ioremap_resource(pdev,11);if(IS_ERR(c->upll))return PTR_ERR(c->upll);
 if(of_property_read_bool(d->of_node,"yecon,wmt-uart-clock")){
  c->mainpll=devm_ioremap(d,0xc0007120,8);if(!c->mainpll)return -ENOMEM;
  dev_info(d,"PD10 UART2 source %lu Hz (read-only bus PLL calculation)\n",pd10_uart_rate(readl(c->top),readl(c->top+4),readw(c->mainpll),readw(c->mainpll+4)));
 }
 /* These two ranges exist only in the experimental graphics variants. */
 mm2_resource=platform_get_resource_byname(pdev,IORESOURCE_MEM,"mmsys2");
 if(mm2_resource) {
  c->mm2_bytes=resource_size(mm2_resource);
  c->mm2=devm_platform_ioremap_resource_byname(pdev,"mmsys2");if(IS_ERR(c->mm2))return PTR_ERR(c->mm2);
  c->power2=devm_platform_ioremap_resource_byname(pdev,"mm2-power");if(IS_ERR(c->power2))return PTR_ERR(c->power2);
 }
 /* ECO is a read-only alias of a register owned by MSDC; no second resource claim. */
 c->eco=devm_ioremap(d,0xc1230104,4); if (!c->eco) return -ENOMEM;
 c->eco0=devm_ioremap(d,0xc1220104,4);if(!c->eco0)return -ENOMEM;
 c->eco3=devm_ioremap(d,0xc1240104,4);if(!c->eco3)return -ENOMEM;
 c->data=devm_kzalloc(d,struct_size(c->data,hws,181),GFP_KERNEL); if (!c->data) return -ENOMEM;
 c->data->num=181; for(i=0;i<181;i++) c->data->hws[i]=ERR_PTR(-ENOENT);
 for(i=0;i<ARRAY_SIZE(ids);i++) {
  struct clk_init_data init={.name=names[i],.ops=ids[i]==MSDC1?&sd_ops:&ops,.flags=CLK_GET_RATE_NOCACHE|CLK_IGNORE_UNUSED};
  if(ids[i]==UART2&&!c->mainpll)continue;
  if(ids[i]>=160&&ids[i]!=RADIO32K&&!c->mm2)continue;
  c->g[i].c=c; c->g[i].id=ids[i]; c->g[i].hw.init=&init;
  ret=devm_clk_hw_register(d,&c->g[i].hw); if(ret) return ret;
  c->data->hws[ids[i]]=&c->g[i].hw;
 }
 ret=devm_of_clk_add_hw_provider(d,of_clk_hw_onecell_get,c->data);
 if(ret)return ret;
 platform_set_drvdata(pdev,c);
 ret=devm_device_add_group(d,&pd10_clk_group);
 if(ret)dev_warn(d,"PD10 RTC diagnostic attribute unavailable: %d\n",ret);
 ret=pd10_register_rtc(d);
 if(ret)dev_warn(d,"PD10 RTC class registration failed: %d\n",ret);
 /* Map MT6575 TopRGU without claiming a second resource (mtk-wdt owns the
  * platform resource) and register a higher-priority restart handler (200 > 128)
  * so reboot() programs WDT_MODE EXTEN/AUTO_RESTART before WDT_SWRST. */
 c->rgu=devm_ioremap(d,PD10_RGU_BASE,PD10_RGU_SIZE);
 if(c->rgu){
  c->restart_nb.notifier_call=pd10_rgu_restart;
  c->restart_nb.priority=200;
  ret=register_restart_handler(&c->restart_nb);
  if(ret){
   dev_warn(d,"PD10 RGU restart handler registration failed: %d\n",ret);
  }else{
   ret=devm_add_action_or_reset(d,pd10_unregister_restart,c);
   if(ret)dev_warn(d,"PD10 RGU restart cleanup registration failed: %d\n",ret);
  }
 }else{
  dev_warn(d,"PD10 RGU restart ioremap failed\n");
 }
 WRITE_ONCE(pd10_poweroff_clk, c);
 if (!pm_power_off) {
  pm_power_off = pd10_rtc_power_off;
  ret = devm_add_action_or_reset(d, pd10_unregister_poweroff, c);
  if (ret)
   dev_warn(d, "PD10 RTC poweroff cleanup registration failed: %d\n", ret);
 }
 return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-clocks"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=pd10_clk_probe,.driver={.name="pd10-mt6575-clk",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
