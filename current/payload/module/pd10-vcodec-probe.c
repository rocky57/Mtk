// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 Vcodec Stage-1b read-only probe (opt-in via PD10_VCODEC_PROBE=1).
 * Enables stock MM1/MM2 clocks (VBUF=64, VDEC=65, VENC=66, GDC_SHARE=162),
 * reads passive VDEC/VENC interrupt status and SMI_LARB2 MMU status registers,
 * then releases all clocks. Zero MMIO writes, zero DMA, no codec claim.
 */
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/version.h>

#define VDEC_INT_STA   0x000c /* 0xc208400c (mt6575_vcodec_kernel_driver.ko) */
#define VDEC_INT_ACK   0x0010 /* 0xc2084010 */
#define VENC_INT_STA   0x0078 /* 0xc2085078 */
#define LARB2_STAT     0x0000 /* 0xc2083000 (mt6575_m4u.ko) */
#define LARB2_CON      0x0010 /* 0xc2083010 */
#define LARB2_MMU_EN   0x0200 /* 0xc2083200 */

struct pd10_vcodec_probe {
	u32 vdec_0c, vdec_10, venc_78;
	u32 larb2_stat, larb2_con, larb2_mmu;
	int vdec_irq, venc_irq;
	bool clk_ok, larb2_present;
};

static ssize_t vcodec_info_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct pd10_vcodec_probe *s = dev_get_drvdata(dev);

	return sysfs_emit(buf,
		"VCODEC_PROBE=1 CLK_OK=%u VDEC_0C=%08x VDEC_10=%08x VENC_78=%08x LARB2_PRESENT=%u LARB2_STAT=%08x LARB2_CON=%08x LARB2_MMU=%08x IRQ=%d/%d\n",
		s->clk_ok, s->vdec_0c, s->vdec_10, s->venc_78,
		s->larb2_present, s->larb2_stat, s->larb2_con, s->larb2_mmu,
		s->vdec_irq, s->venc_irq);
}
static DEVICE_ATTR_RO(vcodec_info);

static struct attribute *pd10_vcodec_attrs[] = {
	&dev_attr_vcodec_info.attr,
	NULL,
};
static const struct attribute_group pd10_vcodec_group = {
	.attrs = pd10_vcodec_attrs,
};

static int pd10_vcodec_probe_fn(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pd10_vcodec_probe *s;
	struct resource *larb2_res;
	void __iomem *vdec, *venc, *larb2 = NULL;
	struct clk_bulk_data clks[] = {
		{ .id = "vbuf" },
		{ .id = "vdec" },
		{ .id = "venc" },
		{ .id = "gdc-share" },
	};
	int ret;

	if (!of_machine_is_compatible("yecon,pd10"))
		return -ENODEV;

	s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;

	vdec = devm_platform_ioremap_resource_byname(pdev, "vdec");
	if (IS_ERR(vdec))
		return PTR_ERR(vdec);
	venc = devm_platform_ioremap_resource_byname(pdev, "venc");
	if (IS_ERR(venc))
		return PTR_ERR(venc);

	larb2_res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "smi-larb2");
	if (larb2_res) {
		larb2 = devm_ioremap(dev, larb2_res->start, resource_size(larb2_res));
		if (larb2)
			s->larb2_present = true;
	}

	s->vdec_irq = platform_get_irq_optional(pdev, 0);
	s->venc_irq = platform_get_irq_optional(pdev, 1);

	ret = devm_clk_bulk_get(dev, ARRAY_SIZE(clks), clks);
	if (ret) {
		dev_warn(dev, "Vcodec clocks unavailable: %d\n", ret);
		return ret;
	}

	ret = clk_bulk_prepare_enable(ARRAY_SIZE(clks), clks);
	if (ret) {
		dev_warn(dev, "Vcodec clock enable failed: %d\n", ret);
		return ret;
	}
	s->clk_ok = true;

	s->vdec_0c = readl(vdec + VDEC_INT_STA);
	s->vdec_10 = readl(vdec + VDEC_INT_ACK);
	s->venc_78 = readl(venc + VENC_INT_STA);
	if (larb2) {
		s->larb2_stat = readl(larb2 + LARB2_STAT);
		s->larb2_con = readl(larb2 + LARB2_CON);
		s->larb2_mmu = readl(larb2 + LARB2_MMU_EN);
	}

	clk_bulk_disable_unprepare(ARRAY_SIZE(clks), clks);

	dev_info(dev,
		 "Vcodec probe: clk=%u VDEC=%08x/%08x VENC=%08x LARB2=%08x/%08x/%08x IRQ=%d/%d\n",
		 s->clk_ok, s->vdec_0c, s->vdec_10, s->venc_78,
		 s->larb2_stat, s->larb2_con, s->larb2_mmu,
		 s->vdec_irq, s->venc_irq);

	platform_set_drvdata(pdev, s);
	ret = devm_device_add_group(dev, &pd10_vcodec_group);
	if (ret)
		dev_warn(dev, "Vcodec probe sysfs unavailable: %d\n", ret);

	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void pd10_vcodec_probe_remove(struct platform_device *pdev) {}
#else
static int pd10_vcodec_probe_remove(struct platform_device *pdev) { return 0; }
#endif

static const struct of_device_id pd10_vcodec_probe_ids[] = {
	{ .compatible = "yecon,pd10-vcodec-probe" },
	{ }
};
MODULE_DEVICE_TABLE(of, pd10_vcodec_probe_ids);

static struct platform_driver pd10_vcodec_probe_drv = {
	.probe = pd10_vcodec_probe_fn,
	.remove = pd10_vcodec_probe_remove,
	.driver = {
		.name = "pd10-vcodec-probe",
		.of_match_table = pd10_vcodec_probe_ids,
	},
};
module_platform_driver(pd10_vcodec_probe_drv);
MODULE_LICENSE("GPL");
