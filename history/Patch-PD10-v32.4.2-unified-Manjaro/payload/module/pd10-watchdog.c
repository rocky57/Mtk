// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 RGU. Vendor mt6575_wdt.h/c, revision 7fc283d1e0b0.
 * Do not use the 32-bit mode key or reset bits of later MTK watchdogs.
 * No automatic activation, reset controller, or reboot command. */
#include <linux/module.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/watchdog.h>
#include <linux/spinlock.h>
#define MODE 0x00
#define LENGTH 0x04
#define RESTART 0x08
#define STATUS 0x0c
#define MODE_KEY 0x2200
#define LENGTH_KEY 0x08
#define RESTART_KEY 0x1971
struct pd10_wdt {void __iomem *base;spinlock_t lock;struct watchdog_device wdd;};
static int pd10_ping(struct watchdog_device *wdd)
{
 struct pd10_wdt *w=watchdog_get_drvdata(wdd);unsigned long flags;
 spin_lock_irqsave(&w->lock,flags);writew(RESTART_KEY,w->base+RESTART);readw(w->base+MODE);spin_unlock_irqrestore(&w->lock,flags);return 0;
}
static int pd10_timeout(struct watchdog_device *wdd,unsigned int sec)
{
 struct pd10_wdt *w=watchdog_get_drvdata(wdd);unsigned long flags;
 if(sec<1||sec>31)return -EINVAL;
 spin_lock_irqsave(&w->lock,flags);writew((sec<<11)|LENGTH_KEY,w->base+LENGTH);writew(RESTART_KEY,w->base+RESTART);readw(w->base+MODE);spin_unlock_irqrestore(&w->lock,flags);
 wdd->timeout=sec;return 0;
}
static int pd10_mode(struct watchdog_device *wdd,bool on)
{
 struct pd10_wdt *w=watchdog_get_drvdata(wdd);unsigned long flags;u16 v;
 spin_lock_irqsave(&w->lock,flags);v=readw(w->base+MODE)&0xff;
 /* Stock reset mode: disable IRQ/external reset, preserve unrelated bits. */
 if(on){v&=~(BIT(1)|BIT(2)|BIT(3));v|=BIT(0)|BIT(4);writew((wdd->timeout<<11)|LENGTH_KEY,w->base+LENGTH);writew(RESTART_KEY,w->base+RESTART);}
 else v&=~BIT(0);
 writew(MODE_KEY|v,w->base+MODE);v=readw(w->base+MODE);spin_unlock_irqrestore(&w->lock,flags);
 return !!(v&BIT(0))==on?0:-EIO;
}
static int pd10_start(struct watchdog_device *wdd){return pd10_mode(wdd,true);}
static int pd10_stop(struct watchdog_device *wdd){return pd10_mode(wdd,false);}
static const struct watchdog_info info={.identity="MT6575 PD10 watchdog",.options=WDIOF_SETTIMEOUT|WDIOF_KEEPALIVEPING|WDIOF_MAGICCLOSE|WDIOF_CARDRESET};
static const struct watchdog_ops ops={.owner=THIS_MODULE,.start=pd10_start,.stop=pd10_stop,.ping=pd10_ping,.set_timeout=pd10_timeout};
static int pd10_probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev;struct pd10_wdt *w;u16 mode,len;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 w=devm_kzalloc(d,sizeof(*w),GFP_KERNEL);if(!w)return -ENOMEM;
 w->base=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(w->base))return PTR_ERR(w->base);
 spin_lock_init(&w->lock);mode=readw(w->base+MODE);len=readw(w->base+LENGTH);
 if(mode==0xffff||len==0xffff)return -ENODEV;
 w->wdd.info=&info;w->wdd.ops=&ops;w->wdd.parent=d;w->wdd.min_timeout=1;w->wdd.max_timeout=31;w->wdd.timeout=30;
 if(readw(w->base+STATUS)&BIT(15))w->wdd.bootstatus=WDIOF_CARDRESET;
 watchdog_set_drvdata(&w->wdd,w);watchdog_set_nowayout(&w->wdd,false);watchdog_stop_on_reboot(&w->wdd);watchdog_stop_on_unregister(&w->wdd);
 if(mode&BIT(0)){
  /* If boot firmware left WDT running, preserve it and let the core keep
   * it alive. Do not silently arm a stopped watchdog. */
  w->wdd.timeout=clamp_t(unsigned int,len>>11,1,31);set_bit(WDOG_HW_RUNNING,&w->wdd.status);pd10_ping(&w->wdd);
 }
 return devm_watchdog_register_device(d,&w->wdd);
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-wdt"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=pd10_probe,.driver={.name="pd10-mt6575-wdt",.of_match_table=ids}};
module_platform_driver(drv);MODULE_LICENSE("GPL");
