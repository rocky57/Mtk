/* SPDX-License-Identifier: GPL-2.0-only */
/* Host regression test. Compile alongside the headers with cc test-ta64.c. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "../module/pd10-sgx-uapi.h"
#include "sgx-ta.h"

int main(void)
{
 static uint32_t mem[TA_BYTES/4];
 const struct pd10_rect r={8,8,48,48,0xff00ff00};
 const uint32_t bases[]={0x400000,0x40f000,0xfff000,0x10000000-TA_BYTES};
 for(unsigned i=0;i<sizeof bases/sizeof *bases;i++){
  uint32_t va=bases[i];
  struct ta_program plan={4,0,4,512,4,va+TA_STATE_PDS,48,TA_MTE_WORDS,32,16,48};
  struct ta_packet a;
  struct ta_bindings b;
  assert(ta_pack(mem,sizeof mem,va,&r,1,&plan,true,&a));
  ta_stage_bindings(mem,&a,&plan);
  assert(!ta_check64(mem,TA_POOL,va,TA_BYTES,&b));
  assert(ta_check64(mem,TA_POOL-1,va,TA_BYTES,&b));
  assert(ta_check64(mem,TA_POOL,va,TA_BYTES-1,&b));
  const uint32_t offsets[]={TA_BINDINGS,TA_BINDINGS+28,TA_DESCRIPTOR+8,
    a.first*4,TA_STREAM+12,TA_VERTEX_PDS,TA_STATE_DATA+20,TA_VERTICES,TA_INDICES};
  for(unsigned j=0;j<sizeof offsets/sizeof *offsets;j++){
   mem[offsets[j]/4]^=1;
   assert(ta_check64(mem,TA_POOL,va,TA_BYTES,&b));
   mem[offsets[j]/4]^=1;
  }
 }
 return 0;
}
