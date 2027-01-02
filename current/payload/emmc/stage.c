#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/fs.h>
#include <linux/loop.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <time.h>
#include "layout.h"
#define SECTOR UINT64_C(512)
#define SYSTEM_LIMIT (SECTOR*PD10_SYSTEM_SECTORS)
#define SQUASH_LIMIT (SECTOR*PD10_SQUASH_SECTORS)
#define SCRATCH_RELATIVE (SECTOR*PD10_SQUASH_SECTORS)
#define STATE_RELATIVE (SECTOR*(PD10_SQUASH_SECTORS+2048U))
#define STATE_LIMIT (SYSTEM_LIMIT-STATE_RELATIVE)
#define PROBE_BYTES (512U*PD10_PROBE_SECTORS)
static uint32_t le32(const unsigned char *p) {
 uint32_t v=0; for(unsigned i=0;i<4;i++) v|=(uint32_t)p[i]<<(8*i); return v;
}
static uint64_t le64(const unsigned char *p) {
 uint64_t v=0; for(unsigned i=0;i<8;i++) v|=(uint64_t)p[i]<<(8*i); return v;
}
static void put32(unsigned char *p,uint32_t v) { for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(v>>(8*i)); }
static int valid_super(const unsigned char *p, uint64_t total, uint64_t offset) {
 return offset<=total && SYSTEM_LIMIT<=total-offset && !memcmp(p,"hsqs",4) && p[28]==4 && p[29]==0 && p[30]==0 && p[31]==0 && le64(p+40)>=96 && le64(p+40)<=SQUASH_LIMIT;
}
static int valid_state(const unsigned char *p,const unsigned char *uuid) {
 /* ext4 magic, 4KiB block size, exact bounded size, journal, filetype,
  * no 64-bit/unknown incompat features; UUID ties state to this build. */
 uint32_t compat=le32(p+92),incompat=le32(p+96),ro_compat=le32(p+100);
 return p[56]==0x53&&p[57]==0xef&&le32(p+24)==2&&
  le32(p+4)==STATE_LIMIT/4096&&le32(p+0x150)==0&&
  (compat&4)&&(incompat&2)&&(incompat&0x40)&&!(incompat&~UINT32_C(0x46))&&
  !(ro_compat&~UINT32_C(0x7f))&&
  !memcmp(p+104,uuid,16)&&!memcmp(p+120,"PD10_STATE",10);
}
static int fail(const char *s) { perror(s); return 1; }
static int read_text(const char *path,char *buf,size_t cap) {
 FILE *f=fopen(path,"r");if(!f)return -1;
 if(!fgets(buf,(int)cap,f)){fclose(f);return -1;}
 if(!strchr(buf,'\n')&&!feof(f)){fclose(f);return -1;}
 buf[strcspn(buf,"\r\n")]=0;fclose(f);return 0;
}
static int disk_identity(int fd,uint64_t *total) {
 struct stat st; int logical=0; char sys[128],*resolved=NULL,*name,buf[64];int rc=-1;
 if(fstat(fd,&st)||!S_ISBLK(st.st_mode)||ioctl(fd,BLKGETSIZE64,total)||
    ioctl(fd,BLKSSZGET,&logical)||logical!=512||*total%512||*total/512>UINT32_MAX||
    !pd10_emmc_capacity_ok((unsigned int)(*total/512)))return -1;
 snprintf(sys,sizeof sys,"/sys/dev/block/%u:%u",major(st.st_rdev),minor(st.st_rdev));
 resolved=realpath(sys,NULL);if(!resolved)return -1;
 name=strrchr(resolved,'/');if(!name||!strstr(resolved,"/c1220000.mmc/"))goto done;
 name++;if(strncmp(name,"mmcblk",6)||!name[6]||strspn(name+6,"0123456789")!=strlen(name+6))goto done;
 snprintf(sys,sizeof sys,"/sys/dev/block/%u:%u/device/type",major(st.st_rdev),minor(st.st_rdev));
 if(read_text(sys,buf,sizeof buf)||strcmp(buf,"MMC"))goto done;
 snprintf(sys,sizeof sys,"/sys/dev/block/%u:%u/device/name",major(st.st_rdev),minor(st.st_rdev));
 if(read_text(sys,buf,sizeof buf)||strcmp(buf,"M4G1FB"))goto done;
 rc=0;
 done: free(resolved);return rc;
}
static int hexval(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static int marker_uuid(const char *marker,unsigned char *uuid) {
 if(strlen(marker)!=64)return -1;
 for(unsigned i=0;i<64;i++)if(hexval(marker[i])<0)return -1;
 for(unsigned i=0;i<16;i++)uuid[i]=(unsigned char)((hexval(marker[2*i])<<4)|hexval(marker[2*i+1]));
 return 0;
}
/* Only immutable stage0 supplies this file. Keep all geometry, feature,
 * label and exact UUID checks even when rolling forward from an older OTA. */
static int previous_state(FILE *file,const unsigned char *sb){
 char row[68];unsigned char id[16];int found=0,count=0;
 while(fgets(row,sizeof row,file)){
  if(++count>30||strlen(row)!=65||row[64]!='\n')return 0;
  row[64]=0;
  if(marker_uuid(row,id))return 0;
  if(valid_state(sb,id))found=1;
 }
 return found&&!ferror(file);
}
static int exact_read(int fd,void *buf,size_t n,off_t off) {
 ssize_t r;do{r=pread(fd,buf,n,off);}while(r<0&&errno==EINTR);
 if(r!=(ssize_t)n){if(r>=0)errno=EIO;return -1;}return 0;
}
static int read_layout(uint64_t total,struct pd10_user_layout *layout) {
 char line[512];
 const char *path="/sys/bus/platform/devices/c1220000.mmc/emmc_layout";
 if(read_text(path,line,sizeof line)){return fail("read EXT_CSD layout (requires v32.6 host)");}
 if(pd10_parse_user_layout(line,layout)||total/512!=layout->raw_sectors){
  fprintf(stderr,"Invalid EXT_CSD address mapping; no offset guessed and no write authorized\n");return 1;
 }
 fprintf(stderr,"eMMC layout: raw=%u sectors, one boot=%u bytes, RPMB=%u bytes, MBR raw LBA=%u, SYSTEM raw LBA=%" PRIu64 " (stock LBA=96032), generation=%u\n",
   layout->raw_sectors,layout->boot_bytes,layout->rpmb_bytes,layout->mbr_lba,
   pd10_system_raw_offset(layout)/512,layout->generation);
 return 0;
}
static int verify_partition_layout(int fd,const struct pd10_user_layout *layout) {
 unsigned char sector[512];
 if(exact_read(fd,sector,sizeof sector,(off_t)layout->mbr_lba*512))return fail("read physical MBR");
 if(sector[510]!=0x55||sector[511]!=0xaa||
    (sector[450]!=0x05&&sector[450]!=0x0f)||le32(sector+454)!=32){
  fprintf(stderr,"MBR signature/extended partition mismatch at raw LBA=%u; refusing unverified mapping\n",layout->mbr_lba);return 1;
 }
 if(exact_read(fd,sector,sizeof sector,((off_t)layout->mbr_lba+PD10_STOCK_EBR2_LBA)*512))return fail("read physical EBR2");
 if(sector[510]!=0x55||sector[511]!=0xaa||sector[450]!=0x83||
    le32(sector+454)!=32||le32(sector+458)!=PD10_SYSTEM_SECTORS){
  fprintf(stderr,"EBR2 ANDROID extent mismatch at raw LBA=%u; expected relative start=32 size=%u\n",layout->mbr_lba+PD10_STOCK_EBR2_LBA,PD10_SYSTEM_SECTORS);return 1;
 }
 return 0;
}
static int read_system(int fd,uint64_t total,const struct pd10_user_layout *layout) {
 unsigned char sb[96];uint64_t offset=pd10_system_raw_offset(layout);
 if(exact_read(fd,sb,sizeof sb,(off_t)offset))return fail("read physical SYSTEM superblock");
 if(!valid_super(sb,total,offset)){
  fprintf(stderr,"SYSTEM read succeeded at raw LBA=%" PRIu64 " but SquashFS v4 is absent/invalid (magic=%02x%02x%02x%02x). Check the original scatter target; clock tuning cannot repair an address mismatch.\n",offset/512,sb[0],sb[1],sb[2],sb[3]);return 1;
 }
 fprintf(stderr,"SYSTEM superblock: SquashFS v4, bytes=%" PRIu64 ", raw_offset=0x%08" PRIx64 "\n",le64(sb+40),offset);return 0;
}
static int exact_write(int fd,const void *buf,size_t n,off_t off) {
 ssize_t r;do{r=pwrite(fd,buf,n,off);}while(r<0&&errno==EINTR);
 if(r!=(ssize_t)n){if(r>=0)errno=EIO;return -1;}return fsync(fd);
}
/* Caller has verified disk, root ID, state UUID and scratch bounds. Real
 * hardware path uses O_DIRECT to avoid a page-cache false positive. */
static int probe_region(int fd,off_t off) {
 unsigned char old[PROBE_BYTES] __attribute__((aligned(4096)));
 unsigned char test[PROBE_BYTES] __attribute__((aligned(4096)));
 unsigned char got[PROBE_BYTES] __attribute__((aligned(4096)));
 if(exact_read(fd,old,sizeof old,off))return -1;
 for(unsigned i=0;i<sizeof test;i++)test[i]=old[i]^0x5a;
 if(exact_write(fd,test,512,off)||exact_read(fd,got,512,off)||memcmp(got,test,512)){errno=EIO;return -1;}
 for(unsigned i=0;i<sizeof test;i++)test[i]=old[i]^0xa5;
 if(exact_write(fd,test,sizeof test,off)||exact_read(fd,got,sizeof got,off)||memcmp(got,test,sizeof test)){errno=EIO;return -1;}
 if(exact_write(fd,old,sizeof old,off)||exact_read(fd,got,sizeof got,off)||memcmp(got,old,sizeof got)){errno=EIO;return -1;}
 return 0;
}
static int configure_loop(int fd,uint64_t offset,uint64_t limit,int readonly) {
 int ctl=-1,loop=-1,num,ro=-1,rc=1;char path[64];
 struct loop_config cfg={0};struct loop_info64 info={0};uint64_t size=0;
 ctl=open("/dev/loop-control",O_RDWR|O_CLOEXEC);if(ctl<0)return fail("open loop-control");
 num=ioctl(ctl,LOOP_CTL_GET_FREE);if(num<0){fail("allocate loop");goto done;}
 snprintf(path,sizeof path,"/dev/loop%d",num);loop=open(path,O_RDWR|O_CLOEXEC);if(loop<0){fail("open loop");goto done;}
 cfg.fd=(uint32_t)fd;cfg.info.lo_offset=offset;cfg.info.lo_sizelimit=limit;cfg.info.lo_flags=readonly?LO_FLAGS_READ_ONLY:0;
 if(ioctl(loop,LOOP_CONFIGURE,&cfg)){fail("configure bounded loop");goto done;}
 if(ioctl(loop,LOOP_GET_STATUS64,&info)||info.lo_offset!=offset||info.lo_sizelimit!=limit||
    !!(info.lo_flags&LO_FLAGS_READ_ONLY)!=readonly||ioctl(loop,BLKROGET,&ro)||ro!=readonly||
    ioctl(loop,BLKGETSIZE64,&size)||size!=limit){fprintf(stderr,"Loop verification failed\n");ioctl(loop,LOOP_CLR_FD,0);goto done;}
 puts(path);rc=0;
 done: if(loop>=0)close(loop);close(ctl);return rc;
}

#define CACHE_LIMIT (48U*1024U*1024U)
#define CACHE_RESERVE (96U*1024U)
static uint64_t cache_size(const unsigned char *sb, uint64_t available_kib) {
 uint64_t n=le64(sb+40);
 if(memcmp(sb,"hsqs",4)||sb[28]!=4||sb[29]||sb[30]||sb[31]||n<96||n>CACHE_LIMIT)return 0;
 n=(n+511)&~UINT64_C(511);
 return available_kib>=CACHE_RESERVE+n/1024+1?n:0;
}
static uint64_t available_memory(void) {
 FILE *f=fopen("/proc/meminfo","r");char line[256];unsigned long long n=0;
 if(!f)return 0;
 while(fgets(line,sizeof line,f))if(sscanf(line,"MemAvailable: %llu kB",&n)==1)break;
 fclose(f);return n;
}
static int cache_system(const char *dev) {
 int in=-1,out=-1,ro=0,rc=1;uint64_t total=0,n=0,done=0;
 unsigned char sb[96],*buf=NULL;struct stat st;struct loop_info64 info={0};
 struct timespec begin,now;char tmp[]="/pd10-cache/system-XXXXXX";
 if(strncmp(dev,"/dev/loop",9)||!dev[9]||strspn(dev+9,"0123456789")!=strlen(dev+9))return 1;
 in=open(dev,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(in<0)return fail("open SYSTEM cache source");
 if(fstat(in,&st)||!S_ISBLK(st.st_mode)||major(st.st_rdev)!=7||
    ioctl(in,BLKROGET,&ro)||ro!=1||ioctl(in,LOOP_GET_STATUS64,&info)||
    !(info.lo_flags&LO_FLAGS_READ_ONLY)||ioctl(in,BLKGETSIZE64,&total)||total!=SQUASH_LIMIT||
    exact_read(in,sb,sizeof sb,0))goto done;
 n=cache_size(sb,available_memory());if(!n){fprintf(stderr,"SYSTEM RAM cache skipped: size or memory budget\n");goto done;}
 buf=malloc(65536);if(!buf||clock_gettime(CLOCK_MONOTONIC,&begin))goto done;
 out=mkstemp(tmp);if(out<0)goto done;
 while(done<n){
  size_t chunk=(size_t)((n-done)>65536?65536:(n-done));
  if(clock_gettime(CLOCK_MONOTONIC,&now)||now.tv_sec-begin.tv_sec>=60||exact_read(in,buf,chunk,(off_t)done))goto done;
  size_t off=0;while(off<chunk){ssize_t z=write(out,buf+off,chunk-off);if(z<0&&errno==EINTR)continue;if(z<=0)goto done;off+=(size_t)z;}
  done+=chunk;
 }
 /* Reopen strictly read-only; the loop holds the unlinked tmpfs file. */
 close(out);out=open(tmp,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(out<0)goto done;
 rc=configure_loop(out,0,n,1);
 if(!rc)fprintf(stderr,"SYSTEM RAM cache ready bytes=%" PRIu64 "\n",n);
 done: if(out>=0)close(out);unlink(tmp);free(buf);close(in);
 if(rc)fprintf(stderr,"SYSTEM RAM cache unavailable, using verified eMMC loop\n");
 return rc;
}

static int attach(const char *dev,int state) {
 int fd=-1,rw=-1,rc=1,ro=0,activated=0;uint64_t total=0,system_offset=0;
 struct pd10_user_layout layout;
 unsigned char sb[1024],uuid[16];char marker[80];struct stat a,b;
 fd=open(dev,O_RDONLY|O_CLOEXEC);if(fd<0)return fail("open eMMC");
 if(disk_identity(fd,&total)){fprintf(stderr,"PD10 raw eMMC identity/capacity does not match\n");goto done;}
 if(ioctl(fd,BLKROGET,&ro)<0){fail("query eMMC read-only flag");goto done;}
 if(ro!=1){fprintf(stderr,"Expected verified read-only PD10 eMMC\n");goto done;}
 if(read_layout(total,&layout)||verify_partition_layout(fd,&layout))goto done;
 system_offset=pd10_system_raw_offset(&layout);
 if(!state){
  if(read_system(fd,total,&layout))goto done;
  rc=configure_loop(fd,system_offset,SQUASH_LIMIT,1);goto done;
 }
 /* stage0 already mounted SYSTEM and compared its exact build marker. */
 if(read_text("/pd10-system-id",marker,sizeof marker)||marker_uuid(marker,uuid)){
  fprintf(stderr,"STATE invalid boot identifier; no write attempted\n");goto done;
 }
 if(exact_read(fd,sb,sizeof sb,(off_t)(system_offset+STATE_RELATIVE+1024))){
  fail("STATE superblock read; no write attempted");goto done;
 }
 if(!valid_state(sb,uuid)){
  if(sb[56]!=0x53||sb[57]!=0xef){
   fprintf(stderr,"STATE missing ext4 magic; no write attempted\n");goto done;
  }
  if(!valid_state(sb,sb+104)){
   fprintf(stderr,"STATE invalid geometry, features or label; no write attempted\n");goto done;
  }
  fprintf(stderr,"STATE UUID differs from SYSTEM; prior ID=");
  for(int i=0;i<16;i++)fprintf(stderr,"%02x",(unsigned)sb[104+i]);
  fputc('\n',stderr);
  FILE *ids=fopen("/pd10-prior-state.ids","r");
  int matched=ids&&previous_state(ids,sb);
  if(ids)fclose(ids);
  if(!matched){
   fprintf(stderr,"STATE unlisted UUID; no write attempted\n");
   goto done;
  }
  fprintf(stderr,"STATE verified prior build; isolated settings migration\n");
  int flag=open("/pd10-previous",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
  if(flag<0){fail("mark previous state");goto done;}
  close(flag);
 }
 /* Only the tested boot device is made RW. Kernel CMD policy still rejects
  * writes outside scratch/STATE even for privileged raw I/O. */
 ro=0;if(ioctl(fd,BLKROSET,&ro)){fail("enable bounded eMMC writes");goto done;}activated=1;
 rw=open(dev,O_RDWR|O_CLOEXEC|O_DIRECT);
 if(rw<0||fstat(fd,&a)||fstat(rw,&b)||a.st_rdev!=b.st_rdev||disk_identity(rw,&total)||
    probe_region(rw,(off_t)(system_offset+SCRATCH_RELATIVE))){fail("eMMC direct scratch write/readback");goto done;}
 fprintf(stderr,"PASS: eMMC direct 512-byte + 4096-byte write/readback and scratch restored\n");
 close(rw);rw=open(dev,O_RDWR|O_CLOEXEC);
 if(rw<0||fstat(rw,&b)||a.st_rdev!=b.st_rdev){fail("open state backing device");goto done;}
 rc=configure_loop(rw,system_offset+STATE_RELATIVE,STATE_LIMIT,0);
 done: if(rw>=0)close(rw);if(rc&&activated){ro=1;if(ioctl(fd,BLKROSET,&ro))perror("restore eMMC RO");}close(fd);return rc;
}
static int enter_root(void) {
 if(getpid()!=1){errno=EPERM;return fail("switch requires PID1");}
 if(mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL))return fail("private mounts");
 const char *names[]={"dev","proc","sys"};char src[32],dst[64];
 for(unsigned i=0;i<3;i++){
  snprintf(src,sizeof src,"/%s",names[i]);snprintf(dst,sizeof dst,"/pd10-root/%s",names[i]);
  if(mount(src,dst,NULL,MS_MOVE,NULL))return fail("move virtual mount");
 }
 if(chdir("/pd10-root")||mount(".","/",NULL,MS_MOVE,NULL)||chroot(".")||chdir("/"))return fail("switch root");
 if(setenv("PD10_EMMC_BOOT","1",1))return fail("set boot environment");
 execl("/init","/init",(char*)NULL);return fail("exec system init");
}
int main(int argc,char **argv){
 if(argc==3&&!strcmp(argv[1],"inspect")){
  uint64_t total;struct pd10_user_layout layout;int fd=open(argv[2],O_RDONLY|O_CLOEXEC);
  if(fd<0)return fail("open eMMC read-only");
  int rc=disk_identity(fd,&total)||read_layout(total,&layout)||verify_partition_layout(fd,&layout)||read_system(fd,total,&layout);
  close(fd);return !!rc;
 }
 if(argc==3&&!strcmp(argv[1],"cache-system"))return cache_system(argv[2]);
 if(argc==3&&!strcmp(argv[1],"attach"))return attach(argv[2],0);
 if(argc==3&&!strcmp(argv[1],"attach-state"))return attach(argv[2],1);
 if(argc==2&&!strcmp(argv[1],"switch")){int rc=enter_root();if(getpid()==1){fprintf(stderr,"PD10 v32.3 root switch failed; reboot to Recovery\n");for(;;)sleep(30);}return rc;}
 if(argc==2&&!strcmp(argv[1],"self-test")){
  unsigned char sb[1024]={0},uuid[16]={0};memcpy(sb,"hsqs",4);sb[28]=4;sb[40]=96;
  if(cache_size(sb,0)||cache_size(sb,CACHE_RESERVE)||cache_size(sb,CACHE_RESERVE+2)!=512)return 1;
  sb[40]=0;sb[43]=4;if(cache_size(sb,200000))return 1;
  sb[43]=0;sb[40]=96;
  if(!valid_super(sb,UINT64_C(0x032e4000)+SYSTEM_LIMIT,UINT64_C(0x032e4000))||valid_super(sb,UINT64_C(0x032e4000)+SYSTEM_LIMIT-1,UINT64_C(0x032e4000)))return 1;
  sb[28]=3;if(valid_super(sb,UINT64_MAX,UINT64_C(0x032e4000)))return 1;sb[28]=4;sb[40]=0;if(valid_super(sb,UINT64_MAX,UINT64_C(0x032e4000)))return 1;
  sb[43]=8;sb[40]=0;if(!valid_super(sb,UINT64_MAX,UINT64_C(0x032e4000)))return 1;sb[40]=1;if(valid_super(sb,UINT64_MAX,UINT64_C(0x032e4000)))return 1;
  memset(sb,0,sizeof sb);sb[56]=0x53;sb[57]=0xef;put32(sb+24,2);put32(sb+4,STATE_LIMIT/4096);
  put32(sb+92,4);put32(sb+96,0x42);put32(sb+100,3);memcpy(sb+120,"PD10_STATE",10);
  if(!valid_state(sb,uuid))return 1;
  sb[104]=1;if(valid_state(sb,uuid))return 1;sb[104]=0;
  put32(sb+96,0xc2);if(valid_state(sb,uuid))return 1;put32(sb+96,0x42);
  put32(sb+4,STATE_LIMIT/4096+1);if(valid_state(sb,uuid))return 1;
  const char *tmpdir=getenv("TMPDIR");
  if(!tmpdir||!*tmpdir)tmpdir="/tmp";
  char path[4096];int len=snprintf(path,sizeof path,"%s/pd10-state-test-XXXXXX",tmpdir);
  if(len<0||(size_t)len>=sizeof path){fprintf(stderr,"self-test TMPDIR too long\n");return 1;}
  int fd=mkstemp(path);if(fd<0)return fail("self-test mkstemp");unlink(path);
  unsigned char before[8192],after[8192];memset(before,0x6e,sizeof before);
  int ok=!exact_write(fd,before,sizeof before,0)&&!probe_region(fd,0)&&!exact_read(fd,after,sizeof after,0)&&!memcmp(before,after,sizeof before);
  close(fd);if(!ok)return 1;
  puts("PASS: SquashFS/ext4 bounds and UUID, scratch write/readback/restore on regular file (not eMMC)");return 0;
 }
 fprintf(stderr,"usage: pd10-stage inspect DEVICE | attach DEVICE | attach-state DEVICE | switch\n");return 2;
}
