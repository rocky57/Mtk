/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_EXTRA_POLICY_H
#define PD10_EXTRA_POLICY_H
#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/types.h>
#else
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t u32;
typedef uint8_t u8;
#endif
/* Initial host bring-up: no persistent eMMC writes. SDIO function 0 only
 * for CMD52 writes needed during enumeration; no function enable or IRQ.
 * No CMD53 writes / radio firmware in this build. */
static inline int pd10_extra_policy(bool sdio,unsigned int op,u32 arg,bool data,bool write,bool ext_seen,u8 part)
{
 if(write){
  /* SDIO function 1, incrementing byte mode, exactly four bytes at WHLPCR.
   * Payload checked separately before any write. eMMC remains read-only. */
  return sdio && op==53 && data && arg==0x94000804U ? 0 : -EROFS;
 }
 if(sdio){
  if(op==52 && (arg&(1U<<31))){
   unsigned int fn=(arg>>28)&7,addr=(arg>>9)&0x1ffff,val=arg&255;
   if(fn || data)return -EPERM;
   /* CCCR bus width (1/4 bit) and FBR block-size only. */
   if(addr==2 && (val==0||val==2))return 0; /* enable/disable function 1 */
   if(addr==6 && val==8)return 0; /* volatile SDIO reset */
   if(addr==7 && (val==0||val==2||val==0x80||val==0x82))return 0;
   if(addr>=0x10 && addr<=0x710 && (addr&255)==0x10)return 0;
   if(addr>=0x11 && addr<=0x711 && (addr&255)==0x11)return 0;
   return -EPERM;
  }
  switch(op){case 0:case 3:case 5:case 7:case 52:return data?-EINVAL:0;
    case 53:return data && !(arg&(1U<<31))?0:-EPERM; default:return -EOPNOTSUPP;}
 }
 switch(op){
 case 0:case 1:case 2:case 3:case 7:case 9:case 13:case 16:return data?-EINVAL:0;
 case 8:return data?0:-EINVAL;
 case 17:return data&&ext_seen&&!(part&7)?0:-EPERM;
 case 6:{
  unsigned int access=(arg>>24)&255,idx=(arg>>16)&255,val=(arg>>8)&255;
  /* Linux mmc_switch() uses EXT_CSD_CMD_SET_NORMAL == 1.
   * The original policy mistakenly required a zero command-set byte. */
  if(data||!ext_seen||access!=3||(arg&255)!=1)return -EPERM;
  /* Optional HPI/cache activation is not implemented. Report unsupported
   * to MMC core (which handles -EBADMSG), never issue the switch. */
  if((idx==161||idx==33)&&val==1)return -EBADMSG;
  /* ERASE_GROUP_DEF and BUS_WIDTH are volatile. Never switch to a boot/RPMB
   * partition or modify boot config. Only restore user partition preserving bits. */
  if(!(part&7)&&((idx==175&&val==1)||(idx==183&&val==0)||(idx==185&&val==0)))return 0;
  if(idx==179&&ext_seen&&val==(part&~7))return 0;
  return -EPERM;
 }
 default:return -EROFS;
 }
}
#endif
