/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_USER_LAYOUT_H
#define PD10_USER_LAYOUT_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "../module/pd10-emmc-state.h"

/* Stock Linux exposes a disk whose LBA 0 is the MBR. Mainline exposes the
 * physical eMMC USER area. These are different address spaces. The MT6575
 * BSP subtracts BOOT1 + BOOT2 + RPMB (+ GP, unsupported here) from the legacy
 * linear MBR address. Never subtract the MBR address itself from a flash
 * address and call the result an EMMC_USER offset. */
#define PD10_MBR_LINEAR_BYTES UINT32_C(0x600000)
#define PD10_STOCK_SYSTEM_LBA UINT32_C(96032)
#define PD10_STOCK_EBR2_LBA UINT32_C(96000)
struct pd10_user_layout {
 uint32_t raw_sectors, boot_bytes, rpmb_bytes, mbr_lba, generation;
};

/* Strictly consume the read-only, kernel-produced emmc_layout ABI. Its
 * redundant arithmetic protects against an old/mismatched host module. */
static inline int pd10_parse_user_layout(const char *text, struct pd10_user_layout *out)
{
 static const char *const keys[]={"valid","raw_sectors","boot_bytes","rpmb_bytes",
  "gp0_mult","gp1_mult","gp2_mult","gp3_mult","mbr_lba","user_partition","generation"};
 uint32_t values[11]={0}, seen=0; char buf[512], *save=NULL, *word;
 uint64_t non_user;
 if(!text || strlen(text)>=sizeof buf) return -1;
 strcpy(buf,text);
 for(word=strtok_r(buf," \t\r\n",&save);word;word=strtok_r(NULL," \t\r\n",&save)) {
  char *eq=strchr(word,'='), *end; unsigned long long value; unsigned i;
  if(!eq || eq==word || !eq[1]) return -1;
  *eq++=0;
  for(i=0;i<11 && strcmp(word,keys[i]);i++) {}
  if(i==11 || (seen&(1U<<i))) return -1;
  if(strspn(eq,"0123456789")!=strlen(eq)) return -1;
  errno=0;value=strtoull(eq,&end,10);
  if(errno || *end || value>UINT32_MAX) return -1;
  values[i]=(uint32_t)value;seen|=1U<<i;
 }
 if(seen!=0x7ffU || values[0]!=1 || !pd10_emmc_capacity_ok(values[1]) ||
    values[9] || !values[10] || !values[2] || values[2]%131072U || values[3]%131072U ||
    values[4] || values[5] || values[6] || values[7]) return -1;
 non_user=2ULL*values[2]+values[3];
 if(non_user>PD10_MBR_LINEAR_BYTES ||
    values[8]!=(PD10_MBR_LINEAR_BYTES-non_user)/512 ||
    (uint64_t)values[8]+PD10_STOCK_SYSTEM_LBA+PD10_SYSTEM_SECTORS>values[1]) return -1;
 out->raw_sectors=values[1];out->boot_bytes=values[2];out->rpmb_bytes=values[3];
 out->mbr_lba=values[8];out->generation=values[10];return 0;
}
static inline uint64_t pd10_system_raw_offset(const struct pd10_user_layout *l)
{ return ((uint64_t)l->mbr_lba+PD10_STOCK_SYSTEM_LBA)*512; }
#endif
