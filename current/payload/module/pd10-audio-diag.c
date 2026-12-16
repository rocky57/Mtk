// SPDX-License-Identifier: GPL-2.0-only
/* PD10 MT6575 audio1: isolated, one-shot, silent DL1 DMA test.
 * No analogue, amplifier, charger, M4U or routing writes. No IRQ enabled.
 * Vendor MT6575 source and PD10 stock binary: AUDIO_TOP_CON0, AFE_DAC_CON0/1,
 * DL1_BASE/CUR/END, DL1_ON bit 1, master bit 19, AFE clock gate bit 2.
 * The driver retains its one 4 KiB DMA allocation until reboot, even on failure.
 */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>
#define TOP 0x000
#define DAC0 0x010
#define DAC1 0x014
#define CONN0 0x020
#define DL1_BASE 0x040
#define DL1_CUR 0x044
#define DL1_END 0x048
#define IRQ_CON 0x3a0
#define IRQ_ST 0x3a4
#define MASTER BIT(19)
#define DL1_ON BIT(1)
#define AFE_ON BIT(0)
#define AUDIO_M4U BIT(2)
#define BUFFER_SZ SZ_4K
static void snapshot(struct device *d, void __iomem *r)
{
 unsigned int i;
 dev_info(d,"AUDIO TOP=%08x DAC0=%08x DAC1=%08x IRQ_CON=%08x IRQ_ST=%08x\n",readl(r+TOP),readl(r+DAC0),readl(r+DAC1),readl(r+IRQ_CON),readl(r+IRQ_ST));
 for(i=0;i<5;i++)dev_info(d,"AUDIO CONN%u=%08x\n",i,readl(r+CONN0+4*i));
 dev_info(d,"AUDIO DL1 BASE=%08x CUR=%08x END=%08x\n",readl(r+DL1_BASE),readl(r+DL1_CUR),readl(r+DL1_END));
}
static int probe(struct platform_device *pdev)
{
 struct device *d=&pdev->dev; void __iomem *r,*larb; struct clk_bulk_data *clks;
 void *buffer; dma_addr_t dma; u32 top,dac0,dac1,oldbase,oldend,cur,prev,lo,hi; int n,ret; unsigned int i,moves=0,valid=0; bool stopped;
 if(!of_machine_is_compatible("yecon,pd10"))return -ENODEV;
 r=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(r))return PTR_ERR(r);
 /* G2D owns the LARB3 status resource. Audio uses only a read-only alias. */
 larb=devm_ioremap(d,0xc20c1200,4);if(!larb)return -ENOMEM;
 n=devm_clk_bulk_get_all(d,&clks);if(n!=3&&n!=5)return n<0?n:-EINVAL;
 n=3; /* Only the legacy three clocks; SRAM/IRQ are native test paths. */
 dev_info(d,"AUDIO step 1: MM2/LARB3/core clocks; shared with G2D\n");
 ret=clk_bulk_prepare_enable(n,clks);if(ret){dev_err(d,"AUDIO clock FAIL %d\n",ret);return ret;}
 /* Shared MM2 remains on for this test boot, as in G2D. */
 dev_info(d,"AUDIO step 2: LARB3 MMU=%08x\n",readl(larb));
 if(readl(larb)&AUDIO_M4U){dev_err(d,"AUDIO SKIP: AUDIO M4U port translated; no DMA\n");return 0;}
 top=readl(r+TOP); if(top==U32_MAX){dev_err(d,"AUDIO SKIP: invalid TOP read\n");return 0;}
 /* Stock AudDrv_Clk_On clears bit 16 after enabling AFE clock ID 194;
  * ID 194 is AUDIO_TOP_CON0 bit 2. Preserve all other bits. */
 writel(top&~(BIT(2)|BIT(16)),r+TOP);readl(r+TOP);usleep_range(1000,2000);
 if(readl(r+TOP)&(BIT(2)|BIT(16))){dev_err(d,"AUDIO AFE gate FAIL\n");return 0;}
 snapshot(d,r);
 dac0=readl(r+DAC0);dac1=readl(r+DAC1);
 /* Refuse to disturb an active engine, or enable any IRQ. */
 if(dac0 || (readl(r+IRQ_CON)&0x0f) || dac1==U32_MAX){dev_err(d,"AUDIO SKIP: AFE already active or invalid\n");return 0;}
 ret=dma_set_mask_and_coherent(d,DMA_BIT_MASK(32));if(ret)return ret;
 buffer=dma_alloc_coherent(d,BUFFER_SZ,&dma,GFP_KERNEL);if(!buffer)return -ENOMEM;
 if((dma&31) || (u64)dma<0x01600000ULL || (u64)dma+BUFFER_SZ>0x1f500000ULL){
  dma_free_coherent(d,BUFFER_SZ,buffer,dma);dev_err(d,"AUDIO SKIP: DMA outside verified RAM\n");return 0;
 }
 memset(buffer,0,BUFFER_SZ);dma_wmb();lo=lower_32_bits(dma);hi=lo+BUFFER_SZ-1;
 oldbase=readl(r+DL1_BASE);oldend=readl(r+DL1_END);
 dev_info(d,"AUDIO step 3: silent DMA buffer %08x..%08x\n",lo,hi);
 writel(lo,r+DL1_BASE);writel(hi,r+DL1_END);writel(dac1|MASTER,r+DAC1);
 if(readl(r+DL1_BASE)!=lo||readl(r+DL1_END)!=hi||!(readl(r+DAC1)&MASTER)){
  dev_err(d,"AUDIO DMA register readback FAIL; not started\n");goto restore;
 }
 /* Sample rate and all routing remain at the firmware values. The test
  * is only cursor movement, not a frequency or audible-output assertion. */
 prev=readl(r+DL1_CUR);writel(AFE_ON|DL1_ON,r+DAC0);readl(r+DAC0);
 for(i=0;i<40;i++){
  usleep_range(5000,7000);cur=readl(r+DL1_CUR);
  if(cur>=lo&&cur<=hi){valid++;if(cur!=prev)moves++;}prev=cur;
 }
 writel(0,r+DAC0);readl(r+DAC0);usleep_range(10000,12000);
 prev=readl(r+DL1_CUR);usleep_range(10000,12000);cur=readl(r+DL1_CUR);
 stopped=!(readl(r+DAC0)&(AFE_ON|DL1_ON))&&prev==cur;
 dev_info(d,"AUDIO result: DMA=%s valid=%u moves=%u STOP=%s CUR=%08x\n",valid>=2&&moves>=2?"PROGRESS":"NO PROGRESS",valid,moves,stopped?"OK":"UNCONFIRMED",cur);
 if(!stopped){dev_err(d,"AUDIO quarantined; no buffer reuse, power-cycle before next test\n");return 0;}
restore:
 writel(oldbase,r+DL1_BASE);writel(oldend,r+DL1_END);writel(dac1,r+DAC1);readl(r+DAC1);
 writel(top,r+TOP);
 dev_info(d,"AUDIO test complete: analog path not configured; no audible-output claim\n");
 /* Keep buffer allocated for this experimental boot. No unbind/unload. */
 return 0;
}
static const struct of_device_id ids[]={{.compatible="yecon,pd10-audio-diag"},{}};
MODULE_DEVICE_TABLE(of,ids);
static struct platform_driver drv={.probe=probe,.driver={.name="pd10-audio-diag",.of_match_table=ids,.suppress_bind_attrs=true}};
module_platform_driver(drv);
MODULE_LICENSE("GPL");
