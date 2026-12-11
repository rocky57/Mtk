// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 USB2 PHY, reconstructed from PD10 stock usb_phy_* functions. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/math.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

struct pd10_phy {
 void __iomem *base, *fm;
 struct clk *clk;
 struct regulator *supply;
 bool initialized;
};
static void upd(void __iomem *b, unsigned int off, u8 clear, u8 set)
{
 writeb((readb(b + off) & ~clear) | set, b + off);
}
static void pd10_slew(struct phy *phy, struct pd10_phy *p)
{
 u8 ready, result = 4;
 u32 count, value;
 writeb(0x81, p->base + 0x12);
 writeb(1, p->fm + 0x11);
 writeb(4, p->fm + 0x01);
 upd(p->fm, 0x03, 0, 1);
 if (!readb_poll_timeout(p->fm + 0x10, ready, ready & 1, 100, 100000)) {
  count = readl(p->fm + 0x0c);
  if (count) {
   value = DIV_ROUND_CLOSEST(1376256U / count, 1000U);
   if (value <= 255) result = value;
  }
 } else {
  dev_warn(&phy->dev, "slew calibration timeout; stock fallback 4\n");
 }
 upd(p->fm, 0x03, 1, 0);
 upd(p->fm, 0x11, 1, 0);
 writeb(result, p->base + 0x12);
}
static int pd10_usb_on(struct phy *phy)
{
 struct pd10_phy *p = phy_get_drvdata(phy);
 int ret;
 if (p->supply) { ret = regulator_enable(p->supply); if (ret) return ret; }
 ret = clk_prepare_enable(p->clk);
 if (ret) { if (p->supply) regulator_disable(p->supply); return ret; }
 udelay(50);
 upd(p->base, 0x6b, 0x04, 0);
 upd(p->base, 0x6e, 0x01, 0);
 if (!p->initialized) {
  upd(p->base, 0x1c, 0x80, 0);
  upd(p->base, 0x02, 0x7f, 0x09);
  upd(p->base, 0x22, 0x03, 0);
  upd(p->base, 0x6a, 0x04, 0);
 } else {
  upd(p->base, 0x6a, 0x04, 0);
  upd(p->base, 0x68, 0xf4, 0);
  upd(p->base, 0x69, 0x3c, 0);
  upd(p->base, 0x6a, 0xba, 0);
  upd(p->base, 0x1c, 0x80, 0);
 }
 upd(p->base, 0x1b, 0, 0x08);
 usleep_range(800, 1000);
 pd10_slew(phy, p);
 p->initialized = true;
 return 0;
}
static int pd10_usb_off(struct phy *phy)
{
 struct pd10_phy *p = phy_get_drvdata(phy);
 upd(p->base, 0x6b, 0x04, 0);
 upd(p->base, 0x6e, 0x01, 0);
 upd(p->base, 0x6a, 0x04, 0);
 upd(p->base, 0x68, 0x30, 0xd4);
 upd(p->base, 0x69, 0x3c, 0);
 upd(p->base, 0x6a, 0, 0x3a);
 upd(p->base, 0x1c, 0x80, 0);
 upd(p->base, 0x1b, 0x08, 0);
 usleep_range(800, 1000);
 upd(p->base, 0x63, 0, 0x02);
 udelay(1);
 upd(p->base, 0x6a, 0, 0x04);
 udelay(1);
 clk_disable_unprepare(p->clk);
 if (p->supply) regulator_disable(p->supply);
 return 0;
}
static const struct phy_ops pd10_usb_ops = {
 .power_on = pd10_usb_on, .power_off = pd10_usb_off, .owner = THIS_MODULE,
};
static int pd10_usb_probe(struct platform_device *pdev)
{
 struct device *dev = &pdev->dev;
 struct pd10_phy *p;
 struct phy *phy;
 struct phy_provider *provider;
 p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
 if (!p) return -ENOMEM;
 p->base = devm_platform_ioremap_resource(pdev, 0);
 if (IS_ERR(p->base)) return PTR_ERR(p->base);
 p->fm = devm_platform_ioremap_resource(pdev, 1);
 if (IS_ERR(p->fm)) return PTR_ERR(p->fm);
 p->clk = devm_clk_get(dev, NULL);
 if (IS_ERR(p->clk)) return dev_err_probe(dev, PTR_ERR(p->clk), "USB gate 9 clock required\n");
 p->supply = devm_regulator_get_optional(dev, "vusb");
 if (IS_ERR(p->supply)) {
  if (PTR_ERR(p->supply) != -ENODEV) return PTR_ERR(p->supply);
  p->supply = NULL;
 }
 phy = devm_phy_create(dev, NULL, &pd10_usb_ops);
 if (IS_ERR(phy)) return PTR_ERR(phy);
 phy_set_drvdata(phy, p);
 provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);
 return PTR_ERR_OR_ZERO(provider);
}
static const struct of_device_id pd10_usb_of[] = {
 { .compatible = "yecon,pd10-usb-phy-v28" }, { }
};
MODULE_DEVICE_TABLE(of, pd10_usb_of);
static struct platform_driver pd10_usb_driver = {
 .probe = pd10_usb_probe,
 .driver = { .name = "pd10-usb-phy-v28", .of_match_table = pd10_usb_of },
};
module_platform_driver(pd10_usb_driver);
MODULE_LICENSE("GPL");
