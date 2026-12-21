// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 I2C2 channel 1 FIFO controller. Restricted to the MT6329 bank0
 * address and the two read-only bank1 calibration bytes. No bus scan, DMA, or IRQ. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "pd10-i2c-read-policy.h"
#include "pd10-spk-policy.h"
static bool speaker_access;
module_param(speaker_access,bool,0400);
MODULE_PARM_DESC(speaker_access,"Enable only stock MT6329 bank1 speaker fields");
static bool charger_manage;
module_param(charger_manage,bool,0400);
MODULE_PARM_DESC(charger_manage,"Enable allowlisted stock NCP1851 watchdog/charging profile writes");
#define DATA 0x00
#define ADDR 0x04
#define MASK 0x08
#define STAT 0x0c
#define CTRL 0x10
#define LEN 0x14
#define NUM 0x18
#define TIMING 0x20
#define START 0x24
#define FIFO 0x30
#define CLEAR 0x38
#define IO 0x40
#define HS 0x48
#define RESET 0x50
#define IRQSEL 0x60
struct pd10_i2c { void __iomem *b; struct clk *clk; struct i2c_adapter a; u32 allowed; bool bma_active; };
static void wr(struct pd10_i2c *i,u32 r,u32 v) { writel(v,i->b+r); }
static int pd10_i2c_raw(struct i2c_adapter *a,struct i2c_msg *m,int n)
{
 struct pd10_i2c *i=i2c_get_adapdata(a); bool combined=n==2,read;
 unsigned int j,rx=0,tx=0; u32 st,ctrl=BIT(5)|BIT(3); int rc;
 if(n<1||n>2) return -EOPNOTSUPP;
 for(j=0;j<n;j++) if(m[j].addr!=m[0].addr || !m[j].len || m[j].len>8 || (m[j].flags&~(I2C_M_RD|I2C_M_DMA_SAFE))) return -EOPNOTSUPP;
 read=!!(m[0].flags&I2C_M_RD);
 if(combined) {
  if(read||!(m[1].flags&I2C_M_RD)) return -EOPNOTSUPP;
  tx=m[0].len; rx=m[1].len; ctrl|=BIT(4)|BIT(1);
 } else if(read) rx=m[0].len; else tx=m[0].len;
 wr(i,MASK,0); writew(7,i->b+STAT); wr(i,CLEAR,1);
 wr(i,ADDR,(m[0].addr<<1)|read); wr(i,CTRL,ctrl);
 wr(i,LEN,combined ? tx|(rx<<8) : tx+rx); wr(i,NUM,n);
 for(j=0;j<tx;j++) writeb(m[0].buf[j],i->b+DATA);
 wr(i,START,1);
 /* Atomic polling is bounded even when the clockevent workaround is imperfect. */
 rc=readl_poll_timeout_atomic(i->b+STAT,st,st&7,10,100000);
 if(!rc && (st&6)) rc=-EREMOTEIO;
 if(!rc && (!(st&1) || (rx && ((readl(i->b+FIFO)>>4)&15)!=rx))) rc=-EIO;
 if(!rc) for(j=0;j<rx;j++) m[combined?1:0].buf[j]=readb(i->b+DATA);
 writew(7,i->b+STAT); wr(i,CLEAR,1);
 if(rc) dev_err_ratelimited(&a->dev,"I2C transfer failed %d stat=%08x\n",rc,st);
 return rc?rc:n;
}
/* Adapter lock is held by I2C core. Read-modify-check under the same lock.
 * Single byte bank1 writes cannot change a bit outside the speaker mask. */
