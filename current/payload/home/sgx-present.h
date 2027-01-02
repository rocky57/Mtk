/* SPDX-License-Identifier: GPL-2.0-only */
/* One compositor process owns DRM and LCD. The input loop never waits for
 * a GPU interrupt or a vertical blank. One pending update is coalesced. */
#include <sys/socket.h>
#include <sys/wait.h>
#include <stdarg.h>
#include <dlfcn.h>
#include "gpu-dl.h"
#include "mesa-gl.h"
#ifndef SGX_PIPE_IOCTL
#define SGX_PIPE_IOCTL(fd,op,arg) ioctl(fd,op,arg)
#endif
#define SGX_VISIBLE (W*H*2U)
#define SGX_CAPACITY (W*608U*4U+4096U)
enum sgx_ui_perf_mode {
 SGX_UI_PERF_NONE,
 SGX_UI_PERF_SHADE,
 SGX_UI_PERF_BUDDY,
};

/* Count actual GLES calls only during an explicitly requested run. */
static void (*m12_draw_fn)(unsigned,int,int);
static void (*m12_program_fn)(mesa_gl_uint_t);
static unsigned m12_draws,m12_switches,m12_program;
static void m12_draw(unsigned mode,int first,int count)
{
 m12_draws++;
 m12_draw_fn(mode,first,count);
}
static void m12_use(mesa_gl_uint_t program)
{
 if(program!=m12_program){m12_program=program;m12_switches++;}
 m12_program_fn(program);
}

struct sgx_view {
 unsigned perf_id,perf_scene,perf_draws,perf_switches;
 uint64_t perf_queue_us,perf_to_queue_us;
 char perf_stats[512];
 uint16_t image[W*H];
 uint16_t prev_image[W*H];
 uint16_t img_music[256*256];
 uint16_t img_yt_hero[490*124];
 uint16_t img_yt_card[4][232*126];
 uint16_t img_sgx_prev[256*128];
 struct gpu_img_meta imgs[GPU_IMG_SLOTS];
 struct gpu_dl dl_cur;
 struct gpu_dl dl_prev;
 struct pd10_rect accents[PD10_RECT_MAX];
 unsigned count,offset,bytes;
 int mesa_active;
 int gpu_ui_ready;
 int gpu_ui_mode;
 int gpu_submit_error;
 int direct_kms;
 int mdp_kms, basic_ok, gradient_texture;
 int font_atlas_ok;
 int grad_shader_ok;
 int shadow_shader_ok;
 uint32_t dmabuf_pitch;
 uint32_t dmabuf_fmt;
 int slide_active;
 int slide_x;
 int slide_dir;
 uint32_t slide_gen;
 char mesa_renderer[48];
 unsigned gpu_frames;
 unsigned gpu_frame_us;
 unsigned gpu_busy_pct;
 enum sgx_ui_perf_mode ui_perf_mode;
 uint64_t gl_us, egl_us, lock_us, fd_us;
 uint64_t ui_frame_start_us, ui_prepare_us, ui_draw_us, ui_finish_swap_us;
 unsigned kms_active;
};
static struct sgx_view *sgx_shared;
static struct pd10_rect sgx_accents[PD10_RECT_MAX];
static char sgx_tag[80];
static unsigned sgx_count;
static void *sgx_fb;
static unsigned sgx_stride;
static int sgx_link=-1,sgx_busy,sgx_pending,sgx_disabled,sgx_active;
static pid_t sgx_pid;
#define PD10_SGX_LIVE_METRICS 1
static const char *sgx_live_renderer(void){
 if(sgx_shared&&sgx_shared->mesa_active&&sgx_shared->mesa_renderer[0])
  return sgx_shared->mesa_renderer;
 return sgx_active?"SGX531 DPI":sgx_wall_visible?"SGX531 BG":"CPU FB";
}
static int sgx_live_is_mesa(void){return sgx_shared&&sgx_shared->mesa_active;}
static int sgx_live_gpu_ui(void){return sgx_active&&sgx_shared&&sgx_shared->gpu_ui_ready;}
static unsigned sgx_live_gpu_pct(void){return sgx_shared?sgx_shared->gpu_busy_pct:0U;}
static unsigned sgx_live_gpu_us(void){return sgx_shared?sgx_shared->gpu_frame_us:0U;}
static unsigned sgx_live_gpu_frames(void){return sgx_shared?sgx_shared->gpu_frames:0U;}

static uint16_t *sgx_img_slot_ptr(struct sgx_view *v, int slot, size_t *cap_px)
{
 if (!v) return NULL;
 switch (slot) {
  case GPU_IMG_PHOTO:       if (cap_px) *cap_px = (size_t)W * H; return v->image;
  case GPU_IMG_HA_CAM:      if (cap_px) *cap_px = (size_t)W * H; return v->prev_image;
  case GPU_IMG_MUSIC_COVER: if (cap_px) *cap_px = 256U * 256U; return v->img_music;
  case GPU_IMG_YT_HERO:     if (cap_px) *cap_px = 490U * 124U; return v->img_yt_hero;
  case GPU_IMG_YT_CARD0:    if (cap_px) *cap_px = 232U * 126U; return v->img_yt_card[0];
  case GPU_IMG_YT_CARD1:    if (cap_px) *cap_px = 232U * 126U; return v->img_yt_card[1];
  case GPU_IMG_YT_CARD2:    if (cap_px) *cap_px = 232U * 126U; return v->img_yt_card[2];
  case GPU_IMG_YT_CARD3:    if (cap_px) *cap_px = 232U * 126U; return v->img_yt_card[3];
  case GPU_IMG_SGX_PREVIEW: if (cap_px) *cap_px = 256U * 128U; return v->img_sgx_prev;
  default: return NULL;
 }
}

