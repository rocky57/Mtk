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
#include <unistd.h>
#define SYSTEM_OFFSET UINT64_C(0x02ee4000)
#define SYSTEM_LIMIT UINT64_C(0x20000000)
static uint64_t le64(const unsigned char *p) {
 uint64_t v=0; for(unsigned i=0;i<8;i++) v|=(uint64_t)p[i]<<(8*i); return v;
}
static int valid_super(const unsigned char *p, uint64_t total) {
 return total>=SYSTEM_OFFSET+SYSTEM_LIMIT && !memcmp(p,"hsqs",4) && p[28]==4 && p[29]==0 && p[30]==0 && p[31]==0 && le64(p+40)>=96 && le64(p+40)<=SYSTEM_LIMIT;
}
static int fail(const char *s) { perror(s); return 1; }
static int attach(const char *dev) {
 int fd=-1,ctl=-1,loop=-1,num,ro=0,rc=1; uint64_t total=0;
 struct stat st; struct loop_config cfg={0}; unsigned char sb[96]; char path[64];
 fd=open(dev,O_RDONLY|O_CLOEXEC); if(fd<0) return fail("open eMMC");
 if(fstat(fd,&st)||!S_ISBLK(st.st_mode)||ioctl(fd,BLKROGET,&ro)||ro!=1||ioctl(fd,BLKGETSIZE64,&total)) { fprintf(stderr,"Not a read-only eMMC block device\n"); goto done; }
 if(total<SYSTEM_OFFSET+SYSTEM_LIMIT || pread(fd,sb,sizeof sb,(off_t)SYSTEM_OFFSET)!=(ssize_t)sizeof sb || !valid_super(sb,total)) { fprintf(stderr,"PD10 SquashFS not found at verified ANDROID offset\n"); goto done; }
 ctl=open("/dev/loop-control",O_RDWR|O_CLOEXEC); if(ctl<0){fail("open loop-control");goto done;}
 num=ioctl(ctl,LOOP_CTL_GET_FREE); if(num<0){fail("allocate loop");goto done;}
 snprintf(path,sizeof path,"/dev/loop%d",num); loop=open(path,O_RDWR|O_CLOEXEC); if(loop<0){fail("open loop");goto done;}
 cfg.fd=(uint32_t)fd; cfg.info.lo_offset=SYSTEM_OFFSET; cfg.info.lo_sizelimit=SYSTEM_LIMIT; cfg.info.lo_flags=LO_FLAGS_READ_ONLY;
 if(ioctl(loop,LOOP_CONFIGURE,&cfg)){fail("configure read-only loop");goto done;}
 struct loop_info64 info={0}; uint64_t size=0;
 if(ioctl(loop,LOOP_GET_STATUS64,&info)||info.lo_offset!=SYSTEM_OFFSET||info.lo_sizelimit!=SYSTEM_LIMIT||!(info.lo_flags&LO_FLAGS_READ_ONLY)||ioctl(loop,BLKGETSIZE64,&size)||size!=SYSTEM_LIMIT){fprintf(stderr,"Loop verification failed\n");ioctl(loop,LOOP_CLR_FD,0);goto done;}
 puts(path); rc=0;
 done: if(loop>=0)close(loop);if(ctl>=0)close(ctl);close(fd);return rc;
}
static int enter_root(void) {
 if(getpid()!=1){errno=EPERM;return fail("switch requires PID1");}
 if(mount(NULL,"/",NULL,MS_REC|MS_PRIVATE,NULL))return fail("private mounts");
 const char *names[]={"dev","proc","sys"}; char src[32],dst[64];
 for(unsigned i=0;i<3;i++){
  snprintf(src,sizeof src,"/%s",names[i]);snprintf(dst,sizeof dst,"/pd10-root/%s",names[i]);
  if(mount(src,dst,NULL,MS_MOVE,NULL))return fail("move virtual mount");
 }
 if(chdir("/pd10-root")||mount(".","/",NULL,MS_MOVE,NULL)||chroot(".")||chdir("/"))return fail("switch root");
 if(setenv("PD10_EMMC_BOOT","1",1))return fail("set boot environment");
 execl("/init","/init",(char*)NULL);return fail("exec system init");
}
int main(int argc,char **argv){
 if(argc==3&&!strcmp(argv[1],"attach"))return attach(argv[2]);
 if(argc==2&&!strcmp(argv[1],"switch")){int rc=enter_root(); if(getpid()==1){fprintf(stderr,"PD10 v32 root switch failed; reboot to Recovery\n");for(;;)sleep(30);}return rc;}
 if(argc==2&&!strcmp(argv[1],"self-test")){
  unsigned char sb[96]={0};memcpy(sb,"hsqs",4);sb[28]=4;sb[40]=96;
  if(!valid_super(sb,SYSTEM_OFFSET+SYSTEM_LIMIT)||valid_super(sb,SYSTEM_OFFSET+SYSTEM_LIMIT-1))return 1;
  sb[28]=3;if(valid_super(sb,UINT64_MAX))return 1;sb[28]=4;sb[40]=0;if(valid_super(sb,UINT64_MAX))return 1;
  sb[43]=0x20;if(!valid_super(sb,UINT64_MAX))return 1;sb[40]=1;if(valid_super(sb,UINT64_MAX))return 1;
  puts("PASS: SquashFS superblock, partition offset and length bounds");return 0;
 }
 fprintf(stderr,"usage: pd10-stage attach DEVICE | switch\n");return 2;
}
