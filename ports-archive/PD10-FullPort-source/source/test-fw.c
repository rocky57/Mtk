#include <assert.h>
#include <stdio.h>
#include "module/pd10-extra-policy.h"
#include "module/pd10-fw-generated.h"
int main(void)
{
 unsigned int off,n,len,count,i,checks=0,seq=1;u32 arg;u8 p[PD10_FW_WIRE],q[PD10_FW_WIRE],ack[8]={8,0,1,1,0,0,0,0};
 assert(sizeof(pd10_stock_fw)==PD10_FW_SIZE);
 assert(pd10_fw_crc((const u8*)"123456789",9)==0xcbf43926U);
 for(off=0;off<PD10_FW_SIZE;off+=n,seq++){
  n=pd10_fw_chunk_len(off);len=pd10_fw_download(p,pd10_stock_fw+off,off,seq);count=len/256;arg=PD10_FW_PORTBLKARG|count;
  assert(len==((off+n==PD10_FW_SIZE)?1792:2304));
  assert(pd10_extra_policy(true,53,arg,true,true,false,0)==0);
  assert(pd10_extra_policy(false,53,arg,true,true,true,0)<0);
  assert(pd10_fw_wire_ok(arg,p,len,256,count));
  assert(!memcmp(p+24,pd10_stock_fw+off,n));
  assert(pd10_fw_get32(p+8)==PD10_FW_BASE+off);
  assert(!pd10_fw_wire_ok(arg,p,len,256,count+1));
  /* Flip each byte of a header, sample of body, and padding to verify rejection.
   * Sequence number must match the firmware chunk offset. */
  for(i=0;i<24;i++){memcpy(q,p,len);q[i]^=1;assert(!pd10_fw_wire_ok(arg,q,len,256,count));checks++;}
  for(i=24;i<len;i+=31){memcpy(q,p,len);q[i]^=1;assert(!pd10_fw_wire_ok(arg,q,len,256,count));checks++;}
  ack[3]=seq;assert(pd10_fw_ack_ok(ack,8,seq));ack[4]=1;assert(!pd10_fw_ack_ok(ack,8,seq));ack[4]=0;
  assert(!pd10_fw_ack_ok(ack,8,seq+1));assert(!pd10_fw_ack_ok(ack,7,seq));checks+=4;
 }
 assert(off==PD10_FW_SIZE&&seq==79);
 assert(pd10_fw_start(p,seq)==16);
 assert(pd10_fw_wire_ok(PD10_FW_PORTARG|16,p,16,16,1));
 p[8]=1;assert(!pd10_fw_wire_ok(PD10_FW_PORTARG|16,p,16,16,1));
 assert(!pd10_fw_chunk_len(PD10_FW_SIZE)&&!pd10_fw_chunk_len(1));
 assert(pd10_fw_download(p,pd10_stock_fw,0,0)==0);
 for(i=0;i<65536;i++){
  pd10_fw_put32(p,i);
  assert(pd10_fw_wire_ok(PD10_FW_REGARG(PD10_FW_WHLPCR),p,4,4,1)==(i==2||i==0x100||i==0x200));
  assert(pd10_fw_wire_ok(PD10_FW_REGARG(PD10_FW_WHCR),p,4,4,1)==(i<=7));
  assert(!pd10_fw_wire_ok(PD10_FW_REGARG(PD10_FW_WHIER),p,4,4,1));checks+=3;
 }
 pd10_fw_put32(p,0xffffff0fU);assert(pd10_fw_wire_ok(PD10_FW_REGARG(PD10_FW_WHIER),p,4,4,1));
 for(i=0;i<32;i++){
  u32 a=(PD10_FW_PORTBLKARG|9U)^(1U<<i);
  assert(pd10_fw_write_arg(a)==(a==(PD10_FW_PORTBLKARG|7U)));
 }
 printf("PASS: all %u firmware packets, CRC32, padding, ACK sequence, exact register/port guards, %u negative checks\n",seq-1,checks);
 return 0;
}
