#include <assert.h>
#include <stdio.h>
#include "module/pd10-extra-policy.h"
#include "module/pd10-sdio-runtime.h"
#include "module/pd10-spk-policy.h"
int main(void){
 unsigned long checks=0;
 for(unsigned reg=0;reg<256;reg++)for(unsigned old=0;old<256;old++)for(unsigned new=0;new<256;new++){
  unsigned mask=0;switch(reg){case 0x15:mask=2;break;case 0x46:case 0x4c:mask=0x15;break;case 0x47:case 0x4d:mask=7;break;case 0x4b:case 0x51:mask=0x40;break;case 0x55:mask=12;break;}
  assert(!!pd10_spk_update_ok(reg,old,new)==!!(mask&&!( (old^new)&~mask)));checks++;
 }
 assert(pd10_sdio_runtime_ok(52,0x80000803,0,0,0,0)); /* master + F1 IRQ */
 assert(!pd10_sdio_runtime_ok(52,0x80000807,0,0,0,0));
 assert(pd10_sdio_runtime_ok(53,0x98005020,1,1,512,32)); /* TX F1 FIFO */
 assert(pd10_sdio_runtime_ok(53,0x18006020,1,0,512,32)); /* RX F1 FIFO */
 assert(!pd10_sdio_runtime_ok(53,0x9c005020,1,1,512,32)); /* increment FIFO */
 assert(!pd10_sdio_runtime_ok(53,0x98005021,1,1,512,33));
 assert(!pd10_sdio_runtime_ok(53,0xa8005020,1,1,512,32)); /* other function */
 assert(!pd10_sdio_runtime_ok(53,0x9800501f,1,1,512,32)); /* mismatched count */
 assert(!pd10_sdio_runtime_ok(53,0x98005020,1,0,512,32)); /* direction mismatch */
 assert(pd10_sdio_runtime_ok(53,0x94002804,1,1,4,1)); /* WHIER */
 assert(!pd10_sdio_runtime_ok(53,0x94009004,1,1,4,1)); /* WRPLR read-only */
 assert(!pd10_sdio_runtime_ok(53,0x9400a004,1,1,4,1)); /* not MCR */
 for(unsigned op=0;op<64;op++)assert(pd10_extra_policy(0,op,0,1,1,1,0)!=0);
 printf("PASS: %lu speaker mask cases, SDIO runtime bounds/IRQ and eMMC write rejection\n",checks);
 return 0;
}
