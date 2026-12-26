// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 peripheral PIO glue. Uses the upstream 5.19 MUSB core and
 * PD10-v28 generic PHY, not newer MTK toggle register assumptions. */
#include <linux/bitops.h>
#include <linux/clk.h>
#include <linux/of_device.h>
#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/pm_runtime.h>
#include <linux/workqueue.h>
#include <linux/usb/gadget.h>
#include <linux/jiffies.h>
#include <linux/atomic.h>
#include <linux/platform_device.h>
#include <linux/usb/usb_phy_generic.h>
#include "musb_core.h"
#define L1_STATUS 0xa0
#define L1_MASK 0xa4
#define L1_PIO 7
/* PD10 USB link policy, pure logic. VBUS must be read from MUSB, not inferred from charger presence. */
struct pd10_link_policy { int last, sample, count, ticks, retried, pending, resets; };
enum pd10_link_action { PD10_NONE, PD10_ATTACH, PD10_DETACH, PD10_RETRY_OFF, PD10_RETRY_ON };
static void pd10_link_reset(struct pd10_link_policy *p)
{
 *p=(struct pd10_link_policy){.last=-1,.sample=-1};
}
static enum pd10_link_action pd10_link_step(struct pd10_link_policy *p,int valid,int early,int resets)
{
 if(valid!=p->sample){p->sample=valid;p->count=1;return PD10_NONE;}
 if(p->count<2)p->count++;
 if(p->last!=valid){p->last=valid;p->ticks=0;p->retried=0;p->pending=0;p->resets=resets;return valid?PD10_ATTACH:PD10_DETACH;}
 if(!valid){p->pending=0;return PD10_NONE;}
 if(p->pending){p->pending=0;return PD10_RETRY_ON;}
 if(!early||resets!=p->resets){p->retried=1;return PD10_NONE;}
 if(!p->retried&&++p->ticks>=10){p->retried=1;p->pending=1;return PD10_RETRY_OFF;}
 return PD10_NONE;
}
struct pd10_usb {
 struct clk *clk; struct phy *phy; struct platform_device *child,*nop; struct usb_phy *xceiv;
 struct delayed_work link_work; struct pd10_link_policy policy;
 atomic_t irq_count,reset_count,connect_count,disconnect_count;
 spinlock_t diag_lock;
 int ready, vbus, peripheral, pullup, state, bound;
 atomic_t retries; bool stopping;
 u8 devctl,power,faddr; u32 l1mask,l1status;
};
/* Cached diagnostic state. No MMIO or PMIC transactions in sysfs reads. */
static ssize_t usb_link_show(struct device *d,struct device_attribute *a,char *buf)
{
 struct pd10_usb *u=dev_get_drvdata(d);unsigned long flags;ssize_t n;
 spin_lock_irqsave(&u->diag_lock,flags);
 n=sysfs_emit(buf,"READY=%d VBUS=%d DEVICE=%d PULLUP=%d STATE=%d BOUND=%d IRQ=%d RESET=%d CONNECT=%d DISCONNECT=%d RETRY=%d DEVCTL=%02x POWER=%02x FADDR=%02x L1MASK=%08x L1STATUS=%08x\n",u->ready,u->vbus,u->peripheral,u->pullup,u->state,u->bound,atomic_read(&u->irq_count),atomic_read(&u->reset_count),atomic_read(&u->connect_count),atomic_read(&u->disconnect_count),atomic_read(&u->retries),u->devctl,u->power,u->faddr,u->l1mask,u->l1status);
 spin_unlock_irqrestore(&u->diag_lock,flags);return n;
}
static DEVICE_ATTR_RO(usb_link);
/* This platform holds the real clock/PHY while the child is registered.
 * PM reference and child device lock protect MMIO from runtime suspend/remove.
 * The built-in CDC gadget is the sole consumer; no host VBUS drive or fake VBUS.
 * Invoke the UDC API outside musb->lock (pullup takes that lock itself). */
