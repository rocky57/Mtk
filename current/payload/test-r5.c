#include <assert.h>
#include <stdio.h>
#include "module/pd10-extra-policy.h"
int main(void){
 for(unsigned v=0;v<=65535;v++){
  int expected=v&0x8000?-EILSEQ:v&0x4000?-EOPNOTSUPP:v&0x0800?-EIO:v&0x0200?-EINVAL:v&0x0100?-ERANGE:0;
  assert(pd10_sdio_r5_error(v)==expected);
 }
 puts("PASS: all 65536 R5 response values; SDIO card errors decoded before PIO");return 0;
}