static __attribute__((unused)) void sgx_publish_image(int slot, int w, int h, const uint16_t *pix, uint32_t gen)
{
 if (!sgx_shared || !pix || w <= 0 || h <= 0 || !gen || slot < 0 || slot >= GPU_IMG_SLOTS) return;
 if (sgx_shared->imgs[slot].gen == gen && sgx_shared->imgs[slot].w == (uint16_t)w &&
     sgx_shared->imgs[slot].h == (uint16_t)h)
  return;
 size_t cap = 0;
 uint16_t *dst = sgx_img_slot_ptr(sgx_shared, slot, &cap);
 size_t need = (size_t)w * (size_t)h;
 if (!dst || need > cap) return;
 memcpy(dst, pix, need * sizeof(uint16_t));
 sgx_shared->imgs[slot].w = (uint16_t)w;
 sgx_shared->imgs[slot].h = (uint16_t)h;
 sgx_shared->imgs[slot].gen = gen;
}

static void sgx_report(const char *name,const char *format,...)
{
 char tmp[128],path[128];
 snprintf(path,sizeof path,"/run/pd10/sgx-%s.txt",name);
 snprintf(tmp,sizeof tmp,"/run/pd10/.sgx-%s.next",name);
 FILE *f=fopen(tmp,"w");
 if(!f)return;
 fprintf(f,"BUILD_TAG=%s\n",sgx_tag);
 va_list ap;
 va_start(ap,format);
 vfprintf(f,format,ap);
 va_end(ap);
 int bad=ferror(f);
 if(!fclose(f)&&!bad)rename(tmp,path);
}

static uint32_t sgx_expand(uint16_t c)
{
 unsigned r=c>>11,g=(c>>5)&63,b=c&31;
 return 0xff000000U|((r*255/31)<<16)|((g*255/63)<<8)|(b*255/31);
}
static void sgx_accent(int x,int y,int w,int h,uint16_t c)
{
 if(gpu_dl_active()){gpu_dl_rect(x,y,w,h,gpu_dl_argb(c,255U));return;}
 if(!sgx_active || sgx_live_is_mesa() || sgx_count>=PD10_RECT_MAX || hw_menu || (!sgx_count && hw_alarm())){
  rect(x,y,w,h,c);
  return;
 }
 sgx_accents[sgx_count++]=(struct pd10_rect){x,y,w,h,sgx_expand(c)};
}

/* Queue a GPU rect for Mesa GLES2 without modifying CPU RGB565 pixels[]. */
static __attribute__((unused)) void sgx_mesa_rect(int x,int y,int w,int h,uint32_t argb)
{
 if(gpu_dl_active()){return;}
 if(!sgx_live_is_mesa() || sgx_count>=PD10_RECT_MAX || w<=0 || h<=0)return;
 sgx_accents[sgx_count++]=(struct pd10_rect){x,y,w,h,argb};
}

/* Each digit stays inside its own tile columns. Horizontal and vertical
 * strokes never share a tile row. Four digits, two dots and two accents
 * fit the existing 32-object scene even for 88:88. */
static int sgx_dots=-1,sgx_second=-1;
static int sgx_digits(const char *stamp,int night,uint16_t colour)
{
 if(gpu_dl_active()||sgx_live_is_mesa())return 0;
 static const unsigned masks[]={63,6,91,79,102,109,125,7,127,111};
 static const unsigned strokes[7][4]={
  {8,0,48,10},{54,16,10,32},{54,80,10,32},{8,112,48,10},
  {0,80,10,32},{0,16,10,32},{8,56,48,8}
 };
 if(!sgx_active||sgx_count||hw_menu||hw_overlay_until||hw_alarm()||strlen(stamp)!=5||stamp[2]!=':')return 0;
 int x=night?272:48,y=night?208:112;
 for(int k=0;k<5;k++){
  if(k==2)continue;
  unsigned n=(unsigned)(stamp[k]-'0');
  if(n>9&&stamp[k]!='-')return 0;
 }
 for(int k=0;k<5;k++){
  if(k==2)continue;
  unsigned mask=stamp[k]=='-'?64:masks[stamp[k]-'0'];
  for(unsigned j=0;j<7;j++)if(mask&(1U<<j)){
   const unsigned *s=strokes[j];
   sgx_accent(x+k*96+s[0],y+s[1],s[2],s[3],colour);
  }
 }
 sgx_dots=(int)sgx_count;
 sgx_accent(x+218,y+32,12,12,colour);
 sgx_accent(x+218,y+80,12,12,colour);
 return 1;
}

static void sgx_new_scene(void)
{
 sgx_count=0;
 sgx_dots=-1;
 sgx_second=-1;
}

/* Shared memory is owned by the producer only after the previous ACK.
 * Drop unchanged rows and carry one contiguous changed range to GEM. */
static void sgx_delta(struct sgx_view *v,int first)
{
 unsigned lo=0,hi=H;
 if(!first){
  while(lo<hi&&!memcmp(v->image+lo*W,pixels+lo*W,W*2))lo++;
  while(hi>lo&&!memcmp(v->image+(hi-1)*W,pixels+(hi-1)*W,W*2))hi--;
 }
 v->offset=lo*W*2;
 v->bytes=(hi-lo)*W*2;
 if(v->bytes)memcpy(v->image+lo*W,pixels+lo*W,v->bytes);
}

