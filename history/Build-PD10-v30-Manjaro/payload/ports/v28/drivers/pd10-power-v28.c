// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 MM1/MM2 power-on; shutdown withheld until LARB save/restore is ported. */
#include <linux/bitops.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>

#define SC_STATUS 0x520
#define SC_MM1 0x210
#define SC_MM2 0x214
struct pd10_pd_controller;
struct pd10_pd {
 struct generic_pm_domain genpd;
 struct pd10_pd_controller *ctl;
 u32 id, offset;
};
struct pd10_pd_controller {
 void __iomem *base;
 struct device *dev;
 struct mutex lock;
 struct pd10_pd pd[2];
 struct generic_pm_domain *domains[2];
 struct genpd_onecell_data onecell;
 bool e1;
 int e1_irqs[3];
};
static void sc_update(void __iomem *reg, u32 clear, u32 set)
{
 writel((readl(reg) & ~clear) | set, reg);
}
static int pd10_pd_on(struct generic_pm_domain *genpd)
{
 struct pd10_pd *pd = container_of(genpd, struct pd10_pd, genpd);
 struct pd10_pd_controller *c = pd->ctl;
 void __iomem *reg = c->base + pd->offset;
 u32 status;
 int i, ret = 0;
 mutex_lock(&c->lock);
 if (!(readl(c->base + SC_STATUS) & BIT(pd->id))) {
  /* enable_subsys from stock, masks preserved in original order */
  sc_update(reg, 0, BIT(7));
  sc_update(reg, BIT(3)|BIT(2), BIT(2));
  sc_update(reg, BIT(4), 0);
  sc_update(reg, BIT(1), 0);
  sc_update(reg, 0, BIT(0));
  ret = readl_poll_timeout(c->base + SC_STATUS, status,
                           status & BIT(pd->id), 10, 20000);
  if (ret) goto out;
 }
 if (c->e1 && pd->id == 4) {
  /* E1 stock sets polarity positive for GIC hwirqs 107,109,111.
   * Preserve edge/level; do not touch GIC enable state or active handlers. */
  for (i = 0; i < 3; i++) {
   unsigned int t = irq_get_trigger_type(c->e1_irqs[i]);
   if (t == IRQ_TYPE_EDGE_RISING || t == IRQ_TYPE_EDGE_FALLING)
    t = IRQ_TYPE_EDGE_RISING;
   else if (t == IRQ_TYPE_LEVEL_HIGH || t == IRQ_TYPE_LEVEL_LOW)
    t = IRQ_TYPE_LEVEL_HIGH;
   else { ret = -EINVAL; goto out; }
   ret = irq_set_irq_type(c->e1_irqs[i], t);
   if (ret) goto out;
  }
 }
 dev_info(c->dev, "%s on (eco E1=%d)\n", genpd->name, c->e1);
out:
 if (ret) dev_err(c->dev, "%s power/polarity error: %d\n", genpd->name, ret);
 mutex_unlock(&c->lock);
 return ret;
}
static int pd10_pd_probe(struct platform_device *pdev)
{
 struct device *dev = &pdev->dev;
 struct pd10_pd_controller *c;
 u32 eco;
 int i, ret;
 c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
 if (!c) return -ENOMEM;
 c->base = devm_platform_ioremap_resource(pdev, 0);
 if (IS_ERR(c->base)) return PTR_ERR(c->base);
 if (of_property_read_u32(dev->of_node, "mediatek,eco-version", &eco) ||
     (eco != 0xca00 && eco != 0xcb00))
  return dev_err_probe(dev, -EINVAL, "explicit verified eco-version required\n");
 c->e1 = eco == 0xca00;
 c->dev = dev;
 mutex_init(&c->lock);
 if (c->e1) for (i = 0; i < 3; i++) {
  ret = platform_get_irq(pdev, i);
  if (ret < 0) return ret;
  c->e1_irqs[i] = ret;
 }
 for (i = 0; i < 2; i++) {
  struct pd10_pd *pd = &c->pd[i];
  pd->ctl = c; pd->id = i + 4; pd->offset = i ? SC_MM2 : SC_MM1;
  pd->genpd.name = i ? "pd10-mm2" : "pd10-mm1";
  pd->genpd.flags = GENPD_FLAG_ALWAYS_ON;
  pd->genpd.power_on = pd10_pd_on;
  ret = pd10_pd_on(&pd->genpd);
  if (ret) goto unwind;
  ret = pm_genpd_init(&pd->genpd, NULL, false);
  if (ret) goto unwind;
  c->domains[i] = &pd->genpd;
 }
 c->onecell.domains = c->domains;
 c->onecell.num_domains = ARRAY_SIZE(c->domains);
 ret = of_genpd_add_provider_onecell(dev->of_node, &c->onecell);
 if (!ret) return 0;
unwind:
 while (i--) pm_genpd_remove(c->domains[i]);
 return ret;
}
static const struct of_device_id pd10_pd_of[] = {
 { .compatible = "yecon,pd10-mm-power-v28" }, { }
};
static struct platform_driver pd10_pd_driver = {
 .probe = pd10_pd_probe,
 .driver = { .name = "pd10-power-v28", .of_match_table = pd10_pd_of,
             .suppress_bind_attrs = true },
};
builtin_platform_driver(pd10_pd_driver);
MODULE_LICENSE("GPL");
