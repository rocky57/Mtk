/* SPDX-License-Identifier: GPL-2.0-only */
/* Execute the real stage0's physical reads on a sparse regular-file fixture. */
#define main pd10_stage_program_main
#include "stage.c"
#undef main
#include <assert.h>
int main(void)
{
 unsigned char previous[1024]={0};
 previous[56]=0x53;previous[57]=0xef;put32(previous+24,2);
 put32(previous+4,STATE_LIMIT/4096);put32(previous+92,4);
 put32(previous+96,0x42);put32(previous+100,3);
 memcpy(previous+120,"PD10_STATE",10);
 char ids[66];memset(ids,'1',64);ids[64]='\n';ids[65]=0;
 FILE *list=fmemopen(ids,65,"r");assert(list);
 assert(!previous_state(list,previous));
 memset(previous+104,0x11,16);rewind(list);assert(previous_state(list,previous));
 previous[56]=0;rewind(list);assert(!previous_state(list,previous));
 previous[56]=0x53;ids[4]='z';rewind(list);assert(!previous_state(list,previous));
 fclose(list);
 const char *tmpdir=getenv("TMPDIR");
 if(!tmpdir||!*tmpdir)tmpdir="/tmp";
 char name[4096];
 int len=snprintf(name,sizeof name,"%s/pd10-raw-layout-XXXXXX",tmpdir);
 if(len<0||(size_t)len>=sizeof name){fprintf(stderr,"stage-layout TMPDIR too long\n");return 1;}
 int fd=mkstemp(name);if(fd<0){perror("stage-layout mkstemp");return 1;}unlink(name);
 struct pd10_user_layout l={.raw_sectors=7634944,.boot_bytes=1048576,
  .rpmb_bytes=131072,.mbr_lba=7936,.generation=1};
 unsigned char mbr[512]={0},ebr[512]={0},sb[96]={0};
 mbr[510]=ebr[510]=0x55;mbr[511]=ebr[511]=0xaa;
 mbr[450]=5;put32(mbr+454,32);
 ebr[450]=0x83;put32(ebr+454,32);put32(ebr+458,PD10_SYSTEM_SECTORS);
 memcpy(sb,"hsqs",4);sb[28]=4;sb[40]=96;
 assert(!ftruncate(fd,((off_t)l.mbr_lba+PD10_STOCK_SYSTEM_LBA+1)*512));
 assert(!exact_write(fd,mbr,sizeof mbr,(off_t)l.mbr_lba*512));
 assert(!exact_write(fd,ebr,sizeof ebr,((off_t)l.mbr_lba+PD10_STOCK_EBR2_LBA)*512));
 assert(!exact_write(fd,sb,sizeof sb,(off_t)pd10_system_raw_offset(&l)));
 assert(!verify_partition_layout(fd,&l));
 assert(!read_system(fd,(uint64_t)l.raw_sectors*512,&l));
 /* The old rootfs offset and a different plausible RPMB mapping fail. */
 struct pd10_user_layout bad=l;bad.mbr_lba=0;
 assert(verify_partition_layout(fd,&bad));
 bad=l;bad.mbr_lba=8192;assert(verify_partition_layout(fd,&bad));
 /* A plausible MBR alone is insufficient: ANDROID's EBR extent must match. */
 put32(ebr+458,PD10_SYSTEM_SECTORS+1);
 assert(!exact_write(fd,ebr,sizeof ebr,((off_t)l.mbr_lba+PD10_STOCK_EBR2_LBA)*512));
 assert(verify_partition_layout(fd,&l));
 put32(ebr+458,PD10_SYSTEM_SECTORS);ebr[511]=0;
 assert(!exact_write(fd,ebr,sizeof ebr,((off_t)l.mbr_lba+PD10_STOCK_EBR2_LBA)*512));
 assert(verify_partition_layout(fd,&l));
 close(fd);
 puts("PASS: actual stage0 reads MBR, EBR2 and SYSTEM at translated raw LBAs; wrong base/extent/signature rejected");
 return 0;
}