static void pd10_link_work(struct work_struct *work)
{
 struct pd10_usb *u=container_of(to_delayed_work(work),struct pd10_usb,link_work);
 struct device *dev=&u->child->dev;struct musb *musb;unsigned long flags;
 int vbus,peripheral,bound,state,reset,ret;u8 devctl,power,faddr;u32 mask,status;
 enum pd10_link_action action=PD10_NONE;
 device_lock(dev);musb=dev_get_drvdata(dev);
 if(!dev->driver||!musb)goto unavailable;
 ret=pm_runtime_resume_and_get(dev);if(ret<0)goto unavailable;
 spin_lock_irqsave(&musb->lock,flags);
 devctl=musb_readb(musb->mregs,MUSB_DEVCTL);power=musb_readb(musb->mregs,MUSB_POWER);
 faddr=musb_readb(musb->mregs,MUSB_FADDR);mask=musb_readl(musb->mregs,L1_MASK);status=musb_readl(musb->mregs,L1_STATUS);
 vbus=(devctl&MUSB_DEVCTL_VBUS)>>MUSB_DEVCTL_VBUS_SHIFT;peripheral=!!(devctl&MUSB_DEVCTL_BDEVICE)&&!(devctl&MUSB_DEVCTL_HM);
 bound=!!musb->gadget_driver&&!!musb->g.udc;state=musb->g.state;reset=atomic_read(&u->reset_count);
 spin_unlock_irqrestore(&musb->lock,flags);
 if(bound){
  bool vbus_ok=peripheral&&(vbus==3||(vbus==2&&state>=USB_STATE_ATTACHED));
  action=pd10_link_step(&u->policy,vbus_ok,state<USB_STATE_DEFAULT,reset);
  switch(action){
  case PD10_ATTACH:usb_udc_vbus_handler(&musb->g,true);break;
  case PD10_DETACH:usb_udc_vbus_handler(&musb->g,false);break;
  case PD10_RETRY_OFF:usb_gadget_disconnect(&musb->g);atomic_inc(&u->retries);break;
  case PD10_RETRY_ON:usb_udc_vbus_handler(&musb->g,true);break;
  default:break;
  }
  if(action!=PD10_NONE)dev_info(dev,"PD10 USB link action=%d VBUS=%d device=%d state=%d resets=%d\n",action,vbus,peripheral,state,reset);
 }else pd10_link_reset(&u->policy);
 spin_lock_irqsave(&u->diag_lock,flags);
 u->ready=1;u->vbus=vbus;u->peripheral=peripheral;u->pullup=!!(power&MUSB_POWER_SOFTCONN);u->state=state;u->bound=bound;u->devctl=devctl;u->power=power;u->faddr=faddr;u->l1mask=mask;u->l1status=status;
 spin_unlock_irqrestore(&u->diag_lock,flags);
 pm_runtime_mark_last_busy(dev);pm_runtime_put_autosuspend(dev);goto unlock;
 unavailable:pd10_link_reset(&u->policy);
 spin_lock_irqsave(&u->diag_lock,flags);u->ready=0;u->bound=0;spin_unlock_irqrestore(&u->diag_lock,flags);
 unlock:device_unlock(dev);if(!READ_ONCE(u->stopping))schedule_delayed_work(&u->link_work,msecs_to_jiffies(500));
}

