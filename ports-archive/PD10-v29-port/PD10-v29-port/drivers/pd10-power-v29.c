// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 SC sequencing, from stock PD10 enable_subsys/disable_subsys.
 * All multimedia consumers must implement context save/restore before
 * dynamic switching is allowed. No direct writes to their registers here. */
#include <linux/bitops.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/interrupt.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/regmap.h>
#define SC_STATUS 0x520
#define SC_MM1 0x210
#define SC_MM2 0x214
/* Stock polarity function uses f0009050 + 4*(SPI/32). */
#define POL_OFF 0x58
#define POL_MM1 (BIT(11)|BIT(13)|BIT(15))
struct pd10_ctl;
struct pd10_pd { struct generic_pm_domain genpd; struct pd10_ctl *ctl;
 u32 id, offset; bool masked; };
struct pd10_ctl { void __iomem *base; struct device *dev; struct mutex lock;
 struct regmap *pol; struct pd10_pd pd[2]; struct generic_pm_domain *domains[2];
 struct genpd_onecell_data onecell; int irq[3]; bool e1, dynamic; };
static void upd(void __iomem *r, u32 clear, u32 set)
{ writel((readl(r)&~clear)|set,r); }
static int power_on_locked(struct pd10_pd *p, bool force)
{
 struct pd10_ctl *c=p->ctl; void __iomem *r=c->base+p->offset; u32 s; int ret,i;
 if (force || !(readl(c->base+SC_STATUS)&BIT(p->id))) {
  upd(r,0,BIT(7)); upd(r,BIT(3)|BIT(2),BIT(2)); upd(r,BIT(4),0);
  upd(r,BIT(1),0); upd(r,0,BIT(0));
  ret=readl_poll_timeout(c->base+SC_STATUS,s,s&BIT(p->id),10,20000);
  if(ret) return ret;
 }
 if(c->e1 && p->id==4) {
  ret=regmap_update_bits(c->pol,POL_OFF,POL_MM1,0);
  if(ret) return ret;
  if(p->masked) { for(i=0;i<3;i++) enable_irq(c->irq[i]); p->masked=false; }
 }
 return 0;
}
static int pd_on(struct generic_pm_domain *g)
{
 struct pd10_pd *p=container_of(g,struct pd10_pd,genpd); int ret;
 mutex_lock(&p->ctl->lock); ret=power_on_locked(p,false); mutex_unlock(&p->ctl->lock); return ret;
}
static int pd_off(struct generic_pm_domain *g)
{
 struct pd10_pd *p=container_of(g,struct pd10_pd,genpd); struct pd10_ctl *c=p->ctl;
 void __iomem *r=c->base+p->offset; u32 s; int ret=0,i;
 if(!c->dynamic) return -EBUSY;
 mutex_lock(&c->lock);
 if(!(readl(c->base+SC_STATUS)&BIT(p->id))) goto out;
 if(c->e1 && p->id==4) {
  for(i=0;i<3;i++) disable_irq_nosync(c->irq[i]);
  p->masked=true;
  ret=regmap_update_bits(c->pol,POL_OFF,POL_MM1,POL_MM1);
  if(ret) goto rollback;
 }
 upd(r,0,BIT(7)); upd(r,0,BIT(1));
 upd(r,BIT(4)|BIT(3)|BIT(0),BIT(4)|BIT(3)); upd(r,BIT(2),0);
 ret=readl_poll_timeout(c->base+SC_STATUS,s,!(s&BIT(p->id)),10,20000);
 if(!ret) goto out;
rollback:
 if(power_on_locked(p,true)) dev_err(c->dev,"%s rollback failed; IRQs may remain masked\n",g->name);
out:
 mutex_unlock(&c->lock); return ret;
}
static int pd_probe(struct platform_device *pdev)
{
 struct device *dev=&pdev->dev; struct pd10_ctl *c; u32 eco; int i,ret;
 c=devm_kzalloc(dev,sizeof(*c),GFP_KERNEL); if(!c) return -ENOMEM;
 c->base=devm_platform_ioremap_resource(pdev,0); if(IS_ERR(c->base)) return PTR_ERR(c->base);
 if(of_property_read_u32(dev->of_node,"mediatek,eco-version",&eco)||(eco!=0xca00&&eco!=0xcb00)) return -EINVAL;
 c->dev=dev; c->e1=eco==0xca00; mutex_init(&c->lock);
 c->dynamic=of_property_read_bool(dev->of_node,"yecon,all-clients-context-managed");
 if(c->e1) {
  c->pol=syscon_regmap_lookup_by_phandle(dev->of_node,"mediatek,irq-polarity");
  if(IS_ERR(c->pol)) return PTR_ERR(c->pol);
  if(c->dynamic) for(i=0;i<3;i++) { ret=platform_get_irq(pdev,i); if(ret<0) return ret; c->irq[i]=ret; }
 }
 for(i=0;i<2;i++) {
  struct pd10_pd *p=&c->pd[i]; p->ctl=c; p->id=i+4; p->offset=i?SC_MM2:SC_MM1;
  p->genpd.name=i?"pd10-mm2-v29":"pd10-mm1-v29";
  p->genpd.flags=c->dynamic?0:GENPD_FLAG_ALWAYS_ON;
  p->genpd.power_on=pd_on; p->genpd.power_off=pd_off;
  ret=pd_on(&p->genpd); if(ret) goto fail;
  ret=pm_genpd_init(&p->genpd,NULL,false); if(ret) goto fail;
  c->domains[i]=&p->genpd;
 }
 c->onecell.domains=c->domains; c->onecell.num_domains=2;
 ret=of_genpd_add_provider_onecell(dev->of_node,&c->onecell); if(!ret) return 0;
fail: while(i--) pm_genpd_remove(c->domains[i]); return ret;
}
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-mm-power-v29"},{} };
static struct platform_driver pd10_power_driver={.probe=pd_probe,.driver={.name="pd10-power-v29",.of_match_table=ids,.suppress_bind_attrs=true}};
builtin_platform_driver(pd10_power_driver);
MODULE_LICENSE("GPL");
