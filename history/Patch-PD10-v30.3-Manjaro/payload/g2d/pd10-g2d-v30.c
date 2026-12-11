// SPDX-License-Identifier: GPL-2.0-only
/* MT6575 G2D, independent implementation using vendor register layout.
 * Opt-in experimental DT only. Two driver-owned coherent buffers; no
 * arbitrary physical addresses, no direct framebuffer DMA, no M4U writes.
 * A failed engine is permanently disabled until reboot. */
#include <linux/capability.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/uaccess.h>
#include "pd10-g2d-v30.h"
#define MAX_BYTES (1024U*600U*2U)
#define START 0x00
#define MODE 0x04
#define RESET 0x08
#define STATUS 0x0c
#define IRQ 0x10
#define SLOW 0x14
#define ROI 0x40
#define DST_ADDR 0x44
#define DST_PITCH 0x48
#define ROI_OFFSET 0x4c
#define ROI_SIZE 0x50
#define DST_OFFSET 0x68
#define LAYER(i) (0x80+0x40*(i))
#define RGB565 1U
#define MMU_G2D (BIT(0)|BIT(1))
struct pd10_g2d {
 struct device *dev; void __iomem *r,*larb;
 struct clk_bulk_data *clks; int nclk;
 struct miscdevice misc; struct mutex lock;
 u16 *src,*dst; dma_addr_t src_dma,dst_dma;
 u32 caps; bool tested,dead,clocked;
};
static void reset_engine(struct pd10_g2d *g)
{
 writew(0,g->r+START); writew(2,g->r+RESET); writew(0,g->r+RESET);
 readw(g->r+STATUS);
}
static void layer(struct pd10_g2d *g, unsigned int id, dma_addr_t addr,
                  u32 w,u32 h,u32 con)
{
 void __iomem *r=g->r+LAYER(id);
 writel(con,r); writel(lower_32_bits(addr),r+4); writew(w*2,r+8);
 writel(0,r+12); writel((w<<16)|h,r+16);
}
static int engine(struct pd10_g2d *g,u32 w,u32 h,bool blend,u32 alpha)
{
 u16 v; int ret;
 if(g->dead || !g->clocked) return -EIO;
 /* Refuse translation rather than corrupting shared SMI configuration. */
 if(readl(g->larb)&MMU_G2D) return -EBUSY;
 ret=readw_poll_timeout(g->r+STATUS,v,!(v&1),10,100000);
 if(ret) goto failed;
 reset_engine(g);
 writel(1,g->r+MODE); writel(0,g->r+ROI);
 writel(0x00400000,g->r+SLOW); writew(0,g->r+IRQ);
 writel(lower_32_bits(g->dst_dma),g->r+DST_ADDR);
 writel(w*2,g->r+DST_PITCH); writel(0,g->r+DST_OFFSET);
 writel(0,g->r+ROI_OFFSET); writel((w<<16)|h,g->r+ROI_SIZE);
 layer(g,0,g->dst_dma,w,h,RGB565);
 layer(g,1,g->src_dma,w,h,RGB565|(blend?(BIT(7)|(alpha<<8)):0));
 writel(BIT(31)|BIT(30)|BIT(20)|RGB565,g->r+ROI);
 dma_wmb(); writew(0,g->r+START); writew(1,g->r+START);
 udelay(2);
 readw(g->r+STATUS);
 ret=readw_poll_timeout(g->r+STATUS,v,!(v&1),10,100000);
 if(ret) goto failed;
 dma_rmb(); return 0;
failed:
 /* Keep the buffers allocated forever, even if the device won't reset.
  * Never send another command after a timeout. No clock/power cut here. */
 reset_engine(g); g->dead=true; g->caps=0;
 dev_err(g->dev,"G2D timed out: quarantined until reboot\n"); return ret;
}
static int prepare(struct pd10_g2d *g)
{
 unsigned int i; int ret; u16 p;
 if(g->tested) return g->caps?0:-EIO;
 g->tested=true;
 ret=clk_bulk_prepare_enable(g->nclk,g->clks); if(ret) return ret;
 g->clocked=true;
 if(readl(g->larb)&MMU_G2D) { dev_warn(g->dev,"G2D ports translated; no DMA attempted\n"); return -EBUSY; }
 g->src=dma_alloc_coherent(g->dev,MAX_BYTES,&g->src_dma,GFP_KERNEL);
 g->dst=dma_alloc_coherent(g->dev,MAX_BYTES,&g->dst_dma,GFP_KERNEL);
 if(!g->src||!g->dst) return -ENOMEM;
 for(i=0;i<64*64;i++){g->src[i]=(i*103U)^0x5a5a;g->dst[i]=~g->src[i];}
 ret=engine(g,64,64,false,255); if(ret) return ret;
 if(memcmp(g->src,g->dst,64*64*2)) {dev_err(g->dev,"G2D copy readback mismatch\n"); return -EIO;}
 g->caps=PD10_G2D_COPY;
 for(i=0;i<64*64;i++){g->src[i]=0xf800;g->dst[i]=0x001f;}
 ret=engine(g,64,64,true,128); if(ret) return ret;
 for(i=0;i<64*64;i++) {
  p=g->dst[i];
  if((p>>11)<14||(p>>11)>17||((p>>5)&63)>2||(p&31)<14||(p&31)>17) break;
 }
 if(i==64*64) g->caps|=PD10_G2D_BLEND;
 dev_info(g->dev,"G2D DMA verified: copy=yes blend=%s\n",(g->caps&PD10_G2D_BLEND)?"yes":"no");
 return 0;
}
static long control(struct file *file,unsigned int cmd,unsigned long arg)
{
 struct pd10_g2d *g=container_of(file->private_data,struct pd10_g2d,misc);
 struct pd10_g2d_job j; size_t len; int ret;
 void __user *u=(void __user *)arg;
 if(!capable(CAP_SYS_RAWIO)) return -EPERM;
 if(cmd!=PD10_G2D_CAPS&&cmd!=PD10_G2D_RUN) return -ENOTTY;
 if(mutex_lock_interruptible(&g->lock)) return -ERESTARTSYS;
 ret=prepare(g);
 if(cmd==PD10_G2D_CAPS) { ret=copy_to_user(u,&g->caps,sizeof(g->caps))?-EFAULT:0; goto out; }
 if(ret) goto out;
 if(copy_from_user(&j,u,sizeof(j))) {ret=-EFAULT;goto out;}
 if((j.op!=PD10_G2D_COPY&&j.op!=PD10_G2D_BLEND)||!(g->caps&j.op)||
    !j.width||j.width>1024||!j.height||j.height>600||j.alpha>255) {ret=-EINVAL;goto out;}
 len=(size_t)j.width*j.height*2;
 if(copy_from_user(g->src,u64_to_user_ptr(j.src),len)) {ret=-EFAULT;goto out;}
 if(j.op==PD10_G2D_BLEND) {
  if(copy_from_user(g->dst,u64_to_user_ptr(j.dst),len)) {ret=-EFAULT;goto out;}
 } else memset(g->dst,0,len);
 ret=engine(g,j.width,j.height,j.op==PD10_G2D_BLEND,j.alpha);
 if(!ret&&copy_to_user(u64_to_user_ptr(j.dst),g->dst,len)) ret=-EFAULT;
out: mutex_unlock(&g->lock); return ret;
}
static const struct file_operations ops={.owner=THIS_MODULE,.unlocked_ioctl=control};
static int probe(struct platform_device *pdev)
{
 struct device *dev=&pdev->dev; struct pd10_g2d *g; int ret;
 g=devm_kzalloc(dev,sizeof(*g),GFP_KERNEL); if(!g) return -ENOMEM;
 g->dev=dev; mutex_init(&g->lock);
 g->r=devm_platform_ioremap_resource(pdev,0); if(IS_ERR(g->r)) return PTR_ERR(g->r);
 g->larb=devm_platform_ioremap_resource(pdev,1); if(IS_ERR(g->larb)) return PTR_ERR(g->larb);
 g->nclk=devm_clk_bulk_get_all(dev,&g->clks); if(g->nclk<=0) return g->nclk?:-EINVAL;
 ret=dma_set_mask_and_coherent(dev,DMA_BIT_MASK(32)); if(ret) return ret;
 g->misc.minor=MISC_DYNAMIC_MINOR; g->misc.name="pd10-g2d"; g->misc.fops=&ops; g->misc.parent=dev;g->misc.mode=0600;
 ret=misc_register(&g->misc);if(ret) return ret;
 dev_info(dev,"G2D registered; hardware test deferred until privileged request\n");return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-g2d-v30"},{}};
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-g2d-v30",.of_match_table=ids,.suppress_bind_attrs=true}};
builtin_platform_driver(drv);
MODULE_LICENSE("GPL");