struct sgx_pipe {
 int fd;
 unsigned src,dst[2],frames,vsync;
 int raster;
 struct pd10_wait wait;
 const char *phase;
};

static int sgx_scene_run(struct sgx_pipe *p,const struct sgx_view *v,int check)
{
 unsigned index=p->frames&1;
 unsigned offset=check?0:v->offset,bytes=check?SGX_VISIBLE:v->bytes;
 if(offset>SGX_VISIBLE||bytes>SGX_VISIBLE-offset)return -1;
 struct pd10_sgx_upload up={PD10_SGX_ABI,p->src,offset,bytes,(uintptr_t)v->image+offset};
 struct pd10_scene a={.version=PD10_SGX_ABI,.target=p->dst[index],
  .texture=p->src,.flags=PD10_RGB565_IN|PD10_RGB565_OUT,.count=v->count};
 if(a.count>PD10_RECT_MAX)return -1;
 memcpy(a.rects,v->accents,a.count*sizeof(*a.rects));
 p->phase="upload";
 if(bytes&&SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_BO_WRITE,&up))return -1;
 p->phase="enqueue";
 if(SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_SUBMIT_BATCH,&a))return -1;
 p->phase="wait";
 p->wait=(struct pd10_wait){.ticket=a.ticket,.timeout_ms=750};
 if(SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_WAIT_JOB,&p->wait)||!p->wait.irq||
    p->wait.fault||(p->wait.bif&0x3fff))return -1;
 if(check){
  p->phase="readback";
  uint16_t *out=malloc(SGX_CAPACITY);
  if(!out)return -1;
  struct drm_pd10_sgx_bo_read rd={.handle=a.target,.size=SGX_CAPACITY,.user_ptr=(uintptr_t)out};
  int bad=SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd);
  p->phase="rgb565";
  for(unsigned i=0;!bad&&i<W*H;i++){
   unsigned x=i%W,y=i/W;
   uint16_t expected=v->image[i];
   for(unsigned k=0;k<a.count;k++){
    const struct pd10_rect *r=&a.rects[k];
    if(x-r->x<r->w && y-r->y<r->h)
     expected=rgb((r->rgba>>16)&255,(r->rgba>>8)&255,r->rgba&255);
   }
   if(out[i]!=expected){
    sgx_report("shaders","RGB565=FAIL X=%u Y=%u GOT=%04x EXPECT=%04x P0=%04x,%04x,%04x,%04x A0=%04x\n",
     x,y,out[i],expected,out[0],out[1],out[2],out[3],out[8*W+8]);
    bad=1;
   }
  }
  if(!bad){
   p->phase="guard";
   for(unsigned i=W*H;i<SGX_CAPACITY/2;i++)if(out[i]!=0xa5a5){bad=1;break;}
  }
  free(out);
  if(bad)return -1;
  return 0;
 }
 struct pd10_present flip={.ticket=a.ticket};
 p->phase="vsync";
 if(!p->raster){
  if(SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_PRESENT,&flip)){
   if(errno!=ENODEV || p->frames)return -1;
   p->raster=1;
  }else{
   if(flip.sequence==p->vsync)return -1;
   p->vsync=flip.sequence;
  }
 }
 if(p->raster){
  struct drm_pd10_sgx_bo_read rd={.handle=a.target,.size=SGX_VISIBLE,.user_ptr=(uintptr_t)sgx_fb};
  p->phase="fb0";
  if(!sgx_fb||sgx_stride!=W*2||SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_BO_READ,&rd))return -1;
 }
 p->frames++;
 return 0;
}

static int sgx_open_pipe(struct sgx_pipe *p)
{
 struct pd10_sgx_caps c={.version=PD10_SGX_ABI};
 p->phase="caps";
 p->fd=open("/dev/dri/renderD128",O_RDWR|O_CLOEXEC);
 if(p->fd<0||SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_GET_CAPS,&c)||!(c.flags&PD10_CAP_SCENE))return -1;
 p->phase="alloc";
 for(unsigned i=0;i<3;i++){
  struct drm_pd10_sgx_bo_create bo={.size=SGX_CAPACITY};
  if(SGX_PIPE_IOCTL(p->fd,DRM_IOCTL_PD10_SGX_BO_CREATE,&bo))return -1;
  if(i==2)p->src=bo.handle;
  else p->dst[i]=bo.handle;
 }
 /* Validate the actual texture format, PBE packing and both triangles
  * before changing the display base. No test frame reaches the panel. */
 struct sgx_view *test=calloc(1,sizeof *test);
 if(!test)return -1;
 for(unsigned i=0;i<W*H;i++)test->image[i]=(uint16_t)(i*73U+i/W);
 test->count=3;
 test->accents[0]=(struct pd10_rect){8,8,56,48,0xffff0000};
 test->accents[1]=(struct pd10_rect){432,8,128,64,0xff00ff00};
 test->accents[2]=(struct pd10_rect){992,576,32,24,0xff0000ff};
 int ret=sgx_scene_run(p,test,1);
 if(!ret){
  p->frames=1;
  ret=sgx_scene_run(p,test,1);
  p->frames=0;
 }
 free(test);
 if(ret)return -1;
 sgx_report("shaders","RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0\n");
 return 0;
}

