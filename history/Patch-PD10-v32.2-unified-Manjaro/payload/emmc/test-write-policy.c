#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "../module/pd10-emmc-state.h"
int main(void){
 unsigned long checks=0;
 /* Exhaustively compare boundary and size/direction/capability combinations
  * against independent 64-bit arithmetic; no accesses to real devices. */
 unsigned int starts[]={0,1,96031,96032,PD10_SCRATCH_SECTOR-32,PD10_SCRATCH_SECTOR-1,
   PD10_SCRATCH_SECTOR,PD10_SCRATCH_SECTOR+1,PD10_SCRATCH_SECTOR+7,PD10_SCRATCH_SECTOR+8,
   PD10_STATE_SECTOR-1,PD10_STATE_SECTOR,PD10_STATE_SECTOR+1,PD10_END_SECTOR-33,
   PD10_END_SECTOR-32,PD10_END_SECTOR-1,PD10_END_SECTOR,UINT32_MAX};
 unsigned int caps[]={0,7606528,7634944,7634945};
 unsigned int sizes[]={0,256,512,4096};
 for(unsigned a=0;a<sizeof(starts)/sizeof(starts[0]);a++)for(unsigned n=0;n<34;n++)
 for(unsigned op=0;op<64;op++)for(unsigned c=0;c<sizeof(caps)/sizeof(caps[0]);c++)
 for(unsigned b=0;b<sizeof(sizes)/sizeof(sizes[0]);b++)for(unsigned flags=0;flags<32;flags++){
  uint64_t end=(uint64_t)starts[a]+n;
  int valid_range=(starts[a]>=358176&&end<=358184)||(starts[a]>=360224&&end<=1144608);
  int valid=(flags&15)==15 && (caps[c]==7606528||caps[c]==7634944) && sizes[b]==512 && n>0&&n<=32 &&
   ((op==24&&n==1)||(op==25&&n>1&&(flags&16)))&&valid_range;
  assert(!!pd10_emmc_write_ok(flags&1,flags&2,flags&4,flags&8,caps[c],op,starts[a],sizes[b],n,flags&16)==!!valid);checks++;
 }
 printf("PASS: %lu combinations of write bounds, opcode, block size, DMA, cache, card and authorization\n",checks);return 0;
}
