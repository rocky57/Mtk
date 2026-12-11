// SPDX-License-Identifier: GPL-2.0-only
/* SGX531 platform bring-up: verify clocked GPU ID/revision. NOT a DRM
 * render device, no firmware submission, no fake accelerator. */
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
static int probe(struct platform_device *p)
{
 struct device *dev=&p->dev; void __iomem *r; u32 id,rev; int ret;
 struct clk_bulk_data clks[]={ {.id="g3d"},{.id="mfg"},{.id="mfg-half"},{.id="gdc-share"},{.id="gdc-half"} };
 r=devm_platform_ioremap_resource(p,0); if(IS_ERR(r)) return PTR_ERR(r);
 ret=devm_clk_bulk_get(dev,ARRAY_SIZE(clks),clks); if(ret) return ret;
 ret=clk_bulk_prepare_enable(ARRAY_SIZE(clks),clks); if(ret) return ret;
 id=readl(r+0x20); rev=readl(r+0x24);
 clk_bulk_disable_unprepare(ARRAY_SIZE(clks),clks);
 dev_info(dev,"SGX raw core ID=%08x rev=%08x (no rendering driver)\n",id,rev);
 if(!id||id==~0U||rev==~0U) return -ENODEV;
 /* Release resource and clocks to allow a real GPU driver later. */
 return -ENODEV;
}
static const struct of_device_id ids[]={ {.compatible="yecon,pd10-sgx-identify-v29"},{} };
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-sgx-v29",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
