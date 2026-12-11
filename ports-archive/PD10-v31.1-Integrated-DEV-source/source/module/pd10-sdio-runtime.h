/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_SDIO_RUNTIME_H
#define PD10_SDIO_RUNTIME_H
/* MT6620 MCR_* from MediaTek's mt6620_reg.h, commit ebc1b2b.
 * Opt-in runtime transport for a native driver; never used by eMMC. */
#define PD10_SDIO_RUNTIME_MAX 16384U
static inline int pd10_sdio_runtime_ok(unsigned int op,unsigned int arg,int data,int write,unsigned int block,unsigned int count)
{
 unsigned int fn=(arg>>28)&7,addr=(arg>>9)&0x1ffff,cnt=arg&511,inc=(arg>>26)&1;
 if(op==52){
  if(data||write)return 0; /* CMD52 has no data phase. */
  if(!(arg>>31))return fn<=1;
  if(fn==0){
   /* CCCR IENx for function1 and master IRQ only. */
   if(addr==4)return (arg&255)==0||(arg&255)==1||(arg&255)==2||(arg&255)==3;
   return 0;
  }
  /* The vendor direct SDIO driver uses byte writes to WHLPCR high byte. */
  return fn==1&&(addr==4||addr==5);
 }
 if(op!=53||!data||fn!=1||!!(arg>>31)!=!!write||!block||block>512||!count||count>32||block*count>PD10_SDIO_RUNTIME_MAX)return 0;
 if(arg&(1U<<27)){if(cnt!=count)return 0;}else if(count!=1||block!=(cnt?cnt:512))return 0;
 if(write&&(addr==0x28||addr==0x2c))return !inc;
 if(!write&&(addr==0x30||addr==0x34))return !inc;
 /* Register accesses are single 32-bit transfers, not arbitrary bulk. */
 if(count!=1||block!=4||(addr&3)||addr>0x48)return 0;
 if(!write)return addr!=0x28&&addr!=0x2c;
 switch(addr){case 0x04:case 0x08:case 0x0c:case 0x10:case 0x14:case 0x1c:case 0x38:case 0x3c:return 1;default:return 0;}
}
#endif