static void sgx_summary_mode(const char *mode,const char *present)
{
#ifdef PD10_KMS_PRESENT_H
 if(kms_active)present=kms_direct_gpu?"SGX_DRM_KMS_DIRECT":"DRM_KMS_ZERO_COPY";
#endif
 FILE *in=fopen("/run/pd10/sgx-summary.txt","r");
 if(!in)return;
 FILE *out=fopen("/run/pd10/.sgx-summary.next","w");
 if(out){
  char line[192];
  while(fgets(line,sizeof line,in))
   if(strncmp(line,"STAGE9=",7)&&strncmp(line,"RENDERER=",9)&&strncmp(line,"PRESENT=",8))fputs(line,out);
  fprintf(out,"STAGE9=%s\nRENDERER=%s\nPRESENT=%s\n",mode,mode,present);
  int bad=ferror(in)||ferror(out);
  if(!fclose(out)&&!bad)rename("/run/pd10/.sgx-summary.next","/run/pd10/sgx-summary.txt");
 }
 fclose(in);
}

#if defined(__arm__)
#include <ucontext.h>
#endif
static void sgx_child_sig(int sig,siginfo_t *info,void *uctx){
#if defined(__arm__)
 ucontext_t *uc=(ucontext_t *)uctx;
 void *pc=uc?(void *)uc->uc_mcontext.__arm_pc:NULL;
 void *lr=uc?(void *)uc->uc_mcontext.__arm_lr:NULL;
 fprintf(stderr,"[nano-home] mesa_sig=%d addr=%p pc=%p lr=%p\n",
         sig,info?info->si_addr:NULL,pc,lr);
 {
  FILE *mf=fopen("/proc/self/maps","r");
  if(mf){
   char line[256];
   unsigned long p=(unsigned long)pc,lo=0,hi=0;
   while(fgets(line,sizeof line,mf)){
    if(sscanf(line,"%lx-%lx",&lo,&hi)==2&&p>=lo&&p<hi){
     fprintf(stderr,"[nano-home] map=%s",line);
     break;
    }
   }
   fclose(mf);
  }
 }
#else
 (void)uctx;
 fprintf(stderr,"[nano-home] mesa_sig=%d addr=%p\n",sig,info?info->si_addr:NULL);
#endif
 fflush(stderr);
 _exit(128+sig);
}
static uint64_t sgx_mono_us(void)
{
 struct timespec ts;
 if(clock_gettime(CLOCK_MONOTONIC,&ts)!=0)return 0ULL;
 return (uint64_t)ts.tv_sec*1000000ULL+(uint64_t)(ts.tv_nsec/1000ULL);
}
static int sgx_send_ack_fd(int link, unsigned char ack, int fd)
{
 struct msghdr msg;
 struct iovec iov;
 union {
  struct cmsghdr hdr;
  unsigned char buf[CMSG_SPACE(sizeof(int))];
 } ctrl;
 memset(&msg, 0, sizeof msg);
 iov.iov_base = &ack;
 iov.iov_len = 1;
 msg.msg_iov = &iov;
 msg.msg_iovlen = 1;
 if (fd >= 0) {
  memset(&ctrl, 0, sizeof ctrl);
  msg.msg_control = ctrl.buf;
  msg.msg_controllen = sizeof ctrl.buf;
  struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
  cmsg->cmsg_level = SOL_SOCKET;
  cmsg->cmsg_type = SCM_RIGHTS;
  cmsg->cmsg_len = CMSG_LEN(sizeof(int));
  memcpy(CMSG_DATA(cmsg), &fd, sizeof(int));
 }
 return sendmsg(link, &msg, MSG_NOSIGNAL) == 1 ? 0 : -1;
}

static ssize_t sgx_recv_ack_fd(int link, unsigned char *ack, int *fd_out)
{
 struct msghdr msg;
 struct iovec iov;
 union {
  struct cmsghdr hdr;
  unsigned char buf[CMSG_SPACE(sizeof(int))];
 } ctrl;
 *fd_out = -1;
 memset(&msg, 0, sizeof msg);
 memset(&ctrl, 0, sizeof ctrl);
 iov.iov_base = ack;
 iov.iov_len = 1;
 msg.msg_iov = &iov;
 msg.msg_iovlen = 1;
 msg.msg_control = ctrl.buf;
 msg.msg_controllen = sizeof ctrl.buf;
 ssize_t n = recvmsg(link, &msg, MSG_DONTWAIT);
 if (n == 1) {
  for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
   if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
       cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
    memcpy(fd_out, CMSG_DATA(cmsg), sizeof(int));
    break;
   }
  }
 }
 return n;
}

