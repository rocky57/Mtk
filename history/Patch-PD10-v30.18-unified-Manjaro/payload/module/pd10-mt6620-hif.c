// SPDX-License-Identifier: GPL-2.0-only
/* Native MT6620 function-1 transport probe; no WLAN/netdev or FW boot yet. */
#include <linux/module.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio_ids.h>
#include <linux/delay.h>
#define WCIR 0x0000
#define WHLPCR 0x0004
static int mt6620_probe(struct sdio_func *f,const struct sdio_device_id *id)
{
 int rc,cleanup;u32 cir=0,lp=0;unsigned int i;
 if(f->num!=1)return -ENODEV;
 sdio_claim_host(f);
 rc=sdio_enable_func(f);
 if(rc){dev_err(&f->dev,"RADIO HIF enable func1 FAIL %d\n",rc);goto out;}
 rc=sdio_set_block_size(f,256);
 if(rc)goto disable;
 cir=sdio_readl(f,WCIR,&rc);
 if(rc){dev_err(&f->dev,"RADIO HIF WCIR read FAIL %d\n",rc);goto disable;}
 dev_info(&f->dev,"RADIO HIF WCIR=%08x chip=%04x rev=%u ready=%u\n",cir,cir&0xffff,(cir>>16)&15,!!(cir&BIT(21)));
 if((cir&0xffff)!=0x6620){rc=-ENODEV;goto disable;}
 /* Reference MT6620 WHLPCR bit9 requests driver ownership. Only this
  * exact volatile 32-bit write is allowed by the host policy. */
 sdio_writel(f,BIT(9),WHLPCR,&rc);
 if(rc){dev_err(&f->dev,"RADIO HIF ownership request FAIL %d\n",rc);goto disable;}
 for(i=0;i<30;i++){
  lp=sdio_readl(f,WHLPCR,&rc);if(rc|| (lp&BIT(8)))break;
  msleep(20);
 }
 if(!rc && !(lp&BIT(8)))rc=-ETIMEDOUT;
 dev_info(&f->dev,"RADIO HIF ownership %s WHLPCR=%08x err=%d (not Wi-Fi connection)\n",rc?"FAIL":"PASS",lp,rc);
 if(!rc){sdio_writel(f,BIT(8),WHLPCR,&cleanup);if(cleanup)dev_warn(&f->dev,"RADIO HIF ownership release FAIL %d\n",cleanup);}
disable:
 cleanup=sdio_disable_func(f);if(cleanup)dev_warn(&f->dev,"RADIO HIF disable FAIL %d\n",cleanup);
out:
 sdio_release_host(f);return rc;
}
static void mt6620_remove(struct sdio_func *f){}
static const struct sdio_device_id ids[]={{SDIO_DEVICE(0x037a,0x020a)}, {}};
MODULE_DEVICE_TABLE(sdio,ids);
static struct sdio_driver drv={.name="pd10-mt6620-hif",.id_table=ids,.probe=mt6620_probe,.remove=mt6620_remove};
module_sdio_driver(drv);
MODULE_LICENSE("GPL");
