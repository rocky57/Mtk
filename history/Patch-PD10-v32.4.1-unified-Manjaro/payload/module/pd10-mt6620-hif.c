// SPDX-License-Identifier: GPL-2.0-only
/* PD10 MT6620 function-1 ROM boot test, not yet a cfg80211 WLAN driver. */
#include <linux/module.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio_ids.h>
#include <linux/mmc/card.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/jiffies.h>
#include "pd10-mt6620-proto.h"
#include "pd10-fw-generated.h"
#define WCIR 0x0000
#define WHLPCR PD10_FW_WHLPCR
#define WHCR PD10_FW_WHCR
#define WHIER PD10_FW_WHIER
#define WHISR 0x10
#define WASR 0x18
#define WTSR0 0x20
#define WTSR1 0x24
#define WTDR0 PD10_FW_WTDR0
#define WRDR0 PD10_FW_WRDR0
#define WRPLR PD10_FW_WRPLR
#define WLAN_READY BIT(21)
#define TX_CREDITS 8
static int reg_write(struct sdio_func *f,u32 reg,u32 v)
{int rc;sdio_writel(f,v,reg,&rc);return rc;}
static int wait_credit(struct sdio_func *f,unsigned int *credit)
{
 unsigned long end=jiffies+msecs_to_jiffies(1000);int rc;u32 v;
 while(!*credit){
  if(time_after_eq(jiffies,end))return -ETIMEDOUT;
  v=sdio_readl(f,WTSR0,&rc);if(rc)return rc;
  (void)sdio_readl(f,WTSR1,&rc);if(rc)return rc;
  *credit=v&255;if(*credit>TX_CREDITS)return -EPROTO;
  if(!*credit)msleep(10);
 }
 --*credit;return 0;
}
static int send_packet(struct sdio_func *f,u8 *buf,unsigned int n,unsigned int *credit)
{
 int rc=wait_credit(f,credit);if(rc)return rc;
 return sdio_writesb(f,WTDR0,buf,n);
}
static int wait_ack(struct sdio_func *f,u8 *buf,u8 seq)
{
 unsigned long end=jiffies+msecs_to_jiffies(1200);int rc;u32 v;
 do{
  v=sdio_readl(f,WRPLR,&rc);if(rc)return rc;
  if(v&0xffff){
   if((v&0xffff)!=8){dev_err(&f->dev,"RADIO FW ACK unexpected RX length=%u seq=%u\n",v&0xffff,seq);return -EPROTO;}
   rc=sdio_readsb(f,buf,WRDR0,8);if(rc)return rc;
   if(!pd10_fw_ack_ok(buf,8,seq)){dev_err(&f->dev,"RADIO FW ACK rejected len=%u id=%u seq=%u expected=%u status=%u\n",buf[0]|(buf[1]<<8),buf[2],buf[3],seq,buf[4]);return -EPROTO;}
   return 0;
  }
  msleep(5);
 }while(time_before(jiffies,end));
 return -ETIMEDOUT;
}
static int boot_fw(struct sdio_func *f,u32 cir)
{
 unsigned int off,n,len,credit=TX_CREDITS;u8 seq=1,*packet;u32 v;int rc=0;
 unsigned long end=jiffies+msecs_to_jiffies(45000);
 const char *phase="preflight";
 /* Stock wlanGetEcoVersion = WCIR revision + 1; observed revision 1
  * implies WLAN ECO2. WMT's separate silicon revision was not captured.
  * Only try this observed revision and the matching non-E6 candidate. */
 if(((cir>>16)&15)!=1){dev_err(&f->dev,"RADIO FW FAIL unknown WLAN revision %u; no image sent\n",(cir>>16)&15);return -EOPNOTSUPP;}
 if(!f->card->cccr.multi_block || f->cur_blksize!=PD10_FW_BLOCK){dev_err(&f->dev,"RADIO FW FAIL SDIO multi-block=%u block-size=%u\n",f->card->cccr.multi_block,f->cur_blksize);return -EOPNOTSUPP;}
 if(sizeof(pd10_stock_fw)!=PD10_FW_SIZE)return -EINVAL;
 if(cir&WLAN_READY){dev_info(&f->dev,"RADIO FW READY already set; no download attempted\n");return 0;}
 packet=kmalloc(PD10_FW_WIRE,GFP_KERNEL);if(!packet)return -ENOMEM;
 off=0;
 /* Stock nicSDIOInit clears RX enhancement and max RX lengths. Keep
  * only documented remaining bits. Match WHIER_DEFAULT and disable
  * global interrupt output; this init protocol is strictly polled. */
 phase="WHCR";v=sdio_readl(f,WHCR,&rc);if(rc)goto done;
 v&=~(BIT(16)|GENMASK(7,4));
 if(v&~7U){rc=-EPROTO;goto done;}
 rc=reg_write(f,WHCR,v);if(rc)goto done;
 phase="WHIER";rc=reg_write(f,WHIER,0xffffff0fU);if(rc)goto done;
 phase="IRQ disable";rc=reg_write(f,WHLPCR,BIT(1));if(rc)goto done;
 dev_info(&f->dev,"RADIO FW BEGIN bytes=%zu chunk=%u WMT rev unverified, WLAN ECO2 candidate, block=%u\n",sizeof(pd10_stock_fw),PD10_FW_CHUNK,f->cur_blksize);
 for(off=0;off<PD10_FW_SIZE;off+=n,seq++){
  if(time_after_eq(jiffies,end)){phase="total deadline";rc=-ETIMEDOUT;goto done;}
  n=pd10_fw_chunk_len(off);len=pd10_fw_download(packet,pd10_stock_fw+off,off,seq);
  if(!len){rc=-EINVAL;goto done;}
  phase="download TX";rc=send_packet(f,packet,len,&credit);if(rc)goto done;
  phase="download ACK";rc=wait_ack(f,packet,seq);if(rc)goto done;
  if(!off || (seq%8)==0 || off+n==PD10_FW_SIZE)
   dev_info(&f->dev,"RADIO FW ACK PASS seq=%u bytes=%u/%u\n",seq,off+n,PD10_FW_SIZE);
  cond_resched();
 }
 phase="start TX";len=pd10_fw_start(packet,seq);rc=send_packet(f,packet,len,&credit);if(rc)goto done;
 phase="WLAN_READY";end=jiffies+msecs_to_jiffies(3000);
 do{
  v=sdio_readl(f,WCIR,&rc);if(rc)goto done;
  if(v&WLAN_READY){dev_info(&f->dev,"RADIO FW READY PASS WCIR=%08x (RAM boot, no WLAN interface yet)\n",v);goto done;}
  msleep(50);
 }while(time_before(jiffies,end));
 rc=-ETIMEDOUT;
done:
 if(rc){dev_err(&f->dev,"RADIO FW FAIL phase=%s offset=%u seq=%u err=%d\n",phase,off,seq,rc);}
 kfree(packet);return rc;
}
static int mt6620_probe(struct sdio_func *f,const struct sdio_device_id *id)
{
 int rc,cleanup;u32 cir=0,lp=0;unsigned int i;
 if(f->num!=1)return -ENODEV;
 sdio_claim_host(f);
 rc=sdio_enable_func(f);
 if(rc){dev_err(&f->dev,"RADIO HIF enable func1 FAIL %d\n",rc);goto out;}
 rc=sdio_set_block_size(f,PD10_FW_BLOCK);if(rc)goto disable;
 cir=sdio_readl(f,WCIR,&rc);if(rc)goto disable;
 dev_info(&f->dev,"RADIO HIF WCIR=%08x chip=%04x rev=%u ready=%u\n",cir,cir&0xffff,(cir>>16)&15,!!(cir&WLAN_READY));
 if((cir&0xffff)!=0x6620){rc=-ENODEV;goto disable;}
 rc=reg_write(f,WHLPCR,BIT(9));if(rc)goto disable;
 for(i=0;i<30;i++){
  lp=sdio_readl(f,WHLPCR,&rc);if(rc||(lp&BIT(8)))break;msleep(20);
 }
 if(!rc&&!(lp&BIT(8)))rc=-ETIMEDOUT;
 dev_info(&f->dev,"RADIO HIF ownership %s WHLPCR=%08x err=%d\n",rc?"FAIL":"PASS",lp,rc);
 if(rc)goto disable;
 /* Ownership can change the visible READY state. Re-read before deciding
  * whether a download is required. Never reload an already-ready chip. */
 cir=sdio_readl(f,WCIR,&rc);
 if(rc||(cir&0xffff)!=0x6620){if(!rc)rc=-ENODEV;goto release;}
 rc=boot_fw(f,cir);
 dev_info(&f->dev,"RADIO FW RESULT err=%d (not a scan or network connection)\n",rc);
release:
 cleanup=reg_write(f,WHLPCR,BIT(8));if(cleanup)dev_warn(&f->dev,"RADIO HIF ownership release FAIL %d\n",cleanup);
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
MODULE_DESCRIPTION("PD10 MT6620 original firmware RAM boot test, no WLAN network interface");
