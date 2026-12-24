/* SPDX-License-Identifier: GPL-2.0-only */
/* Desktop worker. The UI never waits on the render node. One solid pass
 * or two hardware passes with GEM A sampled into GEM B. */
static int sgx_desktop_scene(unsigned flags,unsigned minute)
{
 const unsigned bytes=W*608*4+4096;
 const unsigned passes=(flags&PD10_FRAME_TEXTURE)?2:1;
 int fd=open("/dev/dri/renderD128",O_RDWR|O_CLOEXEC);
 if(fd<0)return 1;
 struct pd10_sgx_caps caps={.version=PD10_SGX_ABI};
 if(ioctl(fd,DRM_IOCTL_PD10_SGX_GET_CAPS,&caps)||!(caps.flags&PD10_SGX_CAP_FRAME))return 1;
 unsigned previous=0;
 uint32_t *data=malloc(bytes);
 if(!data)return 1;
 for(unsigned pass=0;pass<passes;pass++){
  struct drm_pd10_sgx_bo_create bo={.size=bytes};
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&bo))return 1;
  /* Two-pass Aurora Dark mesh matching pd10-gpu-ui-mock.html (cyan + violet glow). */
  unsigned drift=(minute%60)*2;
  unsigned x=pass?360+drift/2:0;
  unsigned color=pass?0x4c1d95:0x0e4f7a;
  struct pd10_sgx_frame f={
   .version=PD10_SGX_ABI,.width=W,.height=H,.background=0x0a1122,
   .flags=previous?flags:flags&PD10_FRAME_BLEND,.alpha=128,.texture_handle=previous,
   .triangle={bo.handle,color,{x,592,pass?1016:640+drift,8,x,8}}
  };
  if(ioctl(fd,DRM_IOCTL_PD10_SGX_FRAME,&f)||!f.irq||f.bif_fault||(f.bif_status&0x7fff))return 1;
  previous=bo.handle;
 }
 struct drm_pd10_sgx_bo_read r={.handle=previous,.size=bytes,.user_ptr=(uintptr_t)data};
 if(ioctl(fd,DRM_IOCTL_PD10_SGX_BO_READ,&r))return 1;
 close(fd);
 for(unsigned i=W*H;i<bytes/4;i++)if(data[i]!=0xa5a5a5a5U)return 1;
 /* Reject a corrupt background before replacing the last good frame. */
 for(unsigned i=0;i<W*H;i++){
  unsigned x=i%W,y=i/W,drift=(minute%60)*2;
  unsigned expected=0x0a1122;
  int edge=0;
  for(unsigned pass=0;pass<passes;pass++){
   unsigned x0=pass?360+drift/2:0;
   unsigned x1=pass?1016:640+drift;
   if(x<x0||x>x1||y<8||y>592)continue;
   unsigned w=x1-x0;
   unsigned lhs=(x-x0)*584U,rhs=(592U-y)*w;
   if(lhs+w>=rhs&&rhs+w>=lhs)edge=1;
   if(lhs>rhs)continue;
   unsigned fg=pass?0x4c1d95:0x0e4f7a;
   if(flags&PD10_FRAME_BLEND){
    unsigned mix=0;
    for(unsigned k=0;k<24;k+=8)
     mix|=((((fg>>k)&255)*128+((expected>>k)&255)*127+127)/255)<<k;
    expected=mix;
   }else expected=fg;
  }
  if(!edge)for(unsigned k=0;k<24;k+=8)
   if(abs((int)((data[i]>>k)&255)-(int)((expected>>k)&255))>2)return 1;
  pixels[i]=ui565(data[i]);
 }
 free(data);
 const char *tmp="/run/pd10/sgx-live.tmp";
 int out=open(tmp,O_CREAT|O_TRUNC|O_NOFOLLOW|O_WRONLY|O_CLOEXEC,0600);
 if(out<0)return 1;
 ssize_t n=write(out,pixels,W*H*2);
 if(close(out)||n!=W*H*2||rename(tmp,"/run/pd10/sgx-wall.rgb565"))return 1;
 return 0;
}

static int sgx_desktop_tick(time_t now)
{
 static pid_t worker;
 static char tag[80];
 static time_t last=-1;
 static int disabled;
 if(disabled||getenv("NANO_CPU_ONLY"))return 0;
 if(worker>0){
  int status;
  pid_t r=waitpid(worker,&status,WNOHANG);
  if(!r||(r<0&&errno==EINTR))return 0;
  worker=0;
  disabled=r<0||!WIFEXITED(status)||WEXITSTATUS(status);
  if(disabled)unlink("/run/pd10/sgx-wall.rgb565");
  FILE *out=fopen("/run/pd10/sgx-stage9.live","w");
  if(out){
   fprintf(out,"BUILD_TAG=%s\nGPU_BACKGROUND=%s\nRENDERER=%s\nPRESENT=CPU_RGB565\n",
           tag,disabled?"FAIL":"PASS",disabled?"CPU":"GPU_BACKGROUND_CPU_WIDGETS");
   int failed=ferror(out);
   if(!fclose(out)&&!failed)rename("/run/pd10/sgx-stage9.live","/run/pd10/sgx-stage9.txt");
  }
  FILE *summary=fopen("/run/pd10/sgx-summary.txt","r");
  if(summary){
   FILE *updated=fopen("/run/pd10/sgx-summary.live","w");
   if(updated){
    char line[160];
    while(fgets(line,sizeof line,summary))
     if(strncmp(line,"RENDERER=",9)&&strncmp(line,"STAGE9=",7))fputs(line,updated);
    fprintf(updated,"STAGE9=%s\nRENDERER=%s\n",disabled?"FALLBACK":"GPU_BACKGROUND",
            disabled?"CPU":"GPU_BACKGROUND_CPU_WIDGETS");
    int failed=ferror(summary)||ferror(updated);
    if(!fclose(updated)&&!failed)rename("/run/pd10/sgx-summary.live","/run/pd10/sgx-summary.txt");
   }
   fclose(summary);
  }
  return 1;
 }
 if(now/60==last||have_photo||photo_night(now)||ui_daylight||hw_alarm()||
    sgx_screen||music_screen||wifi_screen||ota_screen||cal_screen||
    clock_screen||alarm_settings_screen||photo_settings_screen||audio_settings_screen||smb_log_screen)
  return 0;
 FILE *cfg=fopen("/run/pd10/sgx-ready","r");
 if(!cfg)return 0;
 int mode=fgetc(cfg);
 if(fscanf(cfg,"%79s",tag)!=1)mode=0;
 fclose(cfg);
 if(mode<'0'||mode>'3')return 0;
 last=now/60;
 worker=fork();
 if(!worker){
  signal(SIGALRM,SIG_DFL);
  alarm(5);
  _exit(sgx_desktop_scene((unsigned)(mode-'0'),(unsigned)(now/60)));
 }
 if(worker<0)worker=0;
 return 0;
}