static u8 clear8(void __iomem *a,unsigned int o) { u8 v=musb_readb(a,o); musb_writeb(a,o,v); return v; }
static u16 clear16(void __iomem *a,unsigned int o) { u16 v=musb_readw(a,o); musb_writew(a,o,v); return v; }
static irqreturn_t pd10_irq(int irq,void *arg)
{
 struct musb *musb=arg; struct pd10_usb *u=dev_get_drvdata(musb->controller->parent); unsigned long flags; irqreturn_t ret=IRQ_NONE;
 if(!(musb_readl(musb->mregs,L1_STATUS)&musb_readl(musb->mregs,L1_MASK)&L1_PIO)) return IRQ_NONE;
 spin_lock_irqsave(&musb->lock,flags);
 musb->int_usb=clear8(musb->mregs,MUSB_INTRUSB);
 musb->int_tx=clear16(musb->mregs,MUSB_INTRTX);
 musb->int_rx=clear16(musb->mregs,MUSB_INTRRX);
 if(musb->int_usb||musb->int_tx||musb->int_rx)atomic_inc(&u->irq_count);
 if(musb->int_usb&MUSB_INTR_RESET)atomic_inc(&u->reset_count);
 if(musb->int_usb&MUSB_INTR_CONNECT)atomic_inc(&u->connect_count);
 if(musb->int_usb&MUSB_INTR_DISCONNECT)atomic_inc(&u->disconnect_count);
 if(musb->int_usb&MUSB_INTR_RESET) { musb_ep_select(musb->mregs,0); musb_writeb(musb->mregs,MUSB_FADDR,0); }
 if(musb->int_usb||musb->int_tx||musb->int_rx) ret=musb_interrupt(musb);
 spin_unlock_irqrestore(&musb->lock,flags); return ret;
}
static int init(struct musb *m)
{
 struct pd10_usb *u=dev_get_drvdata(m->controller->parent); int ret;
 m->phy=u->phy; m->xceiv=u->xceiv; m->is_host=false; m->isr=pd10_irq;
 ret=phy_init(u->phy); if(ret) return ret;
 ret=phy_power_on(u->phy); if(ret) { phy_exit(u->phy); return ret; }
 ret=phy_set_mode(u->phy,PHY_MODE_USB_DEVICE);
 if(ret) { phy_power_off(u->phy); phy_exit(u->phy); return ret; }
 musb_writel(m->mregs,L1_MASK,0);
 /* Stock SWRST sets bits 0 and 1; keep existing PHY-owned fields. */
 musb_writew(m->mregs,0x74,musb_readw(m->mregs,0x74)|3);
 clear8(m->mregs,MUSB_INTRUSB); clear16(m->mregs,MUSB_INTRTX); clear16(m->mregs,MUSB_INTRRX);
 musb_writel(m->mregs,L1_MASK,L1_PIO);
 return 0;
}
static int exit_glue(struct musb *m)
{
 struct pd10_usb *u=dev_get_drvdata(m->controller->parent);
 musb_writel(m->mregs,L1_MASK,0); phy_power_off(u->phy); phy_exit(u->phy); return 0;
}
static int set_mode(struct musb *m,u8 mode) { return mode==MUSB_PERIPHERAL?0:-EOPNOTSUPP; }
static u32 busctl(u8 ep,u16 off) { return 0x480+off+8*ep; }
static void enable_glue(struct musb *m){musb_writel(m->mregs,L1_MASK,L1_PIO);}
static void disable_glue(struct musb *m){musb_writel(m->mregs,L1_MASK,0);}
static const struct musb_platform_ops ops={.enable=enable_glue,.disable=disable_glue,.init=init,.exit=exit_glue,.clearb=clear8,.clearw=clear16,.set_mode=set_mode,.busctl_offset=busctl};
/* Stock ep 1..8 recovered. Use SINGLE buffering for initial 8 KiB PIO
 * operation, not stock double-buffering (larger FIFO RAM assumption). */
