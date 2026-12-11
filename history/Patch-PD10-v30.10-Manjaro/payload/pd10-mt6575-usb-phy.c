// SPDX-License-Identifier: GPL-2.0-only
/* PD10 USB2 PHY device mode; sequence recovered from stock usb_phy_poweron
 * (c0375844) and usb_phy_recover (c037565c). No host VBUS drive. */
#include <linux/module.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/regulator/consumer.h>
struct pd10_phy {void __iomem *b;struct clk *clk;struct regulator *vusb;};
static void rmw(struct pd10_phy *p,unsigned int off,u8 clear,u8 set){writeb((readb(p->b+off)&~clear)|set,p->b+off);}
static int pd10_phy_on(struct phy *phy)
{
 struct pd10_phy *p=phy_get_drvdata(phy);int ret;
 ret=regulator_enable(p->vusb);if(ret)return ret;
 ret=clk_prepare_enable(p->clk);if(ret){regulator_disable(p->vusb);return ret;}
 msleep(10);
 rmw(p,0x6b,4,0);rmw(p,0x6e,1,0);rmw(p,0x1c,0x80,0);
 rmw(p,0x02,0x7f,9);rmw(p,0x22,3,0);rmw(p,0x6a,4,0);rmw(p,0x1b,0,8);
 udelay(800);
 rmw(p,0x68,0xf4,0);rmw(p,0x69,0x3c,0);rmw(p,0x6a,0xba,0);udelay(800);
 /* Preserve bootloader slew-rate trim: calibration needs frequency-meter
  * formula and a verified reference. No unverified calibration writes. */
 dev_info(&phy->dev,"PD10 USB PHY recover: ACR2=%02x ACR12=%02x DTM0=%02x/%02x/%02x/%02x; trim preserved\n",readb(p->b+2),readb(p->b+0x12),readb(p->b+0x68),readb(p->b+0x69),readb(p->b+0x6a),readb(p->b+0x6b));return 0;
}
static int pd10_phy_off(struct phy *phy){struct pd10_phy *p=phy_get_drvdata(phy);clk_disable_unprepare(p->clk);regulator_disable(p->vusb);return 0;}
static int pd10_phy_mode(struct phy *phy,enum phy_mode mode,int submode){return mode==PHY_MODE_USB_DEVICE?0:-EOPNOTSUPP;}
static const struct phy_ops ops={.power_on=pd10_phy_on,.power_off=pd10_phy_off,.set_mode=pd10_phy_mode,.owner=THIS_MODULE};
static int pprobe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev;struct pd10_phy *p;struct phy *phy;struct phy_provider *provider;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 p=devm_kzalloc(d,sizeof(*p),GFP_KERNEL);if(!p)return -ENOMEM;
 p->b=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(p->b))return PTR_ERR(p->b);
 p->clk=devm_clk_get(d,NULL);if(IS_ERR(p->clk))return PTR_ERR(p->clk);
 p->vusb=devm_regulator_get(d,"vusb");if(IS_ERR(p->vusb))return PTR_ERR(p->vusb);
 phy=devm_phy_create(d,d->of_node,&ops);if(IS_ERR(phy))return PTR_ERR(phy);phy_set_drvdata(phy,p);
 provider=devm_of_phy_provider_register(d,of_phy_simple_xlate);return PTR_ERR_OR_ZERO(provider);
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-mt6575-usb-phy"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=pprobe,.driver={.name="pd10-usb-phy",.of_match_table=ids}};
module_platform_driver(drv);MODULE_LICENSE("GPL");
