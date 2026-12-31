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
 {
  /* Kernel 5s orderly / 8s force POWER hold policy (must ignore boot-held key until released). */
  struct pd10_pwrkey_hold h={0};
  assert(pd10_pwrkey_hold_update(&h,1,1000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,9000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,0,9100)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,10000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,14999)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,15000)==PD10_PWRKEY_HOLD_ORDERLY_OFF);
  assert(pd10_pwrkey_hold_update(&h,1,15500)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,17999)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,18000)==PD10_PWRKEY_HOLD_FORCE_OFF);
  assert(pd10_pwrkey_hold_update(&h,1,20000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,0,21000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,1,22000)==PD10_PWRKEY_HOLD_NONE);
  assert(pd10_pwrkey_hold_update(&h,0,24000)==PD10_PWRKEY_HOLD_NONE);
 }
 puts("PASS: all 72 active-low keypad scan positions, final bank mask, PMIC power key and 5s/8s hold policy");return 0;
}
