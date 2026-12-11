/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <setjmp.h>
#include <limits.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sound/asound.h>
#include "pd10-pcm-resample.h"
#include <jpeglib.h>
#ifdef PD10_HOST_MPG_ABI
/* Host CI has the runtime library but not development headers. Target
 * build uses the real Debian mpg123.h. These are public C API prototypes. */
typedef struct mpg123_handle_struct mpg123_handle;
extern int mpg123_init(void);extern void mpg123_exit(void);
extern mpg123_handle *mpg123_new(const char *,int *);extern void mpg123_delete(mpg123_handle *);
extern int mpg123_open(mpg123_handle *,const char *);extern int mpg123_getformat(mpg123_handle *,long *,int *,int *);
extern int mpg123_read(mpg123_handle *,unsigned char *,size_t,size_t *);
#define MPG123_OK 0
#define MPG123_DONE (-12)
#define MPG123_NEW_FORMAT (-11)
#define MPG123_ENC_SIGNED_16 0xd0
#else
#include <mpg123.h>
#endif
#define W 1024
#define H 600
static volatile sig_atomic_t stopped;
static void stop(int s){(void)s;stopped=1;}
struct jpg_error {struct jpeg_error_mgr mgr;jmp_buf jump;};
static void jpg_fail(j_common_ptr c){struct jpg_error *e=(struct jpg_error*)c->err;longjmp(e->jump,1);}
static int regular(const char *p,off_t max){struct stat s;return !stat(p,&s)&&S_ISREG(s.st_mode)&&s.st_size>0&&s.st_size<=max;}
static int jpg(const char *in,const char *out){
 if(!regular(in,32*1024*1024))return 2;
 FILE *f=fopen(in,"rb");if(!f)return 2;
 struct jpeg_decompress_struct *c=calloc(1,sizeof(*c));struct jpg_error *e=calloc(1,sizeof(*e));
 unsigned char *dst=calloc(W*H,3);volatile int ok=0;
 if(!c||!e||!dst)goto finish;
 c->err=jpeg_std_error(&e->mgr);e->mgr.error_exit=jpg_fail;
 if(setjmp(e->jump))goto finish;
 jpeg_create_decompress(c);jpeg_stdio_src(c,f);
 if(jpeg_read_header(c,TRUE)!=JPEG_HEADER_OK)goto finish;
 if(!c->image_width||!c->image_height||c->image_width>8192||c->image_height>8192||(uint64_t)c->image_width*c->image_height>32000000ULL)goto finish;
 c->out_color_space=JCS_RGB;
 c->scale_num=1;c->scale_denom=1;
 while(c->scale_denom<8 && c->image_width/c->scale_denom>2*W && c->image_height/c->scale_denom>2*H)c->scale_denom*=2;
 jpeg_start_decompress(c);
 unsigned sw=c->output_width,sh=c->output_height,dw=W,dh=H;
 if(!sw||!sh||c->output_components!=3)goto finish;
 if((uint64_t)sw*H>(uint64_t)sh*W)dh=(unsigned)((uint64_t)sh*W/sw);else dw=(unsigned)((uint64_t)sw*H/sh);
 if(!dw)dw=1;if(!dh)dh=1;
 unsigned x0=(W-dw)/2,y0=(H-dh)/2,dy=0;
 JSAMPARRAY row=(*c->mem->alloc_sarray)((j_common_ptr)c,JPOOL_IMAGE,sw*3,1);
 while(c->output_scanline<sh && !stopped){
  unsigned y=c->output_scanline;
  if(jpeg_read_scanlines(c,row,1)!=1)goto finish;
  while(dy<dh && (uint64_t)dy*sh/dh==y){
   for(unsigned x=0;x<dw;x++)memcpy(dst+((size_t)(y0+dy)*W+x0+x)*3,row[0]+((uint64_t)x*sw/dw)*3,3);
   dy++;
  }
 }
 if(stopped||dy!=dh||!jpeg_finish_decompress(c))goto finish;
 {FILE *o=fopen(out,"wb");if(!o)goto finish;
 int n=fprintf(o,"P6\n1024 600\n255\n");size_t got=fwrite(dst,1,W*H*3,o);int closed=fclose(o);
 if(n==16&&got==W*H*3&&!closed)ok=1;}
finish:
 if(c&&c->mem)jpeg_destroy_decompress(c);free(c);free(e);free(dst);fclose(f);
 if(!ok)unlink(out);return ok?0:3;
}
static struct snd_interval *ival(struct snd_pcm_hw_params *p,unsigned n){return &p->intervals[n-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];}
static void exact(struct snd_pcm_hw_params *p,unsigned n,unsigned v){struct snd_interval *i=ival(p,n);i->min=i->max=v;i->integer=1;}
static void mask(struct snd_pcm_hw_params *p,unsigned n,unsigned v){struct snd_mask *m=&p->masks[n-SNDRV_PCM_HW_PARAM_FIRST_MASK];memset(m,0,sizeof(*m));m->bits[v/32]=1U<<(v%32);}
static int pcm(long rate,int channels){
 int f=open("/dev/snd/pcmC0D0p",O_RDWR|O_CLOEXEC|O_NOFOLLOW);if(f<0)return -1;
 struct snd_pcm_hw_params p={0};
 for(size_t n=0;n<sizeof(p.masks)/sizeof(p.masks[0]);n++)memset(&p.masks[n],255,sizeof(p.masks[n]));
 for(size_t n=0;n<sizeof(p.intervals)/sizeof(p.intervals[0]);n++)p.intervals[n].max=UINT_MAX;
 mask(&p,SNDRV_PCM_HW_PARAM_ACCESS,SNDRV_PCM_ACCESS_RW_INTERLEAVED);mask(&p,SNDRV_PCM_HW_PARAM_FORMAT,SNDRV_PCM_FORMAT_S16_LE);mask(&p,SNDRV_PCM_HW_PARAM_SUBFORMAT,SNDRV_PCM_SUBFORMAT_STD);
 exact(&p,SNDRV_PCM_HW_PARAM_CHANNELS,(unsigned)channels);exact(&p,SNDRV_PCM_HW_PARAM_RATE,(unsigned)rate);
 exact(&p,SNDRV_PCM_HW_PARAM_PERIOD_SIZE,PD10_PCM_PERIOD);exact(&p,SNDRV_PCM_HW_PARAM_BUFFER_SIZE,PD10_PCM_BUFFER);p.rmask=UINT_MAX;
 if(ioctl(f,SNDRV_PCM_IOCTL_HW_PARAMS,&p)<0)goto fail;
 struct snd_pcm_sw_params s={0};s.period_step=1;s.avail_min=PD10_PCM_PERIOD;s.start_threshold=PD10_PCM_PERIOD;s.stop_threshold=PD10_PCM_BUFFER;s.boundary=PD10_PCM_BUFFER;
 while(s.boundary<=((snd_pcm_uframes_t)LONG_MAX-PD10_PCM_BUFFER)/2)s.boundary*=2;
 if(ioctl(f,SNDRV_PCM_IOCTL_SW_PARAMS,&s)<0||ioctl(f,SNDRV_PCM_IOCTL_PREPARE)<0)goto fail;
 return f;
fail: {int save=errno;close(f);errno=save;return -1;}
}
struct pcm_sink { int fd; unsigned channels; uint64_t frames; };
static int pcm_write(struct pcm_sink *sink,const void *data,size_t frames){
 const unsigned char *p=data;unsigned retries=0;
 while(frames&&!stopped){
  struct snd_xferi a={.buf=(void*)p,.frames=frames};
  if(ioctl(sink->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&a)<0){
   if(errno==EINTR)continue;
   if(errno==EPIPE&&retries++<3&&ioctl(sink->fd,SNDRV_PCM_IOCTL_PREPARE)==0)continue;
   return -1;
  }
  if(a.result<=0||(size_t)a.result>frames)return -1;
  retries=0;frames-=(size_t)a.result;p+=(size_t)a.result*sink->channels*2U;sink->frames+=(uint64_t)a.result;
 }
 return stopped?-1:0;
}
static int resample_sink(void *ctx,const int16_t *p,size_t frames){return pcm_write(ctx,p,frames);}
static int play(const char *path,int test){
 if(!regular(path,128*1024*1024))return 2;
 if(mpg123_init()!=MPG123_OK)return 3;
 int err=0,rc=3,fd=-1,ch=0,enc=0;long rate=0;uint64_t total=0;int convert=0;struct pd10_resampler rs={0};struct pcm_sink sink={.fd=-1};
 mpg123_handle *m=mpg123_new(NULL,&err);unsigned char *buf=malloc(65536);
 if(!m||!buf||mpg123_open(m,path)!=MPG123_OK||mpg123_getformat(m,&rate,&ch,&enc)!=MPG123_OK)goto done;
 if((ch!=1&&ch!=2)||rate<8000||rate>48000||enc!=MPG123_ENC_SIGNED_16)goto done;
 if(!test){
  fd=pcm(rate,ch);
  if(fd<0&&(rate!=PD10_PCM_RATE||ch!=2)&&errno==EINVAL){
   fd=pcm(PD10_PCM_RATE,2);if(fd>=0){convert=1;if(pd10_resample_init(&rs,(unsigned)rate,(unsigned)ch))goto done;}
  }
  if(fd<0){fprintf(stderr,"MP3 PCM unavailable: %s\n",strerror(errno));rc=4;goto done;}
  sink.fd=fd;sink.channels=convert?2U:(unsigned)ch;
  fprintf(stderr,"MP3 PCM configured rate=%ld channels=%u buffer_frames=%u conversion=%s\n",convert?(long)PD10_PCM_RATE:rate,sink.channels,PD10_PCM_BUFFER,convert?"resampled-stereo":"native");
 }
 while(!stopped){size_t bytes=0;int x=mpg123_read(m,buf,65536,&bytes);
  if(bytes%((unsigned)ch*2))goto done;
  if(x==MPG123_NEW_FORMAT){long nr;int nc,ne;if(mpg123_getformat(m,&nr,&nc,&ne)!=MPG123_OK||nr!=rate||nc!=ch||ne!=enc)goto done;}
  if(x!=MPG123_OK&&x!=MPG123_DONE&&x!=MPG123_NEW_FORMAT)goto done;
  total+=bytes;
  if(fd>=0){
#if defined(PD10_NATIVE_AUDIO_TEST_VOLUME) && PD10_NATIVE_AUDIO_TEST_VOLUME
   /* Conservative initial output level: 25% of decoded S16LE samples. */
   for(size_t i=0;i<bytes;i+=2){int16_t v=(int16_t)((uint16_t)buf[i]|((uint16_t)buf[i+1]<<8));v/=4;buf[i]=(unsigned char)v;buf[i+1]=(unsigned char)((uint16_t)v>>8);}
#endif
   if(convert?pd10_resample_push(&rs,buf,bytes,resample_sink,&sink):pcm_write(&sink,buf,bytes/((unsigned)ch*2))){rc=5;goto done;}
  }
  if(x==MPG123_DONE){
   if(!total)goto done;
   if(fd>=0){
    if(convert&&pd10_resample_finish(&rs,resample_sink,&sink)){rc=5;goto done;}
    if(ioctl(fd,SNDRV_PCM_IOCTL_DRAIN)<0){rc=5;goto done;}
   }
   rc=0;break;
  }
  if(test&&total>=65536){rc=0;break;}
 }
 if(stopped)rc=130;
 if(!rc)printf("MP3 %s PASS rate=%ld channels=%d PCM_BYTES=%llu\n",test?"DECODE":"PLAYBACK",rate,ch,(unsigned long long)total);
 if(!rc&&!test)printf("PCM submitted frames=%llu (not audible-output verification)\n",(unsigned long long)sink.frames);
done:
 if(fd>=0){if(rc)ioctl(fd,SNDRV_PCM_IOCTL_DROP);close(fd);}free(buf);if(m)mpg123_delete(m);mpg123_exit();return rc;
}
int main(int argc,char **argv){struct sigaction sa={.sa_handler=stop};sigemptyset(&sa.sa_mask);sigaction(SIGTERM,&sa,NULL);sigaction(SIGINT,&sa,NULL);
 if(argc==4&&!strcmp(argv[1],"jpeg"))return jpg(argv[2],argv[3]);
 if(argc==3&&!strcmp(argv[1],"mp3-test"))return play(argv[2],1);
 if(argc==3&&!strcmp(argv[1],"mp3-play"))return play(argv[2],0);
 return 2;
}
