#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "../module/pd10-emmc-state.h"
int main(void){
 unsigned long checks=0;
 /* Exhaustively compare boundary and size/direction/capability combinations
  * against independent 64-bit arithmetic; no accesses to real devices. */
 unsigned int bases[]={0,7936,8192,12288,12289,UINT32_MAX};
 unsigned int caps[]={0,7606528,7634944,7634945};
 unsigned int sizes[]={0,256,512,4096};
 for(unsigned base=0;base<sizeof(bases)/sizeof(bases[0]);base++){
 unsigned int mbr=bases[base];
 uint64_t scratch=(uint64_t)mbr+358176U,state=(uint64_t)mbr+360224U,last=(uint64_t)mbr+1144608U;
 unsigned int starts[]={0,1,96031,96032,358176,360224,1144608,
   (unsigned)scratch-32,(unsigned)scratch-1,(unsigned)scratch,(unsigned)scratch+1,
   (unsigned)scratch+7,(unsigned)scratch+8,(unsigned)state-1,(unsigned)state,
   (unsigned)state+1,(unsigned)last-33,(unsigned)last-32,(unsigned)last-1,(unsigned)last,UINT32_MAX};
 for(unsigned a=0;a<sizeof(starts)/sizeof(starts[0]);a++)for(unsigned n=0;n<34;n++)
 for(unsigned op=0;op<64;op++)for(unsigned c=0;c<sizeof(caps)/sizeof(caps[0]);c++)
 for(unsigned b=0;b<sizeof(sizes)/sizeof(sizes[0]);b++)for(unsigned flags=0;flags<32;flags++){
  uint64_t end=(uint64_t)starts[a]+n;
  int valid_range=(starts[a]>=scratch&&end<=scratch+8)||(starts[a]>=state&&end<=last);
  int valid=(flags&15)==15 && caps[c]==7634944 && mbr<=12288 && last<=caps[c] && sizes[b]==512 && n>0&&n<=32 &&
   ((op==24&&n==1)||(op==25&&n>1&&((flags&16)||n<=16)))&&valid_range;
  assert(!!pd10_emmc_write_ok_at(flags&1,flags&2,flags&4,flags&8,caps[c],op,starts[a],sizes[b],n,flags&16,mbr)==!!valid);checks++;
 }
 }
 /* Old logical locations fall inside the immutable SYSTEM in a shifted
  * raw USER disk and must not regain authorization through compatibility. */
 assert(!pd10_emmc_write_ok_at(1,1,1,1,7634944,24,358176,512,1,0,8192));
 assert(!pd10_emmc_write_ok_at(1,1,1,1,7634944,24,360224,512,1,0,8192));
 /* Exhaustively check isolated RECOVERY partition gate (rel 28416..40704). */
 for(unsigned base=0;base<sizeof(bases)/sizeof(bases[0]);base++){
  unsigned int mbr=bases[base];
  uint64_t rstart=(uint64_t)mbr+28416U,rend=(uint64_t)mbr+40704U;
  unsigned int rstarts[]={0,1,16128,28415,28416,40703,40704,96032,
    (unsigned)rstart-32,(unsigned)rstart-1,(unsigned)rstart,(unsigned)rstart+1,
    (unsigned)rend-33,(unsigned)rend-32,(unsigned)rend-1,(unsigned)rend,UINT32_MAX};
  for(unsigned a=0;a<sizeof(rstarts)/sizeof(rstarts[0]);a++)for(unsigned n=0;n<34;n++)
  for(unsigned op=23;op<27;op++)for(unsigned c=0;c<sizeof(caps)/sizeof(caps[0]);c++)
  for(unsigned flags=0;flags<32;flags++){
   uint64_t end=(uint64_t)rstarts[a]+n;
   int valid_range=rstarts[a]>=rstart&&end<=rend;
   int valid=(flags&15)==15 && caps[c]==7634944 && mbr<=12288 && rend<=caps[c] && n>0&&n<=32 &&
    ((op==24&&n==1)||(op==25&&n>1&&((flags&16)||n<=16)))&&valid_range;
   assert(!!pd10_emmc_recovery_write_ok_at(flags&1,flags&2,flags&4,flags&8,caps[c],op,rstarts[a],512,n,flags&16,mbr)==!!valid);checks++;
  }
 }
 /* Must never allow BOOTIMG (mbr+28415), unshifted logical 28416, or locked gate. */
 assert(!pd10_emmc_recovery_write_ok_at(0,1,1,1,7634944,24,7936+28416,512,1,0,7936));
 assert(!pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,24,7936+28415,512,1,0,7936));
 assert(!pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,24,7936+40704,512,1,0,7936));
 assert(!pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,24,28416,512,1,0,7936));
 assert(pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,24,7936+28416,512,1,0,7936));
 assert(pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,24,7936+40703,512,1,0,7936));
 assert(pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,25,7936+28416,512,16,0,7936));
 assert(!pd10_emmc_recovery_write_ok_at(1,1,1,1,7634944,25,7936+28416,512,17,0,7936));
 assert(!pd10_emmc_recovery_write_ok_at(0,1,1,1,7634944,25,7936+28416,512,16,0,7936));
 printf("PASS: %lu combinations of dynamic raw-sector mapping, write bounds, RECOVERY OTA gate, opcode, size, DMA, cache, card and authorization\n",checks);return 0;
}
