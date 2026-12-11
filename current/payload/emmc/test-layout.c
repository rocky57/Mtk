#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include "layout.h"
#define LAYOUT(rpmb,base,gp) "valid=1 raw_sectors=7634944 boot_bytes=1048576 rpmb_bytes=" rpmb " gp0_mult=" gp " gp1_mult=0 gp2_mult=0 gp3_mult=0 mbr_lba=" base " user_partition=0 generation=1\n"
int main(void)
{
 struct pd10_user_layout l;char text[512];
 /* Two real EXT_CSD possibilities intentionally give different raw LBAs.
  * No assumption about PD10's RPMB value is smuggled into the image. */
 assert(!pd10_parse_user_layout(LAYOUT("0","8192","0"),&l));
 assert(pd10_system_raw_offset(&l)==UINT64_C(0x032e4000));
 assert(!pd10_parse_user_layout(LAYOUT("131072","7936","0"),&l));
 assert(pd10_system_raw_offset(&l)==UINT64_C(0x032c4000));
 assert(pd10_parse_user_layout(LAYOUT("0","0","0"),&l));
 assert(pd10_parse_user_layout(LAYOUT("0","12288","0"),&l));
 assert(pd10_parse_user_layout(LAYOUT("0","8192","1"),&l));
 assert(pd10_parse_user_layout(LAYOUT("1","8192","0"),&l));
 assert(pd10_parse_user_layout("valid=0\n",&l));
 snprintf(text,sizeof text,"%s valid=1",LAYOUT("0","8192","0"));
 assert(pd10_parse_user_layout(text,&l));
 assert(pd10_parse_user_layout(LAYOUT("0","-8192","0"),&l));
 assert(pd10_parse_user_layout(LAYOUT("0","4294975488","0"),&l));
 strcpy(text,LAYOUT("0","8192","0"));
 strstr(text,"user_partition=0")[15]='1';assert(pd10_parse_user_layout(text,&l));
 strcpy(text,LAYOUT("0","8192","0"));
 strstr(text,"raw_sectors=7634944")[12]='1';assert(pd10_parse_user_layout(text,&l));
 puts("PASS: stock MBR-relative versus raw USER mapping, variable RPMB, invalid/stale/ambiguous geometry rejected");
 return 0;
}
