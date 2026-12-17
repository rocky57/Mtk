/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_AUDIO_DIAGNOSTICS_H
#define PD10_AUDIO_DIAGNOSTICS_H
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PD10_AUDIO_DIAGNOSTICS_PATH
#define PD10_AUDIO_DIAGNOSTICS_PATH "/sys/bus/platform/devices/c2071000.audio-diag/audio_diagnostics"
#endif

/* Fixed kernel-produced fields only: no dmesg, private state, shell, or
 * writable diagnostic command. Keep the operation's original errno. */
static void pd10_audio_dump_diagnostics(FILE *out)
{
 int saved_error=errno;
 int fd=open(PD10_AUDIO_DIAGNOSTICS_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 struct stat st;
 if(fd<0) {
  fprintf(out,"AUDIO_KERNEL_DIAGNOSTICS=unavailable errno=%d\n",errno);
 } else {
  if(fstat(fd,&st)==0&&S_ISREG(st.st_mode)) {
   char buf[512];size_t remaining=4096;
   while(remaining) {
    ssize_t n=read(fd,buf,remaining<sizeof(buf)?remaining:sizeof(buf));
    if(n<0&&errno==EINTR)continue;
    if(n<=0)break;
    if(fwrite(buf,1,(size_t)n,out)!=(size_t)n)break;
    remaining-=(size_t)n;
   }
  } else fputs("AUDIO_KERNEL_DIAGNOSTICS=invalid-file\n",out);
  close(fd);
 }
 errno=saved_error;
}
static inline size_t pd10_audio_read_snapshot(char *buf,size_t capacity)
{
 struct stat st;
 size_t used=0;
 int fd=open(PD10_AUDIO_DIAGNOSTICS_PATH,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0){buf[0]=0;return 0;}
 if(fstat(fd,&st)==0&&S_ISREG(st.st_mode)){
  while(used<capacity-1){
   ssize_t n=read(fd,buf+used,capacity-1-used);
   if(n<0&&errno==EINTR)continue;
   if(n<=0)break;
   used+=(size_t)n;
  }
 }
 close(fd);
 buf[used]=0;
 return used;
}
/* After close(), continue the matrix only if the kernel reports that DMA
 * and the amplifier are stopped and rollback did not latch a fault. */
static inline int pd10_audio_safe_to_retry(void)
{
 char buf[4096];
 pd10_audio_read_snapshot(buf,sizeof buf);
 return strstr(buf," FAULT_LATCHED=0\n")&&strstr(buf," RUNNING=0 AMP_ON=0 ");
}
static inline int pd10_audio_matrix_evidence(FILE *out)
{
 static const char *const prefixes[]={
  "ATTEMPT=", "LAST_ERROR_ATTEMPT=", "LAST_ACTIVE_", "PCM_CALLBACKS ",
  "WORK_CONTROL ", "SYSRAM_COPY", "BEFORE_START ", "AFTER_STOP ",
 };
 char buf[4096];
 /* Keep 26 snapshots and their result lines inside the SD export's 64 KiB. */
 size_t remaining=2300;
 if(!pd10_audio_read_snapshot(buf,sizeof buf))
  return fputs("MATRIX_KERNEL_EVIDENCE=unavailable\n",out)<0?-1:0;
 for(char *line=buf,*end;(end=strchr(line,'\n'))!=NULL;line=end+1){
  for(size_t i=0;i<sizeof prefixes/sizeof prefixes[0];i++){
   if(strncmp(line,prefixes[i],strlen(prefixes[i])))continue;
   size_t len=(size_t)(end+1-line);
   if(len>remaining)return fputs("MATRIX_KERNEL_EVIDENCE=truncated\n",out)<0?-1:0;
   if(fwrite(line,1,len,out)!=len)return -1;
   remaining-=len;
   break;
  }
 }
 return 0;
}
#endif