static void sgx_compositor(int link)
{
 struct sgx_pipe p={.fd=-1};
 unsigned char ack=1;
 uint32_t last_slide_gen=0;
 struct sigaction sa;
 memset(&sa,0,sizeof sa);
 sa.sa_sigaction=sgx_child_sig;
 sa.sa_flags=SA_SIGINFO;
 signal(SIGALRM,SIG_DFL);
 signal(SIGTERM,SIG_DFL);
 sigaction(SIGSEGV,&sa,NULL);
 sigaction(SIGABRT,&sa,NULL);
 sigaction(SIGILL,&sa,NULL);
 sigaction(SIGBUS,&sa,NULL);
 int mesa_rc=mesa_gl_start_verified(W,H);
 if(mesa_rc==0){
   int v_ok=g_mesa_gl.verify_ok;
   sgx_shared->basic_ok=g_mesa_gl.basic_ok;
   sgx_shared->gradient_texture=g_mesa_gl.gradient_texture;
   sgx_shared->mesa_active=1;
   sgx_shared->font_atlas_ok=mesa_gl_init_font_atlas(glyph_small);
   mesa_gl_init_extra_fonts(glyph_medium,glyph_clock);
   sgx_shared->grad_shader_ok=(v_ok&&!g_mesa_gl.gradient_texture);
   sgx_shared->shadow_shader_ok=(g_mesa_gl.prog_shadow!=0);
   sgx_shared->gpu_ui_ready=(g_mesa_gl.ready&&g_mesa_gl.scanout_ok&&v_ok&&
                             g_mesa_gl.prog_rect&&g_mesa_gl.prog_tex&&
                             (sgx_shared->grad_shader_ok||sgx_shared->gradient_texture)&&sgx_shared->font_atlas_ok)?1:0;
   snprintf(sgx_shared->mesa_renderer,sizeof sgx_shared->mesa_renderer,"%.47s",
            g_mesa_gl.renderer[0]?g_mesa_gl.renderer:"Mesa GLES2");
 }
 fprintf(stderr,"[nano-home] mesa_gl_init rc=%d active=%d gpu_ui=%d verify=%d renderer=%s scanout_ok=%d fmt=%08x font=%d grad=%d bg=%u\n",
         mesa_rc,sgx_shared->mesa_active,sgx_shared->gpu_ui_ready,g_mesa_gl.verify_ok,g_mesa_gl.renderer,
         g_mesa_gl.scanout_ok,g_mesa_gl.gbm_format,sgx_shared->font_atlas_ok,sgx_shared->grad_shader_ok,g_mesa_gl.prog_bg);
 fflush(stderr);
 if(!g_mesa_gl.ready){
  alarm(5);
  if(sgx_open_pipe(&p))goto fail;
  alarm(0);
 }
 if(send(link,&ack,1,MSG_NOSIGNAL)!=1)goto done;
 uint64_t win_t0=sgx_mono_us(),win_busy_us=0ULL;
 while(recv(link,&ack,1,0)==1){
  uint64_t f_t0=sgx_mono_us();
  int out_dmabuf_fd=-1;
  alarm(5);
  if(g_mesa_gl.ready){
   int tracking=setenv("PD10_UI_FRAME_RESULT","pending",1);
   sgx_shared->gpu_submit_error=tracking==0?0:errno;
   mesa_gl_retire_previous();
   unsigned id=sgx_shared->gpu_ui_mode?sgx_shared->perf_id:0;
   if(id){
    char label[32];
    snprintf(label,sizeof label,"%u",id);
    unsetenv("PD10_M12_STATS");
    if(setenv("PD10_M12_FRAME",label,1))tracking=-1;
    m12_draws=m12_switches=m12_program=0;
    m12_draw_fn=g_mesa_gl.glDrawArrays;
    m12_program_fn=g_mesa_gl.glUseProgram;
    g_mesa_gl.glDrawArrays=m12_draw;
    g_mesa_gl.glUseProgram=m12_use;
   }
   mesa_gl_begin_frame(0xff0a1122U);
   if(id&&sgx_shared->perf_scene<3){
    if(sgx_shared->perf_scene==1)mesa_gl_draw_rect(W/4,H/4,W/2,H/2,0xff38c6aeU);
    if(sgx_shared->perf_scene==2){
     mesa_gl_uint_t tex=mesa_gl_ramp_texture(0xff38c6aeU,0xff6040bcU);
     if(tex)mesa_gl_textured_quad(tex,W/4,H/4,W/2,H/2,0xffffffffU);
     else fprintf(stderr,"[m12-error] frame=%u texture=0\n",id);
    }
   } else if(sgx_shared->gpu_ui_mode){
    /* 100% pure GPU UI path: sync only changed image slots, then execute Display List on SGX531. */
    for(int s=0;s<GPU_IMG_SLOTS;s++){
     if(sgx_shared->imgs[s].gen){
      size_t cap=0;
      const uint16_t *sp=sgx_img_slot_ptr(sgx_shared,s,&cap);
      if(sp&&(size_t)sgx_shared->imgs[s].w*(size_t)sgx_shared->imgs[s].h<=cap)
       mesa_gl_sync_image(s,sgx_shared->imgs[s].w,sgx_shared->imgs[s].h,sgx_shared->imgs[s].gen,sp);
     }
    }
    if(sgx_shared->slide_active){
     int sx=sgx_shared->slide_x;
     int prev_x=sx-sgx_shared->slide_dir*W;
     mesa_gl_exec_dl(&sgx_shared->dl_prev,prev_x);
     mesa_gl_exec_dl(&sgx_shared->dl_cur,sx);
    } else {
     mesa_gl_exec_dl(&sgx_shared->dl_cur,0);
    }
   } else {
    if(sgx_shared->bytes){
     int y0=(int)(sgx_shared->offset/(W*2U));
     int rows=(int)(sgx_shared->bytes/(W*2U));
     mesa_gl_upload_surface_rows(0,W,H,y0,rows,sgx_shared->image);
    } else if(!g_mesa_gl.ui_tex_w[0]) {
     mesa_gl_upload_surface_rows(0,W,H,0,H,sgx_shared->image);
    }
    if(sgx_shared->slide_active){
     if(sgx_shared->slide_gen!=last_slide_gen||!g_mesa_gl.ui_tex_w[1]){
      mesa_gl_upload_surface_rows(1,W,H,0,H,sgx_shared->prev_image);
      mesa_gl_upload_surface_rows(0,W,H,0,H,sgx_shared->image);
      last_slide_gen=sgx_shared->slide_gen;
     }
     int sx=sgx_shared->slide_x;
     int prev_x=sx-sgx_shared->slide_dir*W;
     mesa_gl_draw_surface(1,prev_x,0,W,H,0.92f);
     mesa_gl_draw_surface(0,sx,0,W,H,1.0f);
    } else {
     mesa_gl_draw_surface(0,0,0,W,H,1.0f);
     for(unsigned i=0;i<sgx_shared->count&&i<PD10_RECT_MAX;i++){
      struct pd10_rect r=sgx_shared->accents[i];
      mesa_gl_draw_rect(r.x,r.y,r.w,r.h,r.rgba);
     }
    }
   }
   uint32_t pitch=0,fmt=0;
   uint64_t finish_start=sgx_shared->gpu_ui_mode&&sgx_shared->ui_perf_mode?sgx_mono_us():0;
   mesa_trace.clock_us=finish_start?sgx_mono_us:NULL;
   if(tracking==0)
    out_dmabuf_fd=mesa_gl_swap_export_dmabuf(&pitch,&fmt,&sgx_shared->gpu_submit_error);
   if(finish_start){
    sgx_shared->gl_us=mesa_trace.finish;
    sgx_shared->egl_us=mesa_trace.swap;
    sgx_shared->lock_us=mesa_trace.lock;
    sgx_shared->fd_us=mesa_trace.fd;
    sgx_shared->ui_draw_us=finish_start-f_t0;
    sgx_shared->ui_finish_swap_us=sgx_mono_us()-finish_start;
   }
   if(id){
    g_mesa_gl.glDrawArrays=m12_draw_fn;
    g_mesa_gl.glUseProgram=m12_program_fn;
    unsetenv("PD10_M12_FRAME");
    sgx_shared->perf_draws=m12_draws;
    sgx_shared->perf_switches=m12_switches;
    const char *stats=getenv("PD10_M12_STATS");
    snprintf(sgx_shared->perf_stats,sizeof sgx_shared->perf_stats,"%s",stats?stats:"");
    unsetenv("PD10_M12_STATS");
   }
   unsetenv("PD10_UI_FRAME_RESULT");
   if(out_dmabuf_fd>=0&&(fmt==MESA_GBM_FORMAT_RGB565||fmt==MESA_GBM_FORMAT_XRGB8888||fmt==MESA_GBM_FORMAT_ARGB8888)){
    sgx_shared->dmabuf_pitch=pitch;
    sgx_shared->dmabuf_fmt=fmt;
    p.raster=0;
   } else {
    static int rej_logged=0;
    if(!rej_logged++){
     fprintf(stderr,"[sgx-present] direct_kms export rejected fd=%d fmt=0x%08x pitch=%u\n",
             out_dmabuf_fd,(unsigned)fmt,(unsigned)pitch);
     fflush(stderr);
    }
    if(out_dmabuf_fd>=0){close(out_dmabuf_fd);out_dmabuf_fd=-1;}
    p.raster=1;
   }
   p.frames++;
  }else{
   if(sgx_scene_run(&p,sgx_shared,0))goto fail;
  }
  alarm(0);
  uint64_t f_t1=sgx_mono_us();
  uint64_t f_us=(f_t1>f_t0)?(f_t1-f_t0):1ULL;
  sgx_shared->gpu_frames=p.frames;
  sgx_shared->gpu_frame_us=(unsigned)(f_us>9999999ULL?9999999ULL:f_us);
  win_busy_us+=f_us;
  if(f_t1>win_t0&&f_t1-win_t0>=1000000ULL){
   unsigned pct=(unsigned)((win_busy_us*100ULL)/(f_t1-win_t0));
   sgx_shared->gpu_busy_pct=pct>100U?100U:pct;
   win_t0=f_t1;
   win_busy_us=0ULL;
  }else if(f_t1>win_t0){
   unsigned pct=(unsigned)((win_busy_us*100ULL)/1000000ULL);
   if(pct>sgx_shared->gpu_busy_pct)sgx_shared->gpu_busy_pct=pct>100U?100U:pct;
  }
  if(p.frames==1||!(p.frames%30)||p.frames==1000){
   const char *present=sgx_shared->direct_kms?"SGX_DRM_KMS_DIRECT":sgx_shared->mdp_kms?"SGX_DRM_KMS_MDP":(sgx_shared->kms_active?"DRM_KMS_CPU":(p.raster?"CPU_RGB565":"DPI_DMA"));
   const char *mode=g_mesa_gl.ready?"MESA_GLES2":(p.raster?"GPU_RASTER":"GPU_HYBRID");
   if(p.frames==1)sgx_summary_mode(mode,present);
   if(!sgx_shared->kms_active)
    sgx_report("display","FORMAT=RGB565 PRESENT=%s VSYNC=%u FLIPS=%u BUFFERS=2\n",present,p.vsync,p.raster?0:p.frames);
   sgx_report("queue","TICKET=%u IRQ=%u GPU_US=%u RECTANGLES=%u\n",p.wait.ticket,p.wait.irq,sgx_shared->gpu_frame_us,sgx_shared->count);
   sgx_report("nano-home","RENDERER=%s FRAMES=%u GPU_US=%u GPU_PCT=%u DRAW_RECTS=%u CPU_UI=%d GPU_UI=%d DL_CMDS=%u DL_DROP=%u FONT_ATLAS=%d GRAD_SHADER=%d GRAD_TEXTURE=%d DIRECT_KMS=%d MDP_KMS=%d\n",
              mode,p.frames,sgx_shared->gpu_frame_us,sgx_shared->gpu_busy_pct,sgx_shared->count,
              sgx_shared->gpu_ui_mode?0:1,sgx_shared->gpu_ui_mode,sgx_shared->dl_cur.count,sgx_shared->dl_cur.dropped,
              sgx_shared->font_atlas_ok,sgx_shared->grad_shader_ok,sgx_shared->gradient_texture,sgx_shared->direct_kms,sgx_shared->mdp_kms);
   sgx_report("stage9","RENDERER=%s PRESENT=%s CPU_UI=%d GPU_UI=%d DL_CMDS=%u DIRECT_KMS=%d FRAMES=%u\n",
              mode,present,sgx_shared->gpu_ui_mode?0:1,sgx_shared->gpu_ui_mode,sgx_shared->dl_cur.count,sgx_shared->direct_kms,p.frames);
  }
  int s_rc=sgx_send_ack_fd(link,ack,out_dmabuf_fd);
  if(out_dmabuf_fd>=0)close(out_dmabuf_fd);
  if(s_rc!=0)break;
 }
done:
 if(p.fd>=0)close(p.fd);
 _exit(0);
fail:
 fprintf(stderr,"[nano-home] sgx_fail phase=%s frames=%u irq=%u bif=%08x/%08x\n",p.phase?p.phase:"?",p.frames,p.wait.irq,p.wait.bif,p.wait.fault); fflush(stderr);
 sgx_report("recovery","FAIL_PHASE=%s FRAMES=%u IRQ=%u BIF=%08x/%08x\n",p.phase,p.frames,p.wait.irq,p.wait.bif,p.wait.fault);
 if(p.fd>=0)close(p.fd);
 sgx_report("display","PRESENT=FB0 FALLBACK_PHASE=%s\n",p.phase);
 _exit(1);
}

