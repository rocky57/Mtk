// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 four LARB M4U blocks, private experimental API (not iommu_ops).
 * All DMA engines must be stopped before changing mappings or port state.
 * Does not bind to Linux DMA API or enable any translation on probe. */
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "pd10-m4u-table.h"
#include "pd10-m4u-v29.h"
#define PT_BASE 0x800
#define MMUEN 0x200
#define MMUEN1 0x204
#define INV 0x804
#define MAIN_TAG 0x900
#define PRE_TAG 0x980
#define TAG_VALID BIT(10)
#define INT_CTL 0xa20
#define FAULT_ST 0xa24
#define FAULT_VA 0xa28
#define FAULT_PA 0xa2c
struct m4u;
struct larb { struct m4u *m; void __iomem *base; u32 *pt; dma_addr_t dma; u32 active,old_pt,mapped_pages; int irq; bool programmed, irq_registered; };
struct m4u { struct device *dev; void __iomem *common; struct mutex lock; struct larb l[4]; u32 flags; struct clk_bulk_data *clks; int nclk; bool allow_translation; };
static const unsigned int ports[]={14,13,6,3};
static bool no_tags(struct larb *l)
{
 int i; for(i=0;i<32;i++) if((readl(l->base+MAIN_TAG+4*i)|readl(l->base+PRE_TAG+4*i))&TAG_VALID) return false;
 return true;
}
static int flush(struct m4u *m)
{
 int i; bool ok;
 dma_wmb(); writel(2,m->common+INV); readl(m->common+INV);
 /* The old header has no completion bit; tag readback is a conservative
  * bring-up check, NOT proof of safe general live DMA invalidation. */
 for(i=0;i<4;i++) {
  int ret=read_poll_timeout(no_tags,ok,ok,10,20000,false,&m->l[i]);
  if(ret) return ret;
 }
 return 0;
}
static bool busy(struct m4u *m)
{ int i; for(i=0;i<4;i++) if(m->l[i].active) return true; return false; }
/* Kernel-only, callers must own & stop engines and retain backing DMA memory. */
int pd10_m4u_map(struct device *dev,unsigned int larb,u64 va,dma_addr_t pa,size_t len)
{
 struct m4u *m=dev_get_drvdata(dev); int ret;
 if(!m||larb>=4) return -EINVAL;
 mutex_lock(&m->lock);
 ret=busy(m)?-EBUSY:pd10_map_table(m->l[larb].pt,va,pa,len,m->flags);
 if(!ret) m->l[larb].mapped_pages+=len/M4U_PAGE;
 mutex_unlock(&m->lock); return ret;
}
EXPORT_SYMBOL_GPL(pd10_m4u_map);
int pd10_m4u_unmap(struct device *dev,unsigned int larb,u64 va,size_t len)
{
 struct m4u *m=dev_get_drvdata(dev); int ret;
 if(!m||larb>=4) return -EINVAL;
 mutex_lock(&m->lock);
 ret=busy(m)?-EBUSY:pd10_unmap_table(m->l[larb].pt,va,len);
 if(!ret) m->l[larb].mapped_pages-=len/M4U_PAGE;
 mutex_unlock(&m->lock); return ret;
}
EXPORT_SYMBOL_GPL(pd10_m4u_unmap);
int pd10_m4u_port(struct device *dev,unsigned int larb,unsigned int port,bool on)
{
 struct m4u *m=dev_get_drvdata(dev); struct larb *l; int ret=0; u32 v;
 if(!m||larb>=4||port>=ports[larb]) return -EINVAL;
 mutex_lock(&m->lock); l=&m->l[larb];
 if(on) {
  if(l->active&BIT(port)) goto out;
  if(!m->allow_translation||!l->mapped_pages) { ret=-EPERM; goto out; }
  if(busy(m)) { ret=-EBUSY; goto out; }
  ret=flush(m); if(ret) goto out;
  l->active|=BIT(port);
 } else { if(!(l->active&BIT(port))) goto out; l->active&=~BIT(port); }
 v=readl(l->base+MMUEN); writel((v&~BIT(port))|(l->active&BIT(port)),l->base+MMUEN);
 readl(l->base+MMUEN);
 if(!on) ret=flush(m);
out: mutex_unlock(&m->lock); return ret;
}
EXPORT_SYMBOL_GPL(pd10_m4u_port);
static irqreturn_t fault(int irq,void *arg)
{
 struct larb *l=arg; u32 st=readl(l->base+FAULT_ST);
 if(!st) return IRQ_NONE;
 dev_err_ratelimited(l->m->dev,"M4U fault %x VA %08x PA %08x\n",st,readl(l->base+FAULT_VA),readl(l->base+FAULT_PA));
 writel(readl(l->base+INT_CTL)|BIT(12),l->base+INT_CTL); return IRQ_HANDLED;
}
static int probe(struct platform_device *pdev)
{
 struct device *dev=&pdev->dev; struct m4u *m; int i,ret;
 m=devm_kzalloc(dev,sizeof(*m),GFP_KERNEL); if(!m) return -ENOMEM;
 m->dev=dev; mutex_init(&m->lock);
 m->allow_translation=of_property_read_bool(dev->of_node,"yecon,translation-experiment");
 /* Explicit descriptor confirmation and opt-in are required. */
 if(of_property_read_u32(dev->of_node,"mediatek,pte-flags",&m->flags)||(m->flags&~0xfffU)||(m->flags&3)!=2) return -EINVAL;
 ret=dma_set_mask_and_coherent(dev,DMA_BIT_MASK(32)); if(ret) return ret;
 m->common=devm_platform_ioremap_resource(pdev,0); if(IS_ERR(m->common)) return PTR_ERR(m->common);
 m->nclk=devm_clk_bulk_get_all(dev,&m->clks); if(m->nclk<=0) return m->nclk?:-EINVAL;
 ret=clk_bulk_prepare_enable(m->nclk,m->clks); if(ret) return ret;
 for(i=0;i<4;i++) {
  struct larb *l=&m->l[i]; int irq;
  l->m=m; l->base=devm_platform_ioremap_resource(pdev,i+1);
  if(IS_ERR(l->base)) { ret=PTR_ERR(l->base); goto fail; }
  if(readl(l->base+MMUEN)||readl(l->base+MMUEN1)) { ret=-EBUSY; goto fail; }
  l->pt=dmam_alloc_coherent(dev,M4U_ENTRIES*sizeof(u32),&l->dma,GFP_KERNEL);
  if(!l->pt) { ret=-ENOMEM; goto fail; }
  if(l->dma&4095) { ret=-EINVAL; goto fail; }
  memset(l->pt,0,M4U_ENTRIES*sizeof(u32));
  irq=platform_get_irq_optional(pdev,i);
  if(irq<0 && irq!=-ENXIO) { ret=irq; goto fail; }
  if(irq>=0) { ret=devm_request_irq(dev,irq,fault,IRQF_SHARED,"pd10-m4u",l); if(ret) goto fail; l->irq=irq; l->irq_registered=true; }
 }
 for(i=0;i<4;i++) { struct larb *l=&m->l[i]; l->old_pt=readl(l->base+PT_BASE); writel(lower_32_bits(l->dma),l->base+PT_BASE); l->programmed=true; }
 ret=flush(m); if(ret) goto fail;
 platform_set_drvdata(pdev,m); dev_info(dev,"four page tables installed, all translation ports OFF\n"); return 0;
fail:
 for(i=0;i<4;i++) if(m->l[i].programmed) writel(m->l[i].old_pt,m->l[i].base+PT_BASE);
 /* IRQ actions are devres-managed; disable clocks only after freeing them. */
 for(i=0;i<4;i++) if(m->l[i].irq_registered) devm_free_irq(dev,m->l[i].irq,&m->l[i]);
 clk_bulk_disable_unprepare(m->nclk,m->clks); return ret;
}
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-m4u-v29"},{} };
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-m4u-v29",.of_match_table=ids,.suppress_bind_attrs=true}};
builtin_platform_driver(drv);
MODULE_LICENSE("GPL");
