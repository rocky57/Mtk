/* SPDX-License-Identifier: GPL-2.0-only */
/* Compile separately. Exercise the real transport without touching /dev. */
static int simulated(unsigned long,void *);
#define SGX_PIPE_IOCTL(fd,op,arg) simulated(op,arg)
#define main nano_main
#include "nano-home.c"
#undef main
#include <assert.h>

static struct sgx_view sample;
static unsigned failure,submitted,shown;
static uint16_t *src;
static struct pd10_scene cmd;

static int simulated(unsigned long op,void *arg)
{
 if(op==DRM_IOCTL_PD10_SGX_BO_WRITE){
  struct pd10_sgx_upload *up=arg;
  assert(up->size==SGX_VISIBLE && up->handle==3);
  src=(void *)(uintptr_t)up->user_ptr;
 }else if(op==DRM_IOCTL_PD10_SGX_SUBMIT_BATCH){
  struct pd10_scene *a=arg;
  a->ticket=++submitted;
  cmd=*a;
  assert(cmd.flags==(PD10_RGB565_IN|PD10_RGB565_OUT));
 }else if(op==DRM_IOCTL_PD10_SGX_WAIT_JOB){
  struct pd10_wait *w=arg;
  assert(w->ticket==submitted);
  w->irq=failure!=1;
  w->fault=failure==2;
  if(failure==3)return -1;
 }else if(op==DRM_IOCTL_PD10_SGX_BO_READ){
  struct drm_pd10_sgx_bo_read *r=arg;
  uint16_t *out=(void *)(uintptr_t)r->user_ptr;
  assert(r->handle==cmd.target);
  memset(out,0xa5,r->size);
  memcpy(out,src,SGX_VISIBLE);
  for(unsigned i=0;i<cmd.count;i++){
   const struct pd10_rect *b=&cmd.rects[i];
   for(unsigned y=b->y;y<b->y+b->h;y++)
    for(unsigned x=b->x;x<b->x+b->w;x++)
     out[y*W+x]=rgb(b->rgba>>16&255,b->rgba>>8&255,b->rgba&255);
  }
  if(failure==4)out[W*H]=0;
 }else if(op==DRM_IOCTL_PD10_SGX_PRESENT){
  struct pd10_present *f=arg;
  assert(f->ticket==submitted);
  if(failure==5){errno=ETIMEDOUT;return -1;}
  if(failure==6){errno=ENODEV;return -1;}
  assert(cmd.target==1+shown%2);
  f->sequence=2*++shown;
 }else assert(0);
 return 0;
}
int main(void)
{
 struct sgx_pipe p={.fd=9,.dst={1,2},.src=3};
 sample.count=1;
 sample.accents[0]=(struct pd10_rect){432,8,56,48,0xff00ff00};
 sample.image[0]=0x1234;
 assert(!sgx_scene_run(&p,&sample,1));
 for(failure=1;failure<=5;failure++)
  assert(sgx_scene_run(&p,&sample,failure==4)<0);
 assert(!shown);
 failure=6;
 sgx_fb=pixels;sgx_stride=W*2;
 assert(!sgx_scene_run(&p,&sample,0)&&p.raster&&pixels[0]==0x1234);
 p.raster=p.frames=failure=0;
 for(unsigned i=0;i<1000;i++)assert(!sgx_scene_run(&p,&sample,0));
 assert(shown==1000 && p.frames==1000 && p.vsync==2000);
 puts("PASS simulated SGX531 queue, guard, BIF, IRQ, VSYNC, fb0 fallback and 1000 flips");
 sgx_active=1;
 for(unsigned minute=0;minute<1440;minute++){
  char stamp[6];
  snprintf(stamp,sizeof stamp,"%02u:%02u",minute/60,minute%60);
  sgx_new_scene();
  assert(sgx_digits(stamp,minute&1,0xffff));
  assert(sgx_count<=30&&sgx_dots==(int)sgx_count-2);
  sgx_accent(610,130,4,36,0xffff);sgx_accent(64,332,4,34,0xffff);
  sgx_music_button();assert(sgx_count<=PD10_RECT_MAX);
  unsigned char tiles[38][64]={0};
  for(unsigned j=0;j<sgx_count;j++){
   struct pd10_rect r=sgx_accents[j];
   assert(r.x+r.w<=W&&r.y+r.h<=H);
   for(unsigned y=r.y/16;y<=(r.y+r.h-1)/16;y++)
    for(unsigned x=r.x/16;x<=(r.x+r.w-1)/16;x++)
     assert(++tiles[y][x]<=3);
  }
 }
 sgx_delta(&sample,1);
 assert(sample.bytes==SGX_VISIBLE);
 pixels[W*12+100]=123;
 sgx_delta(&sample,0);
 assert(sample.offset==W*24&&sample.bytes==W*2);
 sgx_delta(&sample,0);
 assert(!sample.bytes);
 int pair[2];
 assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
 sgx_link=pair[0];sgx_shared=&sample;
 assert(sgx_submit_view(2,0));assert(sample.count==sgx_count);
 sgx_busy=0;
 assert(sgx_submit_view(3,1)&&sample.count==sgx_count-2&&!sample.bytes);
 close(pair[0]);close(pair[1]);
 puts("PASS 1440 SGX531 clock scenes, tile budget, dirty rows and animated dots");
 return 0;
}
