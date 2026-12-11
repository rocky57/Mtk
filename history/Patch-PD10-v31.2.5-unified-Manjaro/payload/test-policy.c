#include <assert.h>
#include <stdio.h>
#include "module/pd10-extra-policy.h"
#define SWITCH(i,v) ((3U<<24)|((i)<<16)|((v)<<8)|1U)
#define W52(f,a,v) ((1U<<31)|((f)<<28)|((a)<<9)|(v))
int main(void)
{
 unsigned int op,idx,val,fn,part;
 unsigned long checks=0;
 for(op=0;op<64;op++)for(part=0;part<256;part++){
  assert(pd10_extra_policy(false,op,0,true,true,true,part)<0);
  assert(pd10_extra_policy(true,op,0,true,true,true,part)<0);
  checks+=2;
 }
 for(idx=0;idx<256;idx++)for(val=0;val<256;val++){
  bool want_user=(idx==175&&val==1)||(idx==183&&val==0)||(idx==185&&val==0)||(idx==179&&val==0x48);
  bool want_other=(idx==179&&val==0x48);
  assert((pd10_extra_policy(false,6,SWITCH(idx,val),false,false,true,0x48)==0)==want_user);
  assert((pd10_extra_policy(false,6,SWITCH(idx,val),false,false,true,0x4b)==0)==want_other);
  assert(pd10_extra_policy(false,6,SWITCH(idx,val)&~1U,false,false,true,0x48)<0);
  assert(pd10_extra_policy(false,6,SWITCH(idx,val),false,false,false,0x48)<0);
  checks+=4;
 }
 assert(SWITCH(175,1)==0x03af0101U);
 assert(pd10_extra_policy(false,6,SWITCH(175,1),false,false,true,0)==0);
 for(idx=0;idx<256;idx++)if(idx!=1){
  assert(pd10_extra_policy(false,6,(SWITCH(175,1)&~255U)|idx,false,false,true,0)<0);checks++;
 }
 assert(pd10_extra_policy(false,6,SWITCH(161,1),false,false,true,0)==-EBADMSG);
 assert(pd10_extra_policy(false,6,SWITCH(33,1),false,false,true,0)==-EBADMSG);
 assert(pd10_extra_policy(false,6,SWITCH(179,0),false,false,false,0)<0);
 assert(pd10_extra_policy(false,6,SWITCH(179,1),false,false,true,0)<0);
 for(part=0;part<256;part++){
  assert((pd10_extra_policy(false,17,0,true,false,true,part)==0)==!(part&7));
  assert(pd10_extra_policy(false,17,0,true,false,false,part)<0);
  assert((pd10_extra_policy(false,18,0,true,false,true,part)==0)==!(part&7));
  assert(pd10_extra_policy(false,18,0,true,false,false,part)<0);
  assert(pd10_extra_policy(false,18,0,false,false,true,part)<0);
  assert((pd10_extra_policy(false,12,0,false,false,true,part)==0)==!(part&7));
  assert(pd10_extra_policy(false,12,0,true,false,true,part)<0);
  checks+=7;
 }
 for(fn=0;fn<8;fn++)for(idx=0;idx<0x800;idx++){
  bool want=!fn && (idx==6||(idx>=0x10&&idx<=0x710&&(idx&255)==0x10)||(idx>=0x11&&idx<=0x711&&(idx&255)==0x11));
  assert((pd10_extra_policy(true,52,W52(fn,idx,8),false,false,false,0)==0)==want);
  checks++;
 }
 assert(pd10_extra_policy(true,52,W52(0,7,2),false,false,false,0)==0);
 assert(pd10_extra_policy(true,52,W52(0,2,1),false,false,false,0)<0);
 assert(pd10_extra_policy(true,52,W52(0,2,2),false,false,false,0)==0);
 assert(pd10_extra_policy(true,52,W52(0,2,0),false,false,false,0)==0);
 assert(pd10_extra_policy(true,53,0x94000804U,true,true,false,0)==0);
 assert(pd10_extra_policy(false,53,0x94000804U,true,true,true,0)<0);
 for(idx=0;idx<32;idx++){
  u32 a=0x94000804U^(1U<<idx);
  bool want=a==PD10_FW_REGARG(PD10_FW_WHCR)||a==PD10_FW_REGARG(PD10_FW_WHIER);
  assert((pd10_extra_policy(true,53,a,true,true,false,0)==0)==want);
 }
 assert(pd10_extra_policy(true,52,W52(0,4,1),false,false,false,0)<0);
 assert(pd10_extra_policy(true,53,1U<<31,true,false,false,0)<0);
 assert(pd10_extra_policy(true,53,0,true,false,false,0)==0);
 assert(pd10_extra_policy(false,24,0,true,false,true,0)<0);
 assert(pd10_extra_policy(false,38,0,false,false,true,0)<0);
 printf("PASS: %lu exhaustive request-policy cases plus explicit checks\n",checks);
 return 0;
}
