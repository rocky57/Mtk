// SPDX-License-Identifier: GPL-2.0-only
/* SGX531 platform identification only. Not a DRM render device. */
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
struct sgx_identity { u32 id,rev; };
static ssize_t core_id_show(struct device *d,struct device_attribute *a,char *buf)
{ struct sgx_identity *s=dev_get_drvdata(d);return sysfs_emit(buf,"0x%08x\n",s->id); }
static DEVICE_ATTR_RO(core_id);
static ssize_t core_revision_show(struct device *d,struct device_attribute *a,char *buf)
{ struct sgx_identity *s=dev_get_drvdata(d);return sysfs_emit(buf,"0x%08x\n",s->rev); }
static DEVICE_ATTR_RO(core_revision);
static struct attribute *sgx_attrs[]={&dev_attr_core_id.attr,&dev_attr_core_revision.attr,NULL};
static const struct attribute_group sgx_group={.attrs=sgx_attrs};
static int probe(struct platform_device *p)
{
 struct device *dev=&p->dev; void __iomem *r; int ret,i;struct sgx_identity *s;
 struct clk_bulk_data *clks;
 static const char * const names[]={"larb3-full","larb3-half","g3d","mfg","mfg-half","gdc-share","gdc-half"};
 r=devm_platform_ioremap_resource(p,0); if(IS_ERR(r)) return PTR_ERR(r);
 s=devm_kzalloc(dev,sizeof(*s),GFP_KERNEL);if(!s)return -ENOMEM;
 clks=devm_kcalloc(dev,ARRAY_SIZE(names),sizeof(*clks),GFP_KERNEL);if(!clks)return -ENOMEM;
 for(i=0;i<ARRAY_SIZE(names);i++)clks[i].id=names[i];
 ret=devm_clk_bulk_get(dev,ARRAY_SIZE(names),clks); if(ret) return ret;
 ret=clk_bulk_prepare_enable(ARRAY_SIZE(names),clks); if(ret) return ret;
 s->id=readl(r+0x20); s->rev=readl(r+0x24);
 clk_bulk_disable_unprepare(ARRAY_SIZE(names),clks);
 dev_info(dev,"SGX raw core ID=%08x rev=%08x (no rendering driver)\n",s->id,s->rev);
 if(!s->id||s->id==~0U||s->rev==~0U) return -ENODEV;
 platform_set_drvdata(p,s);
 return devm_device_add_group(dev,&sgx_group);
}
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-sgx-identify-v29"},{} };
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-sgx-v29",.of_match_table=ids,.suppress_bind_attrs=true}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
