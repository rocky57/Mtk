// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 peripheral PIO glue. Uses the upstream 5.19 MUSB core and
 * PD10-v28 generic PHY, not newer MTK toggle register assumptions. */
#include <linux/bitops.h>
#include <linux/clk.h>
#include <linux/of_device.h>
#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/usb/usb_phy_generic.h>
#include "musb_core.h"
#define L1_STATUS 0xa0
#define L1_MASK 0xa4
#define L1_PIO 7
struct pd10_usb { struct clk *clk; struct phy *phy; struct platform_device *child,*nop; struct usb_phy *xceiv; };
static u8 clear8(void __iomem *a,unsigned int o) { u8 v=musb_readb(a,o); musb_writeb(a,o,v); return v; }
static u16 clear16(void __iomem *a,unsigned int o) { u16 v=musb_readw(a,o); musb_writew(a,o,v); return v; }
static irqreturn_t pd10_irq(int irq,void *arg)
{
 struct musb *musb=arg; unsigned long flags; irqreturn_t ret=IRQ_NONE;
 if(!(musb_readl(musb->mregs,L1_STATUS)&musb_readl(musb->mregs,L1_MASK)&L1_PIO)) return IRQ_NONE;
 spin_lock_irqsave(&musb->lock,flags);
 musb->int_usb=clear8(musb->mregs,MUSB_INTRUSB);
 musb->int_tx=clear16(musb->mregs,MUSB_INTRTX);
 musb->int_rx=clear16(musb->mregs,MUSB_INTRRX);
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
static const struct musb_platform_ops ops={.init=init,.exit=exit_glue,.clearb=clear8,.clearw=clear16,.set_mode=set_mode,.busctl_offset=busctl};
/* Stock ep 1..8 recovered. Use SINGLE buffering for initial 8 KiB PIO
 * operation, not stock double-buffering (larger FIFO RAM assumption). */
#define EP(n,tx) { .hw_ep_num=n,.style=FIFO_TX,.maxpacket=tx },{ .hw_ep_num=n,.style=FIFO_RX,.maxpacket=512 }
static struct musb_fifo_cfg fifo[]={ EP(1,512),EP(2,512),EP(3,512),EP(4,512),EP(5,64),EP(6,64),EP(7,512),EP(8,512) };
static const struct musb_hdrc_config cfg={.fifo_cfg=fifo,.fifo_cfg_size=ARRAY_SIZE(fifo),.dyn_fifo=true,.multipoint=true,.num_eps=9,.ram_bits=11};
static void pd10_clk_off(void *v) { clk_disable_unprepare(v); }
static int probe(struct platform_device *p)
{
 struct device *dev=&p->dev; struct pd10_usb *u;
 struct musb_hdrc_platform_data pdata={.mode=USB_DR_MODE_PERIPHERAL,.config=&cfg,.platform_ops=&ops};
 struct platform_device_info info={.name="musb-hdrc",.id=PLATFORM_DEVID_AUTO,.parent=dev,.data=&pdata,.size_data=sizeof(pdata),.dma_mask=DMA_BIT_MASK(32)};
 struct resource res[2]; struct resource *mem=platform_get_resource(p,IORESOURCE_MEM,0); int irq,ret;
 if(!mem) return -EINVAL;
 irq=platform_get_irq(p,0); if(irq<0) return irq;
 res[0]=*mem; res[1]=(struct resource){.name="mc",.start=irq,.end=irq,.flags=IORESOURCE_IRQ};
 info.res=res; info.num_res=ARRAY_SIZE(res);
 info.fwnode=of_fwnode_handle(dev->of_node); info.of_node_reused=true;
 u=devm_kzalloc(dev,sizeof(*u),GFP_KERNEL); if(!u) return -ENOMEM;
 u->phy=devm_of_phy_get_by_index(dev,dev->of_node,0); if(IS_ERR(u->phy)) return PTR_ERR(u->phy);
 u->clk=devm_clk_get(dev,"main"); if(IS_ERR(u->clk)) return PTR_ERR(u->clk);
 ret=clk_prepare_enable(u->clk); if(ret) return ret;
 ret=devm_add_action_or_reset(dev,pd10_clk_off,u->clk); if(ret) return ret;
 u->nop=usb_phy_generic_register(); if(IS_ERR(u->nop)) return PTR_ERR(u->nop);
 u->xceiv=usb_get_phy(USB_PHY_TYPE_USB2); if(IS_ERR(u->xceiv)) { ret=PTR_ERR(u->xceiv); goto fail_phy; }
 platform_set_drvdata(p,u); u->child=platform_device_register_full(&info);
 if(IS_ERR(u->child)) { ret=PTR_ERR(u->child); usb_put_phy(u->xceiv); goto fail_phy; }
 return 0;
fail_phy: usb_phy_generic_unregister(u->nop); return ret;
}
static int remove_glue(struct platform_device *p)
{ struct pd10_usb *u=platform_get_drvdata(p); platform_device_unregister(u->child); usb_put_phy(u->xceiv); usb_phy_generic_unregister(u->nop); return 0; }
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-musb-v29"},{} };
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.remove=remove_glue,.driver={.name="pd10-musb-v29",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
