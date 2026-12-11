// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 AP external interrupt controller, verified PD10 touch line 6.
 * Register layout: vendor mach/eint.h and mt6575_eint.c. */
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#define STA 0x00
#define ACK 0x08
#define MASK 0x18
#define MASK_SET 0x20
#define MASK_CLR 0x28
#define SENS_SET 0x38
#define SENS_CLR 0x40
#define D0EN 0x60
#define CON(n) (0x80+4*(n))
struct pd10_eint { void __iomem *base; struct irq_domain *domain; raw_spinlock_t lock; u32 allowed; };
static void emask(struct irq_data *d) { struct pd10_eint *e=irq_data_get_irq_chip_data(d); writel(BIT(d->hwirq),e->base+MASK_SET); }
static void eunmask(struct irq_data *d) { struct pd10_eint *e=irq_data_get_irq_chip_data(d); writel(BIT(d->hwirq),e->base+MASK_CLR); }
static void eack(struct irq_data *d) { struct pd10_eint *e=irq_data_get_irq_chip_data(d); writel(BIT(d->hwirq),e->base+ACK); }
static int etype(struct irq_data *d,unsigned int type)
{
 struct pd10_eint *e=irq_data_get_irq_chip_data(d); unsigned long flags; u32 v; bool edge,positive;
 switch(type&IRQ_TYPE_SENSE_MASK) {
 case IRQ_TYPE_EDGE_RISING: edge=true;positive=true;break;
 case IRQ_TYPE_EDGE_FALLING: edge=true;positive=false;break;
 case IRQ_TYPE_LEVEL_HIGH: edge=false;positive=true;break;
 case IRQ_TYPE_LEVEL_LOW: edge=false;positive=false;break;
 default:return -EINVAL;
 }
 raw_spin_lock_irqsave(&e->lock,flags);
 v=readl(e->base+CON(d->hwirq)); v&=~(BIT(11)|BIT(15)); if(positive)v|=BIT(11);
 writel(v,e->base+CON(d->hwirq)); writel(BIT(d->hwirq),e->base+(edge?SENS_CLR:SENS_SET));
 writel(BIT(d->hwirq),e->base+ACK);
 raw_spin_unlock_irqrestore(&e->lock,flags);
 irq_set_handler_locked(d,edge?handle_edge_irq:handle_level_irq);
 return 0;
}
static struct irq_chip ec={.name="mt6575-eint",.irq_mask=emask,.irq_unmask=eunmask,.irq_ack=eack,.irq_set_type=etype,.flags=IRQCHIP_SET_TYPE_MASKED};
static int emap(struct irq_domain *dom,unsigned int virq,irq_hw_number_t hwirq)
{
 struct pd10_eint *e=dom->host_data;
 if(hwirq>=32||!(e->allowed&BIT(hwirq)))return -EINVAL;
 irq_set_chip_data(virq,e);irq_set_chip_and_handler(virq,&ec,handle_level_irq);irq_set_noprobe(virq);return 0;
}
static const struct irq_domain_ops eops={.map=emap,.xlate=irq_domain_xlate_twocell};
static irqreturn_t eparent(int irq,void *arg)
{
 struct pd10_eint *e=arg; u32 pending=readl(e->base+STA)&~readl(e->base+MASK)&e->allowed; u32 bits=pending;
 while(bits) { unsigned int n=__ffs(bits);bits&=~BIT(n); if(generic_handle_domain_irq(e->domain,n)) {writel(BIT(n),e->base+MASK_SET);writel(BIT(n),e->base+ACK);} }
 return pending?IRQ_HANDLED:IRQ_NONE;
}
static void drop_domain(void *p){irq_domain_remove(p);}
static int eprobe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev;struct pd10_eint *e;int irq,ret;u32 ap;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 e=devm_kzalloc(d,sizeof(*e),GFP_KERNEL);if(!e)return -ENOMEM;
 e->base=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(e->base))return PTR_ERR(e->base);
 irq=platform_get_irq(pdev,0);if(irq<0)return irq;
 ret=of_property_read_u32(d->of_node,"yecon,ap-lines",&e->allowed);if(ret||e->allowed!=BIT(6))return -EINVAL;
 raw_spin_lock_init(&e->lock);
 /* Mask inherited AP interrupt lines before installing the parent. Do not change modem domains. */
 ap=readl(e->base+D0EN);writel(ap|e->allowed,e->base+MASK_SET);writel(ap|e->allowed,e->base+D0EN);writel(e->allowed,e->base+ACK);
 e->domain=irq_domain_add_linear(d->of_node,32,&eops,e);if(!e->domain)return -ENOMEM;
 ret=devm_add_action_or_reset(d,drop_domain,e->domain);if(ret)return ret;
 ret=devm_request_irq(d,irq,eparent,0,dev_name(d),e);if(ret)return ret;
 dev_info(d,"EINT 32 channels, PD10 AP touch line 6 enabled for mapping, parent IRQ %d\n",irq);return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-eint"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=eprobe,.driver={.name="pd10-eint",.of_match_table=ids}};
module_platform_driver(drv);MODULE_LICENSE("GPL");
