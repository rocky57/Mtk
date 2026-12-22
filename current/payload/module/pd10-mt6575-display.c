// SPDX-License-Identifier: GPL-2.0-only
/* PD10 AT070TNA2 native scanout. MT6575 vendor register layout, stock PD10
 * timing and GPIO values recovered from the original kernel binary.
 * Direct RGB565 DPI bypasses the Android LCD overlay/writeback compositor.
 */
#include <linux/backlight.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_data/simplefb.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/atomic.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include "pd10-flip.h"
#define WIDTH 1024
#define HEIGHT 600
#define STRIDE (WIDTH*2)
#define FB_BYTES (HEIGHT*STRIDE)
#define FB_BASE 0x1fac0000U
#define DPI_EN 0x00
#define DPI_CNTL 0x04
#define DPI_INT_EN 0x08
#define DPI_INT_STA 0x0c
#define DPI_STATUS 0xa0
#define DPI_VSYNC BIT(8)
struct pd10_display {
 struct device *dev;
 void __iomem *dpi,*lcd,*phy,*route,*pad,*ana,*iso,*pwm,*larb1_mmu;
 struct gpio_desc *vled,*standby,*reset,*lvds;
 struct clk_bulk_data *clks;
 struct platform_device *fb;
 struct backlight_device *bl;
 atomic_t vsync;
 int irq;
 wait_queue_head_t wait;
 bool running,clocks_on,irq_on;
};
static void upd16(void __iomem *a,u16 mask,u16 val)
{ writew((readw(a)&~mask)|(val&mask),a); }
static void upd32(void __iomem *a,u32 mask,u32 val)
{ writel((readl(a)&~mask)|(val&mask),a); }
static irqreturn_t dpi_irq(int irq,void *arg)
{
 struct pd10_display *d=arg; u32 status=readl(d->dpi+DPI_INT_STA);
 if (!(status&DPI_VSYNC)) return IRQ_NONE;
 writel(0,d->dpi+DPI_INT_EN); /* one-shot VSYNC, avoid an interrupt storm */
 writel(0,d->dpi+DPI_INT_STA);
 atomic_inc(&d->vsync);
 wake_up(&d->wait);
 return IRQ_HANDLED;
}
static DEFINE_MUTEX(dpi_lock);
static struct pd10_display *active_dpi;

/* Re-arm the original one-shot IRQ only while a flip is pending. A
 * missing VSYNC must not strand the LCD on a buffer about to be freed. */
static int dpi_wait(struct pd10_display *d)
{
 int n;
 writel(0,d->dpi+DPI_INT_EN);
 synchronize_irq(d->irq);
 writel(0,d->dpi+DPI_INT_STA);
 n=atomic_read(&d->vsync);
 writel(DPI_VSYNC,d->dpi+DPI_INT_EN);
 if(wait_event_timeout(d->wait,atomic_read(&d->vsync)!=n,msecs_to_jiffies(80)))
  return 0;
 writel(0,d->dpi+DPI_INT_EN);
 synchronize_irq(d->irq);
 return -ETIMEDOUT;
}

int pd10_dpi_flip(u32 address,u32 *sequence)
{
 struct pd10_display *d;
 int ret=-ENODEV;

 mutex_lock(&dpi_lock);
 d=active_dpi;
 if(!d || !d->irq || !d->running) goto out;
 ret=-EINVAL;
 if((address&4095) || address>0x20000000U-FB_BYTES ||
    readl(d->dpi+DPI_CNTL)!=0x7000 || readl(d->dpi+0x34)!=STRIDE) goto out;
 ret=dpi_wait(d);
 if(!ret) {
  u32 target=address ? address : FB_BASE;
  dma_wmb();
  writel(target,d->dpi+0x30);
  ret=readl(d->dpi+0x30)==target ? dpi_wait(d) : -EIO;
 }
 if(ret){
  writel(FB_BASE,d->dpi+0x30);
  readl(d->dpi+0x30);
 }
 *sequence=atomic_read(&d->vsync);
out:
 mutex_unlock(&dpi_lock);
 return ret;
}
EXPORT_SYMBOL_GPL(pd10_dpi_flip);

