/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_AUDIO_DIAGNOSTICS_H
#define PD10_AUDIO_DIAGNOSTICS_H
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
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
#endif