static void sgx_stop_pipe(void)
{
 if(sgx_link>=0)close(sgx_link);
 sgx_active=sgx_busy=sgx_pending=0;
 sgx_link=-1;
 sgx_disabled=1;
 if(sgx_shared)munmap(sgx_shared,sizeof *sgx_shared);
 sgx_shared=NULL;
}

static int sgx_tick_pipe(void)
{
 if(sgx_disabled){
  int st=0;
  if(sgx_pid>0&&waitpid(sgx_pid,&st,WNOHANG)==sgx_pid){
   fprintf(stderr,"[nano-home] child_reaped pid=%d exit=%d sig=%d\n",(int)sgx_pid,WIFEXITED(st)?WEXITSTATUS(st):-1,WIFSIGNALED(st)?WTERMSIG(st):0); fflush(stderr);
   sgx_pid=0;
  }
  return 0;
 }
 if(sgx_link>=0){
  unsigned char ack;
  int dmabuf_fd=-1;
  ssize_t n=sgx_recv_ack_fd(sgx_link,&ack,&dmabuf_fd);
  if(n<0&&(errno==EAGAIN||errno==EINTR))return 0;
  if(n!=1){
   if(dmabuf_fd>=0)close(dmabuf_fd);
   fprintf(stderr,"[nano-home] parent=recv_fail n=%zd errno=%d\n",n,errno); fflush(stderr);
#if defined(PD10_KMS_PRESENT_H) && defined(__linux__) && !defined(NANO_HOST_TEST)
   if(sgx_shared->mesa_active || !sgx_active)kms_fail("COMPOSITOR",EPIPE,0);
#endif
   sgx_stop_pipe();
   sgx_report("nano-home","RENDERER=CPU_SAFE\n");
   sgx_report("stage9","RENDERER=CPU_SAFE PRESENT=CPU_RGB565\n");
   sgx_summary_mode("CPU_SAFE","CPU_RGB565");
   return 1;
  }
#if defined(PD10_KMS_PRESENT_H) && defined(__linux__) && !defined(NANO_HOST_TEST)
  if(!sgx_active && kms_active && !sgx_shared->mesa_active){
   kms_fail("MESA_INIT",ENODEV,0);
  } else if(sgx_shared->mesa_active && !sgx_active){
   kms_gradient=sgx_shared->gradient_texture?"texture":sgx_shared->grad_shader_ok?"shader":"failed";
   if(!sgx_shared->gpu_ui_ready || !kms_active){
    const char *why=!kms_active?"NO_KMS":!sgx_shared->basic_ok?"BASIC":
                    !sgx_shared->font_atlas_ok?"FONT":"GRADIENT_OR_SCANOUT";
    kms_fail(why,ENOTSUP,0);
   } else {
    kms_start_ms=kms_mono_ms();
    kms_record("READY",0);
   }
  } else if(sgx_shared->mesa_active && dmabuf_fd<0){
   int gpu_error=sgx_shared->gpu_submit_error;
   kms_fail(gpu_error?"GPU_SUBMIT":"SWAP_EXPORT",gpu_error?gpu_error:EIO,0);
  }
  if(dmabuf_fd>=0){
   enum sgx_ui_perf_mode mode=sgx_shared->gpu_ui_mode?sgx_shared->ui_perf_mode:SGX_UI_PERF_NONE;
   uint64_t queue_start=mode?sgx_mono_us():0;
   int queued=kms_present_dmabuf(dmabuf_fd,W,H,sgx_shared->dmabuf_pitch,sgx_shared->dmabuf_fmt);
   if(queued&&queue_start){
    static uint64_t next_log_us[SGX_UI_PERF_BUDDY+1];
    if(sgx_shared->perf_id){
     uint64_t done=sgx_mono_us();
     sgx_shared->perf_queue_us=done-queue_start;
     sgx_shared->perf_to_queue_us=done-sgx_shared->ui_frame_start_us;
    } else if(queue_start>=next_log_us[mode]){
     uint64_t done=sgx_mono_us();
     next_log_us[mode]=done+600000ULL;
     fprintf(stderr,"[sgx-motion] %s commands=%u prepare_us=%llu draw_us=%llu"
             " finish_swap_us=%llu kms_queue_us=%llu to_queue_us=%llu"
             " gl_finish_us=%llu egl_swap_us=%llu gbm_lock_us=%llu gbm_fd_us=%llu\n",
             mode==SGX_UI_PERF_SHADE?"shade":"buddy",sgx_shared->dl_cur.count,
             (unsigned long long)sgx_shared->ui_prepare_us,(unsigned long long)sgx_shared->ui_draw_us,
             (unsigned long long)sgx_shared->ui_finish_swap_us,(unsigned long long)(done-queue_start),
             (unsigned long long)(done-sgx_shared->ui_frame_start_us),
             (unsigned long long)sgx_shared->gl_us,(unsigned long long)sgx_shared->egl_us,
             (unsigned long long)sgx_shared->lock_us,(unsigned long long)sgx_shared->fd_us);
    }
   }
  }
  if(kms_failed)return 1;
#else
  if(dmabuf_fd>=0)close(dmabuf_fd);
#endif
  int dirty=!sgx_active||sgx_pending;
  sgx_active=1;
  sgx_busy=sgx_pending=0;
  return dirty;
 }
 if(getenv("NANO_CPU_ONLY")||hw_alarm())return 0;
 FILE *f=fopen("/run/pd10/sgx-ready","r");
 if(!f)return 0;
 int mode=0,n=fscanf(f,"%d %79s",&mode,sgx_tag);
 fclose(f);
 if(n!=2||!(mode&2))return 0;
#if defined(PD10_KMS_PRESENT_H) && defined(__linux__) && !defined(NANO_HOST_TEST)
 kms_build=sgx_tag;
#endif
 int pair[2];
 if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair))goto fail;
 {
  int zero=open("/dev/zero",O_RDWR|O_CLOEXEC);
  sgx_shared=zero<0?MAP_FAILED:mmap(NULL,sizeof *sgx_shared,PROT_READ|PROT_WRITE,MAP_SHARED,zero,0);
  if(zero>=0)close(zero);
 }
 if(sgx_shared==MAP_FAILED){sgx_shared=NULL;close(pair[0]);close(pair[1]);goto fail;}