/* Stock second PWM channel, FIFO mode, high/low duration 1, continuous. */
static void pwm_set(struct pd10_display *d,unsigned int level)
{
 u32 lo,hi; void __iomem *p=d->pwm+0x50;
 level=min(level,64U);
 upd32(d->pwm,BIT(1),0);
 if (!level) return;
 lo=level>=32?~0U:(BIT(level)-1);
 hi=level<=32?0:level==64?~0U:(BIT(level-32)-1);
 writel(63U<<9,p); /* new FIFO, block clock, divider 1 */
 writel(1,p+0x04); writel(1,p+0x08); writel(0,p+0x0c);
 writel(lo,p+0x20); writel(hi,p+0x24); writel(0,p+0x28);
 upd32(d->pwm,BIT(1),BIT(1));
}
static int bl_update(struct backlight_device *bl)
{
 struct pd10_display *d=bl_get_data(bl);
 if(d->clocks_on) pwm_set(d,backlight_get_brightness(bl));
 return 0;
}
static const struct backlight_ops bl_ops={.update_status=bl_update};
static void stop(void *arg)
{
 struct pd10_display *d=arg;
 mutex_lock(&dpi_lock);
 if(active_dpi==d) active_dpi=NULL;
 mutex_unlock(&dpi_lock);
 if(d->fb) { platform_device_unregister(d->fb); d->fb=NULL; }
 if(d->clocks_on) {
  pwm_set(d,0);
  if(d->running) {
   writel(0,d->dpi+DPI_INT_EN); writel(0,d->dpi+DPI_EN);
  }
  clk_bulk_disable_unprepare(7,d->clks); d->clocks_on=false;
 }
}
static int pll_init(struct pd10_display *d)
{
 /* Sequence from enable_mipi + DPI_Init_PLL. No CPU/DRAM PLL changes. */
 if (readl(d->iso)&BIT(12)) {
  dev_err(d->dev,"MIPI RX active; refusing to reprogram shared TX PLL\n");
  return -EBUSY;
 }
 upd16(d->ana,BIT(4),BIT(4));
 upd32(d->iso,BIT(4),0);
 upd16(d->phy,3,3);
 upd16(d->phy+0x18,3,3);
 writew(0x4008,d->phy+0x24);
 upd32(d->iso,BIT(8),BIT(8));
 writew(0x8000,d->route);
 upd16(d->phy+0x0c,0x000c,0);
 /* Stock PD10: div1=46, div2=6. */
 upd32(d->phy,0x23,0x23);
 upd32(d->phy+4,0x0f7f,46|(6<<8));
 upd32(d->pad,7,1);
 usleep_range(1000,2000);
 dev_info(d->dev,"PLL: CON0=%08x CON1=%08x iso=%08x pad=%08x\n",readl(d->phy),readl(d->phy+4),readl(d->iso),readl(d->pad));
 if ((readl(d->phy+4)&0xf7f)!=(46|(6<<8)) || (readl(d->phy)&0x23)!=0x23) return -EIO;
 return 0;
}
static int panel_on(struct pd10_display *d)
{
 struct pinctrl *p; struct pinctrl_state *s; int ret;
 /* Same four GPIO lines and timing as PD10 stock lcm_init. */
 if((ret=gpiod_direction_output(d->vled,1))) return ret;
 msleep(30);
 if((ret=gpiod_direction_output(d->standby,1))) return ret;
 msleep(10);
 if((ret=gpiod_direction_output(d->reset,1))) return ret;
 msleep(10);
 p=devm_pinctrl_get(d->dev); if(IS_ERR(p)) return PTR_ERR(p);
 s=pinctrl_lookup_state(p,"panel"); if(IS_ERR(s)) return PTR_ERR(s);
 ret=pinctrl_select_state(p,s); if(ret) return ret;
 msleep(20);
 if((ret=gpiod_direction_output(d->lvds,1))) return ret;
 msleep(200); return 0;
}
static int pd10_display_probe(struct platform_device *pdev)
{
 struct device *dev=&pdev->dev; struct pd10_display *d;
 struct resource fbres={.start=FB_BASE,.end=FB_BASE+FB_BYTES-1,.flags=IORESOURCE_MEM,.name="PD10 DPI scanout"};
 struct simplefb_platform_data pdata={.width=WIDTH,.height=HEIGHT,.stride=STRIDE,.format="r5g6b5"};
 struct backlight_properties props={.type=BACKLIGHT_RAW,.max_brightness=64,.brightness=16};
 static const char * const names[]={"larb1-emi","larb0-emi","larb1","larb0","lcd","dpi","pwm"};
 struct device_node *mem; u32 range[2],reserve[2],v; int i,ret,irq; void __iomem *fb;
 if(!of_machine_is_compatible("yecon,pd10")) return -ENODEV;
 if(of_property_read_u32_array(dev->of_node,"yecon,scanout",range,2)||range[0]!=FB_BASE||range[1]!=FB_BYTES) return -EINVAL;
 mem=of_parse_phandle(dev->of_node,"memory-region",0); if(!mem) return -EINVAL;
 ret=of_property_read_u32_array(mem,"reg",reserve,2); of_node_put(mem);
 if(ret||reserve[0]!=0x1f600000||reserve[1]!=0x00a00000||fbres.end>=(u64)reserve[0]+reserve[1]) return -EINVAL;
 d=devm_kzalloc(dev,sizeof(*d),GFP_KERNEL); if(!d) return -ENOMEM;
 d->dev=dev; init_waitqueue_head(&d->wait); atomic_set(&d->vsync,0);
#define MAP(field,name) do { d->field=devm_platform_ioremap_resource_byname(pdev,name); if(IS_ERR(d->field)) return PTR_ERR(d->field); } while(0)
 MAP(dpi,"dpi"); MAP(lcd,"lcd"); MAP(phy,"mipi"); MAP(route,"pll-route"); MAP(pad,"io-pad"); MAP(ana,"ana26"); MAP(iso,"mipi-iso"); MAP(pwm,"pwm"); MAP(larb1_mmu,"larb1-mmu-enable");
#undef MAP
#define GPIO(field,name) do { d->field=devm_gpiod_get(dev,name,GPIOD_ASIS); if(IS_ERR(d->field)) return PTR_ERR(d->field); } while(0)
 GPIO(vled,"vled"); GPIO(standby,"standby"); GPIO(reset,"reset"); GPIO(lvds,"lvds");
#undef GPIO
 d->clks=devm_kcalloc(dev,ARRAY_SIZE(names),sizeof(*d->clks),GFP_KERNEL); if(!d->clks) return -ENOMEM;
 for(i=0;i<ARRAY_SIZE(names);i++) d->clks[i].id=names[i];
 ret=devm_clk_bulk_get(dev,ARRAY_SIZE(names),d->clks); if(ret) return ret;
 ret=clk_bulk_prepare_enable(ARRAY_SIZE(names),d->clks); if(ret) return ret;
 d->clocks_on=true;
 ret=devm_add_action_or_reset(dev,stop,d); if(ret) return ret;
 dev_info(dev,"display clocks enabled, DPI=%08x LCD=%08x\n",readl(d->dpi+DPI_EN),readl(d->lcd));
 pwm_set(d,0);
 /* Stop inherited scanout; do not start LCD writeback DMA. */
 writel(0,d->dpi+DPI_INT_EN); writel(0,d->dpi+DPI_EN); d->running=true;
 if(readl_poll_timeout(d->dpi+DPI_STATUS,v,!(v&BIT(0)),10,100000)) return -ETIMEDOUT;
 if(readl_poll_timeout(d->lcd,v,!(v&0x7b),10,100000)) {
  dev_err(dev,"LCD engine not idle (%08x), stopping without writing DMA configuration\n",v); return -EBUSY;
 }
 writel(0,d->lcd+4);
 /* M4U direct physical mode: MT6575 vendor port enumeration gives
  * LARB1 slot 2 for DPI; MT6577 M4U source uses LARB+0x200 as
  * virtual-address enable bitmap. Only DPI bit is modified, after idle.
  * This is a narrow experimental bypass, not a Linux IOMMU driver. */
 v=readl(d->larb1_mmu);if(v==0xffffffff)return -EIO;
 writel(v&~BIT(2),d->larb1_mmu);
 if(readl(d->larb1_mmu)&BIT(2))return -EIO;
 dev_info(dev,"DPI M4U bypass: %08x -> %08x\n",v,readl(d->larb1_mmu));
 ret=pll_init(d); if(ret) return ret;
 /* The scanout is inside the stock reservation, with no system-RAM writes. */
 fb=ioremap_wc(FB_BASE,FB_BYTES); if(!fb) return -ENOMEM;
 /* Dark blue until fbcon takes over; visual confirmation independent of fbcon. */
 for(i=0;i<WIDTH*HEIGHT;i++) writew(0x0010,fb+2*i);
 wmb(); iounmap(fb);
 writel(0x7000,d->dpi+DPI_CNTL); /* RGB565, FB0, no LCD synchronization */
 writel(WIDTH|(HEIGHT<<16),d->dpi+0x10);
 writel(1|(1<<8),d->dpi+0x14);
 for(i=0;i<3;i++){writel(FB_BASE,d->dpi+0x30+8*i);writel(STRIDE,d->dpi+0x34+8*i);}
 writel(400|(496<<16),d->dpi+0x60); writel(8|(8<<16),d->dpi+0x64);
 writel(0x200,d->dpi+0x68);
 writel(127|(151<<8)|(39<<16),d->dpi+0x70);
 writel(2|(21<<8)|(9<<16),d->dpi+0x74);
 writel(0,d->dpi+0x80); writel(0x41,d->dpi+0x90);
 upd32(d->dpi+0x94,0x1f,0); writel(0,d->dpi+DPI_INT_STA);
 ret=panel_on(d); if(ret) return ret;
 irq=platform_get_irq_optional(pdev,0);
 if(irq>0) {
  ret=devm_request_irq(dev,irq,dpi_irq,0,"pd10-dpi",d);
  if(!ret) { d->irq_on=true; d->irq=irq; }
  else dev_warn(dev,"VSYNC IRQ unavailable: %d\n",ret);
 }
 if(d->irq_on) writel(DPI_VSYNC,d->dpi+DPI_INT_EN);
 writel(1,d->dpi+DPI_EN);
 msleep(150);
 dev_info(dev,"DPI scanout base=%08x pitch=%u status=%08x vsync=%d raw_irq=%08x errors=%08x checksum=%08x\n",readl(d->dpi+0x30),readl(d->dpi+0x34),readl(d->dpi+DPI_STATUS),atomic_read(&d->vsync),readl(d->dpi+DPI_INT_STA),readl(d->dpi+0xa4),readl(d->dpi+0xac));
 /* Keep scanout active even if IRQ delivery is broken; no IRQ flood. */
 writel(0,d->dpi+DPI_INT_EN); writel(0,d->dpi+DPI_INT_STA);
 if(d->irq_on) { synchronize_irq(irq); d->irq_on=false; }
 if(readl(d->dpi+0x30)!=FB_BASE||readl(d->dpi+0x34)!=STRIDE||!(readl(d->dpi+DPI_EN)&1)) return -EIO;
 d->bl=devm_backlight_device_register(dev,"pd10-lcd",dev,d,&bl_ops,&props);
 if(IS_ERR(d->bl)) return PTR_ERR(d->bl);
 backlight_update_status(d->bl);
 /* Reuse the generic Linux fbdev frontend only AFTER configuring hardware. */
 d->fb=platform_device_register_resndata(dev,"simple-framebuffer",PLATFORM_DEVID_AUTO,&fbres,1,&pdata,sizeof(pdata));
 if(IS_ERR(d->fb)) {ret=PTR_ERR(d->fb);d->fb=NULL;return ret;}
 mutex_lock(&dpi_lock); active_dpi=d; mutex_unlock(&dpi_lock);
 dev_info(dev,"PD10 native display initialized; fbcon binding and visible image require validation\n");
 return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-display"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=pd10_display_probe,.driver={.name="pd10-mt6575-display",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 MT6575 AT070TNA2 native DPI scanout and backlight");
