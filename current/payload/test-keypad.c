#include <assert.h>
#include <stdio.h>
#include "module/pd10-keypad-policy.h"
int main(void){
 unsigned int keys=0;
 for(unsigned int b=0;b<PD10_KPD_BANKS;b++){
  unsigned int m=pd10_kpd_mask(b);
  for(unsigned int k=0;k<16;k++)if(m&(1U<<k)){
   assert(!pd10_kpd_pressed(m,k));assert(pd10_kpd_pressed(m&~(1U<<k),k));keys++;
  }
 }
 assert(keys==72);assert(pd10_kpd_mask(5)==0);
 for(unsigned int status=0;status<256;status++)assert(pd10_powerkey_pressed(status)==!(status&8));
 puts("PASS: all 72 active-low keypad scan positions, final bank mask and PMIC power key");return 0;
}