static int pd10_i2c_xfer(struct i2c_adapter *a,struct i2c_msg *m,int n)
{
 struct pd10_i2c *i=i2c_get_adapdata(a); unsigned int reg; u8 old=0;
 struct i2c_msg rd[2]; int rc;
 if(n<1||n>2||!m[0].len)return -EOPNOTSUPP;
 if(i->allowed==0x5d && m[0].addr!=0x5d){
  if(i->bma_active&&n==1&&m[0].addr==0x18&&m[0].len==2&&
     !(m[0].flags&~I2C_M_DMA_SAFE)&&m[0].buf[0]==0x11){
   u8 idreg=0,modereg=0x11,id=0;
   rd[0]=(struct i2c_msg){.addr=0x18,.len=1,.buf=&idreg};
   rd[1]=(struct i2c_msg){.addr=0x18,.flags=I2C_M_RD,.len=1,.buf=&id};
   rc=pd10_i2c_raw(a,rd,2);if(rc!=2)return rc<0?rc:-EIO;
   rd[0].buf=&modereg;rd[1].buf=&old;
   rc=pd10_i2c_raw(a,rd,2);if(rc!=2)return rc<0?rc:-EIO;
   if(!pd10_bma_mode_ok(0x18,modereg,id,old,m[0].buf[1]))return -EPERM;
   return pd10_i2c_raw(a,m,n);
  }
  if(charger_manage&&n==1&&m[0].addr==0x36&&m[0].len==2&&
     !(m[0].flags&~I2C_M_DMA_SAFE)){
   if(!pd10_ncp1851_write_ok(0x36,m[0].buf[0],m[0].buf[1]))return -EPERM;
   return pd10_i2c_raw(a,m,n);
  }
  if(n!=2 || m[1].addr!=m[0].addr || m[0].len!=1 || (m[0].flags&I2C_M_RD) || !(m[1].flags&I2C_M_RD) || !pd10_aux_read_ok(m[0].addr,m[0].buf[0],m[1].len))return -EOPNOTSUPP;
 } else if(m[0].addr!=i->allowed){
  if(i->allowed!=0x60||m[0].addr!=0x61||(m[0].flags&I2C_M_RD))return -EOPNOTSUPP;
  reg=m[0].buf[0];
  if(n==2 && m[1].addr==0x61 && m[0].len==1 && m[1].len==1 && (m[1].flags&I2C_M_RD)){
   if(reg!=0x92 && reg!=0x93 && !(speaker_access&&pd10_spk_mask(reg)))return -EOPNOTSUPP;
  } else {
   if(!speaker_access||n!=1||m[0].len!=2||m[0].flags||!pd10_spk_mask(reg))return -EOPNOTSUPP;
   rd[0]=(struct i2c_msg){.addr=0x61,.len=1,.buf=m[0].buf};
   rd[1]=(struct i2c_msg){.addr=0x61,.flags=I2C_M_RD,.len=1,.buf=&old};
   rc=pd10_i2c_raw(a,rd,2);if(rc!=2)return rc<0?rc:-EIO;
   if(!pd10_spk_update_ok(reg,old,m[0].buf[1]))return -EPERM;
  }
 }
 return pd10_i2c_raw(a,m,n);
}
static u32 pd10_i2c_func(struct i2c_adapter *a) { return I2C_FUNC_I2C; }
static const struct i2c_algorithm algo={.master_xfer=pd10_i2c_xfer,.functionality=pd10_i2c_func};
static void release_clk(void *p) { clk_disable_unprepare(p); }
static int pd10_i2c_probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev; struct pd10_i2c *i; int rc;
 if(!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 i=devm_kzalloc(d,sizeof(*i),GFP_KERNEL); if(!i) return -ENOMEM;
 i->allowed=of_device_is_compatible(d->of_node,"yecon,pd10-mt6575-i2c0")?0x5d:0x60;
 i->bma_active=of_property_read_bool(d->of_node,"yecon,bma-active");
 i->b=devm_platform_ioremap_resource(pdev,0); if(IS_ERR(i->b)) return PTR_ERR(i->b);
 i->clk=devm_clk_get(d,NULL); if(IS_ERR(i->clk)) return dev_err_probe(d,PTR_ERR(i->clk),"I2C clock\n");
 rc=clk_prepare_enable(i->clk); if(rc) return rc;
 rc=devm_add_action_or_reset(d,release_clk,i->clk); if(rc) return rc;
 wr(i,RESET,1); udelay(10); wr(i,MASK,0); wr(i,IRQSEL,0);
 /* Very conservative divisor, preserve unrelated timing fields. */
 writew((readw(i->b+TIMING)&~0x073f)|0x073f,i->b+TIMING);
 writew(readw(i->b+HS)&~1,i->b+HS); wr(i,IO,3);
 i->a.owner=THIS_MODULE; i->a.algo=&algo; i->a.dev.parent=d; i->a.dev.of_node=d->of_node;
 strscpy(i->a.name,"MT6575 PD10 I2C PIO",sizeof(i->a.name));
 i->a.timeout=msecs_to_jiffies(200); i2c_set_adapdata(&i->a,i);
 return devm_i2c_add_adapter(d,&i->a);
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-i2c2"},{.compatible="yecon,pd10-mt6575-i2c0"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=pd10_i2c_probe,.driver={.name="pd10-i2c2",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