#define EP(n,tx) { .hw_ep_num=n,.style=FIFO_TX,.maxpacket=tx },{ .hw_ep_num=n,.style=FIFO_RX,.maxpacket=512 }
static struct musb_fifo_cfg fifo[]={ EP(1,512),EP(2,512),EP(3,512),EP(4,512),EP(5,64),EP(6,64),EP(7,512),EP(8,512) };
static const struct musb_hdrc_config cfg={.fifo_cfg=fifo,.fifo_cfg_size=ARRAY_SIZE(fifo),.dyn_fifo=true,.multipoint=true,.num_eps=9,.ram_bits=11,.maximum_speed=USB_SPEED_FULL};
static const struct musb_hdrc_config cfg_high={.fifo_cfg=fifo,.fifo_cfg_size=ARRAY_SIZE(fifo),.dyn_fifo=true,.multipoint=true,.num_eps=9,.ram_bits=11,.maximum_speed=USB_SPEED_HIGH};
static void pd10_clk_off(void *v) { clk_disable_unprepare(v); }
static int probe(struct platform_device *p)
{
 struct device *dev=&p->dev; struct pd10_usb *u;
 struct musb_hdrc_platform_data pdata={.mode=USB_DR_MODE_PERIPHERAL,.config=&cfg,.platform_ops=&ops};
 struct platform_device_info info={.name="musb-hdrc",.id=PLATFORM_DEVID_AUTO,.parent=dev,.data=&pdata,.size_data=sizeof(pdata),.dma_mask=DMA_BIT_MASK(32)};
 struct resource res[2]; struct resource *mem=platform_get_resource(p,IORESOURCE_MEM,0); int irq,ret;
 const char *speed;
 if(!of_property_read_string(dev->of_node,"maximum-speed",&speed)&&!strcmp(speed,"high-speed"))pdata.config=&cfg_high;
 dev_info(dev,"PD10 MUSB DT speed policy: %s\n",pdata.config==&cfg_high?"high-speed":"full-speed");
 if(!mem) return -EINVAL;
 irq=platform_get_irq(p,0); if(irq<0) return irq;
 res[0]=*mem; res[1]=(struct resource){.name="mc",.start=irq,.end=irq,.flags=IORESOURCE_IRQ};
 info.res=res; info.num_res=ARRAY_SIZE(res);
 info.fwnode=of_fwnode_handle(dev->of_node); info.of_node_reused=true;
 u=devm_kzalloc(dev,sizeof(*u),GFP_KERNEL); if(!u) return -ENOMEM;
 spin_lock_init(&u->diag_lock);pd10_link_reset(&u->policy);
 atomic_set(&u->irq_count,0);atomic_set(&u->reset_count,0);atomic_set(&u->connect_count,0);atomic_set(&u->disconnect_count,0);atomic_set(&u->retries,0);
 INIT_DELAYED_WORK(&u->link_work,pd10_link_work);
 u->phy=devm_of_phy_get_by_index(dev,dev->of_node,0); if(IS_ERR(u->phy)) return PTR_ERR(u->phy);
 u->clk=devm_clk_get(dev,"main"); if(IS_ERR(u->clk)) return PTR_ERR(u->clk);
 ret=clk_prepare_enable(u->clk); if(ret) return ret;
 ret=devm_add_action_or_reset(dev,pd10_clk_off,u->clk); if(ret) return ret;
 u->nop=usb_phy_generic_register(); if(IS_ERR(u->nop)) return PTR_ERR(u->nop);
 u->xceiv=usb_get_phy(USB_PHY_TYPE_USB2); if(IS_ERR(u->xceiv)) { ret=PTR_ERR(u->xceiv); goto fail_phy; }
 platform_set_drvdata(p,u); u->child=platform_device_register_full(&info);
 if(IS_ERR(u->child)) { ret=PTR_ERR(u->child); usb_put_phy(u->xceiv); goto fail_phy; }
 ret=device_create_file(dev,&dev_attr_usb_link);
 if(ret){platform_device_unregister(u->child);usb_put_phy(u->xceiv);goto fail_phy;}
 schedule_delayed_work(&u->link_work,msecs_to_jiffies(500));return 0;
fail_phy: usb_phy_generic_unregister(u->nop); return ret;
}
static int remove_glue(struct platform_device *p)
{ struct pd10_usb *u=platform_get_drvdata(p); WRITE_ONCE(u->stopping,true);device_remove_file(&p->dev,&dev_attr_usb_link);cancel_delayed_work_sync(&u->link_work);platform_device_unregister(u->child); usb_put_phy(u->xceiv); usb_phy_generic_unregister(u->nop); return 0; }
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-musb-v29"},{} };
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.remove=remove_glue,.driver={.name="pd10-musb-v29",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
