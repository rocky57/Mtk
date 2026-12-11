#include <assert.h>
#include "../module/pd10-extra-policy.h"
int main(void){
 unsigned int idx,val,acc,cs;
 for(idx=0;idx<256;idx++)for(val=0;val<256;val++)for(acc=0;acc<4;acc++)for(cs=0;cs<4;cs++){
  u32 arg=(acc<<24)|(idx<<16)|(val<<8)|cs;
  bool expected=acc==3&&idx==183&&(val==1||val==2)&&cs==1;
  assert(pd10_emmc_wide_ok(1,0,6,arg,0,0,1,0)==expected);
 }
 assert(!pd10_emmc_wide_ok(0,0,6,0x03b70101,0,0,1,0));
 assert(!pd10_emmc_wide_ok(1,1,6,0x03b70101,0,0,1,0));
 assert(!pd10_emmc_wide_ok(1,0,6,0x03b70101,1,0,1,0));
 assert(!pd10_emmc_wide_ok(1,0,6,0x03b70101,0,1,1,0));
 assert(!pd10_emmc_wide_ok(1,0,6,0x03b70101,0,0,0,0));
 assert(!pd10_emmc_wide_ok(1,0,6,0x03b70101,0,0,1,1));
 assert(!pd10_emmc_wide_ok(1,0,24,0x03b70101,0,0,1,0));
}
