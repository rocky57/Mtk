// SPDX-License-Identifier: GPL-2.0-only
/* PD10 camera I2C1 transport probe. Stock board_init registers camera on bus1.
 * OV2659 0x30, 16-bit ID regs 300a/b -> 2656; OV7675 0x21, 0a/b -> 7673.
 * Only register-address bytes are transmitted. No sensor reset, stream-on,
 * voltage, GPIO, MCLK, ISP, DMA or arbitrary register writes. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#define DATA 0x00
#define ADDR 0x04
#define MASK 0x08
#define STAT 0x0c
#define CTRL 0x10
#define LEN 0x14
#define NUM 0x18
#define TIMING 0x20
#define START 0x24
#define FIFO 0x30
#define CLEAR 0x38
#define IO 0x40
#define HS 0x48
#define RESET 0x50
#define IRQSEL 0x60
static int xfer(void __iomem *b,u8 addr,u8 *bytes,unsigned int n,bool read)
{
 u32 stat; unsigned int j; int rc;
 if(n<1||n>2|| (read&&n!=1))return -EINVAL;
 writel(0,b+MASK);writew(7,b+STAT);writel(1,b+CLEAR);
 writel((addr<<1)|read,b+ADDR);writel(BIT(5)|BIT(3),b+CTRL);
 writel(n,b+LEN);writel(1,b+NUM);
 if(!read)for(j=0;j<n;j++)writeb(bytes[j],b+DATA);
 writel(1,b+START);
 rc=readl_poll_timeout_atomic(b+STAT,stat,stat&7,10,100000);
 if(!rc&&(stat&6))rc=-EREMOTEIO;
 if(!rc&&(!(stat&1)||(read&&((readl(b+FIFO)>>4)&15)!=n)))rc=-EIO;
 if(!rc&&read)bytes[0]=readb(b+DATA);
 writew(7,b+STAT);writel(1,b+CLEAR);return rc;
}
static int read_id_byte(void __iomem *b,bool ov2659,u16 reg,u8 *v)
{
 u8 data[2]={reg>>8,reg&255},addr=ov2659?0x30:0x21;
 int rc;
 if(reg!=(ov2659?0x300a:0x0a)&&reg!=(ov2659?0x300b:0x0b))return -EPERM;
 /* Stock sensor helper sends address and reads in separate I2C transactions. */
 rc=xfer(b,addr,ov2659?data:&data[1],ov2659?2:1,false);
 if(rc)return rc;
 return xfer(b,addr,v,1,true);
}
static void identify(struct device *d,void __iomem *b,bool ov2659)
{
 u8 hi=0,lo=0;u16 reg=ov2659?0x300a:0x0a,want=ov2659?0x2656:0x7673;
 const char *name=ov2659?"OV2659":"OV7675";int rc;
 rc=read_id_byte(b,ov2659,reg,&hi);if(!rc)rc=read_id_byte(b,ov2659,reg+1,&lo);
 if(rc)dev_info(d,"CAMERA %s ID unavailable: %d (sensor rails/MCLK not enabled)\n",name,rc);
 else dev_info(d,"CAMERA %s ID=%04x expected=%04x %s (not streaming)\n",name,(hi<<8)|lo,want,((hi<<8)|lo)==want?"MATCH":"MISMATCH");
}
static int probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev;void __iomem *b;struct clk *c;int rc;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 b=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(b))return PTR_ERR(b);
 c=devm_clk_get(d,NULL);if(IS_ERR(c))return PTR_ERR(c);
 rc=clk_prepare_enable(c);if(rc)return rc;
 writel(1,b+RESET);udelay(10);writel(0,b+MASK);writel(0,b+IRQSEL);
 writew((readw(b+TIMING)&~0x073f)|0x073f,b+TIMING);writew(readw(b+HS)&~1,b+HS);writel(3,b+IO);
 identify(d,b,true);identify(d,b,false);
 clk_disable_unprepare(c);
 return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-camera-id-lab"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-camera-id",.of_match_table=ids}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 camera I2C1 chip identity probe, not ISP/V4L2 capture");