#ifdef PD10_KMS_PRESENT_H
 sgx_shared->kms_active=(unsigned)kms_active;
#endif
 sgx_pid=fork();
 if(!sgx_pid){
  close(pair[0]);
  for(int i=3;i<1024;i++)if(i!=pair[1])close(i);
  sgx_compositor(pair[1]);
  _exit(1);
 }
 close(pair[1]);
 sgx_link=pair[0];
 if(sgx_pid<0)goto fail;
 sgx_busy=1;
 return 0;
fail:
 sgx_stop_pipe();
 return 0;
}

static int sgx_view_sent;
static int sgx_submit_view(time_t now,int animate)
{
 if(!sgx_active)return 0;
#ifdef PD10_KMS_PRESENT_H
 if(kms_flip_pending)return 0;
 sgx_shared->kms_active=(unsigned)kms_active;
#endif
 if(sgx_busy){sgx_pending=1;return 1;}
#ifdef PD10_KMS_PRESENT_H
 if(sgx_shared->gpu_ui_mode){
#if defined(__linux__) && !defined(NANO_HOST_TEST)
  int direct_probe=sgx_shared->perf_id&&sgx_shared->perf_scene<3&&!sgx_shared->slide_active;
  if((!direct_probe&&!sgx_shared->dl_cur.count) || sgx_shared->dl_cur.dropped ||
     (sgx_shared->slide_active && sgx_shared->dl_prev.dropped)){
   kms_fail("DISPLAY_LIST",EOVERFLOW,0);
   return 0;
  }
#endif
  sgx_shared->direct_kms=kms_direct_gpu&&sgx_shared->dmabuf_fmt==MESA_GBM_FORMAT_RGB565;
  sgx_shared->mdp_kms=kms_direct_gpu&&!sgx_shared->direct_kms;
 }
#endif
 if(sgx_shared->gpu_ui_mode){sgx_shared->offset=sgx_shared->bytes=0;}
 else if(animate)sgx_shared->offset=sgx_shared->bytes=0;
 else if(sgx_shared->slide_active&&sgx_view_sent)sgx_shared->offset=sgx_shared->bytes=0;
 else sgx_delta(sgx_shared,!sgx_view_sent);
 sgx_view_sent=1;
 sgx_second=(int)(now&1);
 sgx_shared->count=sgx_count;
 memcpy(sgx_shared->accents,sgx_accents,sizeof sgx_accents);
 if(sgx_dots>=0&&(unsigned)sgx_dots+2<=sgx_count&&sgx_second){
  unsigned d=(unsigned)sgx_dots;
  memmove(sgx_shared->accents+d,sgx_shared->accents+d+2,(sgx_count-d-2)*sizeof(*sgx_accents));
  sgx_shared->count-=2;
 }
 if(send(sgx_link,"F",1,MSG_NOSIGNAL|MSG_DONTWAIT)!=1){
  fprintf(stderr,"[nano-home] parent=send_fail errno=%d\n",errno); fflush(stderr);
#if defined(PD10_KMS_PRESENT_H) && defined(__linux__) && !defined(NANO_HOST_TEST)
  if(sgx_shared->mesa_active)kms_fail("SEND",EPIPE,0);
#endif
  sgx_stop_pipe();
  return 0;
 }
 sgx_busy=1;
 return 1;
}
