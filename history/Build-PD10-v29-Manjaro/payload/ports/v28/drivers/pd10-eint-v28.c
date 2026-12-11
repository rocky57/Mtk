// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 32-line EINT controller. Register map derived from PD10 stock 3.0.13. */
#include <linux/bitops.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqchip.h>
#include <linux/irqchip/chained_irq.h>
#include <linux/irqdomain.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#define EINT_LINES 32
#define EINT_STA 0x00
#define EINT_ACK 0x08
#define EINT_MASK_SET 0x20
#define EINT_MASK_CLR 0x28
#define EINT_SENS_SET 0x38
#define EINT_SENS_CLR 0x40
#define EINT_CON(n) (0x80 + 4 * (n))
#define EINT_POL_HIGH BIT(11)

struct pd10_eint {
 void __iomem *base;
 struct irq_domain *domain;
 raw_spinlock_t lock;
 u32 enabled;
};
static void pd10_eint_mask(struct irq_data *d)
{
 struct pd10_eint *e = irq_data_get_irq_chip_data(d);
 unsigned long flags;
 u32 bit = BIT(d->hwirq);
 raw_spin_lock_irqsave(&e->lock, flags);
 writel(bit, e->base + EINT_MASK_SET);
 e->enabled &= ~bit;
 raw_spin_unlock_irqrestore(&e->lock, flags);
}
static void pd10_eint_unmask(struct irq_data *d)
{
 struct pd10_eint *e = irq_data_get_irq_chip_data(d);
 unsigned long flags;
 u32 bit = BIT(d->hwirq);
 raw_spin_lock_irqsave(&e->lock, flags);
 e->enabled |= bit;
 writel(bit, e->base + EINT_MASK_CLR);
 raw_spin_unlock_irqrestore(&e->lock, flags);
}
static void pd10_eint_ack(struct irq_data *d)
{
 struct pd10_eint *e = irq_data_get_irq_chip_data(d);
 writel(BIT(d->hwirq), e->base + EINT_ACK);
}
static int pd10_eint_type(struct irq_data *d, unsigned int type)
{
 struct pd10_eint *e = irq_data_get_irq_chip_data(d);
 unsigned long flags;
 u32 bit = BIT(d->hwirq), con;
 bool level, high, was_enabled;
 switch (type & IRQ_TYPE_SENSE_MASK) {
 case IRQ_TYPE_EDGE_RISING: level = false; high = true; break;
 case IRQ_TYPE_EDGE_FALLING: level = false; high = false; break;
 case IRQ_TYPE_LEVEL_HIGH: level = true; high = true; break;
 case IRQ_TYPE_LEVEL_LOW: level = true; high = false; break;
 default: return -EINVAL; /* no native both-edge implementation */
 }
 raw_spin_lock_irqsave(&e->lock, flags);
 was_enabled = !!(e->enabled & bit);
 writel(bit, e->base + EINT_MASK_SET);
 con = readl(e->base + EINT_CON(d->hwirq));
 if (high) con |= EINT_POL_HIGH; else con &= ~EINT_POL_HIGH;
 writel(con, e->base + EINT_CON(d->hwirq));
 writel(bit, e->base + (level ? EINT_SENS_SET : EINT_SENS_CLR));
 writel(bit, e->base + EINT_ACK);
 if (was_enabled) writel(bit, e->base + EINT_MASK_CLR);
 raw_spin_unlock_irqrestore(&e->lock, flags);
 irq_set_handler_locked(d, level ? handle_level_irq : handle_edge_irq);
 return 0;
}
static struct irq_chip pd10_eint_chip = {
 .name = "mt6575-eint-v28", .irq_mask = pd10_eint_mask,
 .irq_unmask = pd10_eint_unmask, .irq_ack = pd10_eint_ack,
 .irq_set_type = pd10_eint_type,
};
static int pd10_eint_map(struct irq_domain *domain, unsigned int virq,
                         irq_hw_number_t hwirq)
{
 if (hwirq >= EINT_LINES) return -EINVAL;
 irq_set_chip_data(virq, domain->host_data);
 irq_set_chip_and_handler(virq, &pd10_eint_chip, handle_level_irq);
 irq_set_noprobe(virq);
 return 0;
}
static const struct irq_domain_ops pd10_eint_ops = {
 .map = pd10_eint_map, .xlate = irq_domain_xlate_twocell,
};
static void pd10_eint_dispatch(struct irq_desc *desc)
{
 struct pd10_eint *e = irq_desc_get_handler_data(desc);
 struct irq_chip *chip = irq_desc_get_chip(desc);
 u32 pending;
 chained_irq_enter(chip, desc);
 pending = readl(e->base + EINT_STA) & READ_ONCE(e->enabled);
 while (pending) {
  unsigned int hwirq = __ffs(pending);
  u32 bit = BIT(hwirq);
  pending &= ~bit;
  if (generic_handle_domain_irq(e->domain, hwirq)) {
   unsigned long flags;
   raw_spin_lock_irqsave(&e->lock, flags);
   writel(bit, e->base + EINT_MASK_SET);
   e->enabled &= ~bit;
   writel(bit, e->base + EINT_ACK);
   raw_spin_unlock_irqrestore(&e->lock, flags);
  }
 }
 chained_irq_exit(chip, desc);
}
static int __init pd10_eint_init(struct device_node *np, struct device_node *parent)
{
 struct pd10_eint *e;
 unsigned int irq;
 int ret = -ENOMEM;
 e = kzalloc(sizeof(*e), GFP_KERNEL);
 if (!e) return -ENOMEM;
 e->base = of_iomap(np, 0);
 if (!e->base) goto free_e;
 irq = irq_of_parse_and_map(np, 0);
 if (!irq) { ret = -EINVAL; goto unmap; }
 raw_spin_lock_init(&e->lock);
 e->domain = irq_domain_add_linear(np, EINT_LINES, &pd10_eint_ops, e);
 if (!e->domain) goto dispose;
 writel(~0U, e->base + EINT_MASK_SET);
 writel(~0U, e->base + EINT_ACK);
 irq_set_chained_handler_and_data(irq, pd10_eint_dispatch, e);
 pr_info("PD10 EINT: 32 lines, parent irq %u\n", irq);
 return 0;
dispose:
 irq_dispose_mapping(irq);
unmap:
 iounmap(e->base);
free_e:
 kfree(e);
 return ret;
}
IRQCHIP_DECLARE(pd10_eint_v28, "yecon,pd10-eint-v28", pd10_eint_init);
