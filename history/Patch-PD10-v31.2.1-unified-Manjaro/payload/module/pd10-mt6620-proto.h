/* SPDX-License-Identifier: GPL-2.0-only */
/* MT6620 ROM init protocol. Field layout independently implemented from
 * the MediaTek GPL reference and confirmed in this board's stock wlan.ko.
 * Only the recovered, non-E6 image and RAM boot commands are accepted. */
#ifndef PD10_MT6620_PROTO_H
#define PD10_MT6620_PROTO_H
#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef uint32_t u32;
typedef uint8_t u8;
#endif
#define PD10_FW_BASE 0x10008000U
#define PD10_FW_SIZE 159280U
#define PD10_FW_CHUNK 2048U
#define PD10_FW_BLOCK 256U
#define PD10_FW_WIRE 2304U
#define PD10_FW_MODE 0x80000001U
#define PD10_FW_WHLPCR 0x04U
#define PD10_FW_WHCR 0x0cU
#define PD10_FW_WHIER 0x14U
#define PD10_FW_WTDR0 0x28U
#define PD10_FW_WRDR0 0x30U
#define PD10_FW_WRPLR 0x48U
#define PD10_FW_REGARG(reg) (0x94000004U|((reg)<<9))
#define PD10_FW_PORTARG 0x90005000U
#define PD10_FW_PORTBLKARG 0x98005000U
static inline u32 pd10_fw_get32(const u8 *p)
{ return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24); }
static inline void pd10_fw_put32(u8 *p,u32 v)
{p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static inline u32 pd10_fw_crc(const u8 *p,unsigned int n)
{
 u32 c=~0U;unsigned int j;
 while(n--){c^=*p++;for(j=0;j<8;j++)c=(c>>1)^((0U-(c&1U))&0xedb88320U);}
 return ~c;
}
static inline unsigned int pd10_fw_chunk_len(unsigned int off)
{
 unsigned int n;
 if(off>=PD10_FW_SIZE || off%PD10_FW_CHUNK)return 0;
 n=PD10_FW_SIZE-off;return n>PD10_FW_CHUNK?PD10_FW_CHUNK:n;
}
static inline unsigned int pd10_fw_pad(unsigned int n)
{ return n>=PD10_FW_BLOCK ? (n+PD10_FW_BLOCK-1)&~(PD10_FW_BLOCK-1) : (n+3)&~3U; }
static inline unsigned int pd10_fw_download(u8 *p,const u8 *src,unsigned int off,u8 seq)
{
 unsigned int n=pd10_fw_chunk_len(off),len;
 if(!n||seq!=off/PD10_FW_CHUNK+1)return 0;
 len=pd10_fw_pad(n+24);memset(p,0,len);
 pd10_fw_put32(p,n+24);p[4]=1;p[5]=seq;
 pd10_fw_put32(p+8,PD10_FW_BASE+off);pd10_fw_put32(p+12,n);
 pd10_fw_put32(p+16,pd10_fw_crc(src,n));pd10_fw_put32(p+20,PD10_FW_MODE);
 memcpy(p+24,src,n);return len;
}
static inline unsigned int pd10_fw_start(u8 *p,u8 seq)
{if(seq!=(PD10_FW_SIZE+PD10_FW_CHUNK-1)/PD10_FW_CHUNK+1)return 0;memset(p,0,16);p[0]=16;p[4]=2;p[5]=seq;return 16;}
static inline bool pd10_fw_ack_ok(const u8 *p,unsigned int n,u8 seq)
{return n==8&&p[0]==8&&!p[1]&&p[2]==1&&p[3]==seq&&!p[4];}
static inline bool pd10_fw_write_arg(u32 arg)
{
 /* One fixed-address FIFO transfer per packet, not split writes. */
 return arg==PD10_FW_REGARG(PD10_FW_WHLPCR)||arg==PD10_FW_REGARG(PD10_FW_WHCR)||
  arg==PD10_FW_REGARG(PD10_FW_WHIER)||arg==(PD10_FW_PORTARG|16U)||
  arg==(PD10_FW_PORTBLKARG|9U)||arg==(PD10_FW_PORTBLKARG|7U);
}
static inline bool pd10_fw_wire_ok(u32 arg,const u8 *p,unsigned int n,unsigned int block,unsigned int count)
{
 unsigned int len,off,chunk,i;u32 v;
 if(!pd10_fw_write_arg(arg)||!n||n>PD10_FW_WIRE||!block||block>512||!count||count>9||block*count!=n)return false;
 if(arg==PD10_FW_REGARG(PD10_FW_WHLPCR)||arg==PD10_FW_REGARG(PD10_FW_WHCR)||arg==PD10_FW_REGARG(PD10_FW_WHIER)){
  if(n!=4||block!=4||count!=1)return false;
  v=pd10_fw_get32(p);
  if(arg==PD10_FW_REGARG(PD10_FW_WHLPCR))return v==0x100||v==0x200||v==2;
  if(arg==PD10_FW_REGARG(PD10_FW_WHCR))return (v&~7U)==0;
  return v==0xffffff0fU;
 }
 if(n<8)return false;
 len=p[0]|((unsigned int)p[1]<<8);
 if(p[2]||p[3]||!p[5]||p[6]||p[7])return false;
 if(arg==(PD10_FW_PORTARG|16U))return n==16&&block==16&&count==1&&len==16&&p[4]==2&&p[5]==(PD10_FW_SIZE+PD10_FW_CHUNK-1)/PD10_FW_CHUNK+1&&!pd10_fw_get32(p+8)&&!pd10_fw_get32(p+12);
 if(n<24||block!=PD10_FW_BLOCK||count!=(arg&511U)||p[4]!=1)return false;
 v=pd10_fw_get32(p+8);if(v<PD10_FW_BASE)return false;off=v-PD10_FW_BASE;
 chunk=pd10_fw_chunk_len(off);if(!chunk||p[5]!=off/PD10_FW_CHUNK+1||pd10_fw_get32(p+12)!=chunk||len!=chunk+24||n!=pd10_fw_pad(len))return false;
 if(pd10_fw_get32(p+20)!=PD10_FW_MODE||pd10_fw_get32(p+16)!=pd10_fw_crc(p+24,chunk))return false;
 for(i=len;i<n;i++)if(p[i])return false;
 return true;
}
#endif
