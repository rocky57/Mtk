#include <assert.h>
#include <stdio.h>
#include "module/pd10-i2c-read-policy.h"
int main(void){
 unsigned int a,r,n,total=0,allowed=0;
 for(a=0;a<128;a++)for(r=0;r<256;r++)for(n=0;n<10;n++){
  int expected=(a==0x36&&n==1&&(r==0||r==1||r==2||r==7||r==8||r==9||r==14||r==15||r==16))||(a==0x18&&((n==1&&(r==0||r==15||r==17))||(n==6&&r==2)));
  assert(!!pd10_aux_read_ok(a,r,n)==!!expected);total++;allowed+=expected;
 }
 for(a=0;a<256;a++)for(r=0;r<256;r++){
  assert(!!pd10_bma_mode_ok(0x18,0x11,3,a,r)==(!((a^r)&~0xc0U)&&((r&0xc0U)!=0xc0U)));
  assert(!pd10_bma_mode_ok(0x36,0x11,3,a,r));
  assert(!pd10_bma_mode_ok(0x18,0x10,3,a,r));
  assert(!pd10_bma_mode_ok(0x18,0x11,2,a,r));
 }
 puts("PASS: BMA250 mode-only policy; all charger writes blocked");
 assert(allowed==13);printf("PASS: auxiliary I2C register/length policy %u combinations, %u allowed\n",total,allowed);return 0;
}
