#include <assert.h>
#include <stdio.h>
#include "module/pd10-dma-policy.h"
int main(void){
 unsigned int n,op,sdio;
 for(n=0;n<=20000;n++)for(op=0;op<64;op++)for(sdio=0;sdio<2;sdio++){
  int ok=n>=256&&n<=16384&&!(n&3)&&(sdio?op==53:(((op==17||op==24)&&n==512)||((op==18||op==25)&&n>=1024&&!(n&511))));
  assert(!!pd10_dma_eligible(op,n,sdio)==!!ok);
  if(ok){unsigned int ctrl=pd10_dma_ctrl(n);assert((ctrl>>16)==n);assert((ctrl&0xffff)==(1U<<10));}
 }
 puts("PASS: MT6575 DMA lengths, command limits, basic-mode control bits");return 0;
}
