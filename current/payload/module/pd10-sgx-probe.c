// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 / PD10 SGX531 Stage-1 bring-up probe (opt-in only via PD10_SGX_PROBE=1).
 * Powers MM2/SGX clocks, optionally enables MMSYS2_CONFG+0x400 bit 2, and reads
 * ONLY safe pre-reset SGX531 identity/clock/BIF registers (sgx531defs.h).
 * Never submits commands, never initializes DMA/MMU, and never claims 3D support.
 */
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#define SGX531_CLKGATECTL    0x0000
#define SGX531_CLKGATECTL2   0x0004
#define SGX531_CLKGATESTATUS 0x0008
#define SGX531_CORE_ID       0x0020
#define SGX531_CORE_REV      0x0024
#define SGX531_SOFT_RESET    0x0080
#define SGX531_BIF_CTRL      0x0C00
#define SGX531_BIF_INT_STAT  0x0C04

#define MMSYS2_MFG_CTL       0x0000 /* 0xc20c0400 */
#define MMSYS2_MFG_CK_SEL    0x0104 /* 0xc20c0504 */
#define MMSYS2_MFG_IDLE      0x0118 /* 0xc20c0518 */

struct pd10_sgx_probe {
	u32 mmsys2_400_before, mmsys2_400_after, mmsys2_504, mmsys2_518;
	u32 clkgatectl, clkgatectl2, clkgatestatus;
	u32 core_id, core_rev, soft_reset, bif_ctrl, bif_int_stat;
	int irq;
	bool mmsys2_present, mmsys2_enabled, valid_id;
};

static ssize_t sgx_info_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct pd10_sgx_probe *s = dev_get_drvdata(dev);
	return sysfs_emit(buf,
		"VALID_ID=%u CORE_ID=%08x CORE_REV=%08x\n"
		"CLKGATECTL=%08x CLKGATECTL2=%08x CLKGATESTATUS=%08x SOFT_RESET=%08x\n"
		"BIF_CTRL=%08x BIF_INT_STAT=%08x IRQ=%d\n"
		"MMSYS2_PRESENT=%u MMSYS2_400_BEFORE=%08x MMSYS2_400_AFTER=%08x MMSYS2_504=%08x MMSYS2_518=%08x\n",
		s->valid_id, s->core_id, s->core_rev,
		s->clkgatectl, s->clkgatectl2, s->clkgatestatus, s->soft_reset,
		s->bif_ctrl, s->bif_int_stat, s->irq,
		s->mmsys2_present, s->mmsys2_400_before, s->mmsys2_400_after,
		s->mmsys2_504, s->mmsys2_518);
}
static DEVICE_ATTR_RO(sgx_info);

static struct attribute *pd10_sgx_attrs[] = {
	&dev_attr_sgx_info.attr,
	NULL,
};
static const struct attribute_group pd10_sgx_group = {
	.attrs = pd10_sgx_attrs,
};

static int pd10_sgx_probe_fn(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct pd10_sgx_probe *s;
	void __iomem *sgx, *mm2 = NULL;
	struct clk_bulk_data clks[] = {
		{ .id = "g3d" },
		{ .id = "mfg" },
		{ .id = "mfg-half" },
		{ .id = "gdc-share" },
		{ .id = "gdc-half" },
	};
	int ret;

	s = devm_kzalloc(dev, sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;

	sgx = devm_platform_ioremap_resource_byname(pdev, "sgx");
	if (IS_ERR(sgx))
		return PTR_ERR(sgx);

	if (platform_get_resource_byname(pdev, IORESOURCE_MEM, "mmsys2")) {
		mm2 = devm_platform_ioremap_resource_byname(pdev, "mmsys2");
		if (IS_ERR(mm2))
			return PTR_ERR(mm2);
		s->mmsys2_present = true;
	}

	s->irq = platform_get_irq_optional(pdev, 0);

	ret = devm_clk_bulk_get(dev, ARRAY_SIZE(clks), clks);
	if (ret)
		return ret;

	ret = clk_bulk_prepare_enable(ARRAY_SIZE(clks), clks);
	if (ret)
		return ret;

	if (mm2) {
		s->mmsys2_400_before = readl(mm2 + MMSYS2_MFG_CTL);
		if (of_property_read_bool(dev->of_node, "yecon,sgx-mmsys2-enable") &&
		    !(s->mmsys2_400_before & BIT(2))) {
			writel(s->mmsys2_400_before | BIT(2), mm2 + MMSYS2_MFG_CTL);
			s->mmsys2_enabled = true;
		}
		s->mmsys2_400_after = readl(mm2 + MMSYS2_MFG_CTL);
		s->mmsys2_504 = readl(mm2 + MMSYS2_MFG_CK_SEL);
		s->mmsys2_518 = readl(mm2 + MMSYS2_MFG_IDLE);
	}

	/* Read only safe pre-reset registers (see powervr_sgx docs/porting/kernel.md). */
	s->clkgatectl = readl(sgx + SGX531_CLKGATECTL);
	s->clkgatectl2 = readl(sgx + SGX531_CLKGATECTL2);
	s->clkgatestatus = readl(sgx + SGX531_CLKGATESTATUS);
	s->core_id = readl(sgx + SGX531_CORE_ID);
	s->core_rev = readl(sgx + SGX531_CORE_REV);
	s->soft_reset = readl(sgx + SGX531_SOFT_RESET);
	s->bif_ctrl = readl(sgx + SGX531_BIF_CTRL);
	s->bif_int_stat = readl(sgx + SGX531_BIF_INT_STAT);
	s->valid_id = s->core_id && s->core_id != ~0U && s->core_rev != ~0U;

	/* Restore MMSYS2+0x400 bit 2 if we enabled it, and disable clocks after probe. */
	if (mm2 && s->mmsys2_enabled)
		writel(s->mmsys2_400_before, mm2 + MMSYS2_MFG_CTL);

	clk_bulk_disable_unprepare(ARRAY_SIZE(clks), clks);

	dev_info(dev,
		 "SGX531 probe: valid=%u ID=%08x REV=%08x CLK=%08x/%08x STA=%08x RST=%08x BIF=%08x/%08x IRQ=%d MM2=%08x->%08x\n",
		 s->valid_id, s->core_id, s->core_rev,
		 s->clkgatectl, s->clkgatectl2, s->clkgatestatus, s->soft_reset,
		 s->bif_ctrl, s->bif_int_stat, s->irq,
		 s->mmsys2_400_before, s->mmsys2_400_after);

	platform_set_drvdata(pdev, s);
	ret = devm_device_add_group(dev, &pd10_sgx_group);
	if (ret)
		dev_warn(dev, "SGX531 probe sysfs unavailable: %d\n", ret);

	return 0;
}

static const struct of_device_id pd10_sgx_probe_ids[] = {
	{ .compatible = "yecon,pd10-sgx-probe" },
	{ }
};
MODULE_DEVICE_TABLE(of, pd10_sgx_probe_ids);

static struct platform_driver pd10_sgx_probe_drv = {
	.probe = pd10_sgx_probe_fn,
	.driver = {
		.name = "pd10-sgx-probe",
		.of_match_table = pd10_sgx_probe_ids,
	},
};
module_platform_driver(pd10_sgx_probe_drv);
MODULE_LICENSE("GPL");
