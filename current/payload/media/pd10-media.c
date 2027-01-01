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
#include <sys/file.h>
#include <sys/stat.h>
#include <sound/asound.h>
#include "pd10-pcm-resample.h"
#include "pd10-audio-diagnostics.h"
#include <jpeglib.h>
#ifdef PD10_HOST_MPG_ABI
/* Host CI has the runtime library but not development headers. Target
 * build uses the real Debian mpg123.h. These are public C API prototypes. */
typedef struct mpg123_handle_struct mpg123_handle;
extern int mpg123_init(void);extern void mpg123_exit(void);
extern mpg123_handle *mpg123_new(const char *,int *);extern void mpg123_delete(mpg123_handle *);
extern int mpg123_open(mpg123_handle *,const char *);extern int mpg123_getformat(mpg123_handle *,long *,int *,int *);
extern int mpg123_open_feed(mpg123_handle *);extern int mpg123_feed(mpg123_handle *,const unsigned char *,size_t);
extern int mpg123_read(mpg123_handle *,unsigned char *,size_t,size_t *);
#define MPG123_OK 0
#define MPG123_DONE (-12)
#define MPG123_NEW_FORMAT (-11)
#define MPG123_NEED_MORE (-10)
#define MPG123_ENC_SIGNED_16 0xd0
#else
#include <mpg123.h>
#endif
#define W 1024
#define H 600
static volatile sig_atomic_t stopped;
static void stop(int s){(void)s;stopped=1;}
static int regular(const char *p,off_t max){struct stat s;return !stat(p,&s)&&S_ISREG(s.st_mode)&&s.st_size>0&&s.st_size<=max;}
#include "pd10-photo.h"
/* Internal PCM owner: never block on a busy sound device, never follow a link. */
static int pcm_owner_acquire(const char*lockpath,const char*prioritypath,int alarm_cmd){
 if(!alarm_cmd&&access(prioritypath,F_OK)==0)return -1;
 int fd=open(lockpath,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
 if(fd<0)return -1;
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&077)||flock(fd,LOCK_EX|LOCK_NB)){close(fd);return -1;}
 if(!alarm_cmd&&access(prioritypath,F_OK)==0){close(fd);return -1;}
 return fd;
}
static struct snd_interval *ival(struct snd_pcm_hw_params *p,unsigned n){return &p->intervals[n-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];}
static void exact(struct snd_pcm_hw_params *p,unsigned n,unsigned v){struct snd_interval *i=ival(p,n);i->min=i->max=v;i->integer=1;}
static void mask(struct snd_pcm_hw_params *p,unsigned n,unsigned v){struct snd_mask *m=&p->masks[n-SNDRV_PCM_HW_PARAM_FIRST_MASK];memset(m,0,sizeof(*m));m->bits[v/32]=1U<<(v%32);}
static const char *pcm_setup_stage="not-started", *pcm_io_stage="not-started";
static int pcm_setup_failed(const char *source){
 int error=errno,rc=stopped?130:error==EBUSY?75:
  (error==ENOENT||error==ENODEV||error==ENXIO)?4:6;
 fprintf(stderr,"%s PCM setup failed: stage=%s errno=%d (%s) result=%d\n",
         source,pcm_setup_stage,error,strerror(error),rc);
 pd10_audio_dump_diagnostics(stderr);errno=error;return rc;
}
static void pcm_transfer_failed(const char *source){
 int error=errno;
 fprintf(stderr,"%s PCM transfer failed: stage=%s errno=%d (%s)\n",
         source,pcm_io_stage,error,strerror(error));
 pd10_audio_dump_diagnostics(stderr);errno=error;
}
static volatile sig_atomic_t matrix_expired;
static void matrix_timeout(int signal_number)
{
 (void)signal_number;
 matrix_expired=1;
}
static unsigned pcm_test_variant; /* process-local; normal MP3 and alarm use D0 */
/* The command entry point enables this only for regular playback/test tone. */
static int pcm_preemptible;
static int pcm_is_bt_a2dp;
static int pcm(long rate,int channels){
 pcm_is_bt_a2dp=0;
 if(pcm_preemptible&&channels==2&&access("/run/pd10/bt-a2dp.pcm",F_OK)==0){
  pcm_setup_stage="BT_A2DP_OPEN";
  int afd=open("/run/pd10/bt-a2dp.pcm",O_WRONLY|O_NONBLOCK|O_CLOEXEC);
  if(afd>=0){pcm_is_bt_a2dp=1;pcm_setup_stage="READY";return afd;}
 }
 pcm_setup_stage="OPEN";
 static const char *const devices[]={"/dev/snd/pcmC0D0p","/dev/snd/pcmC0D1p","/dev/snd/pcmC0D2p",
  "/dev/snd/pcmC0D3p","/dev/snd/pcmC0D4p","/dev/snd/pcmC0D5p"};
 if(pcm_test_variant>=sizeof devices/sizeof devices[0]){errno=EINVAL;return -1;}
 const char *device=devices[pcm_test_variant];
 int f=open(device,O_RDWR|O_CLOEXEC|O_NOFOLLOW);if(f<0)return -1;
 struct snd_pcm_hw_params p={0};
 for(size_t n=0;n<sizeof(p.masks)/sizeof(p.masks[0]);n++)memset(&p.masks[n],255,sizeof(p.masks[n]));
 for(size_t n=0;n<sizeof(p.intervals)/sizeof(p.intervals[0]);n++)p.intervals[n].max=UINT_MAX;
 mask(&p,SNDRV_PCM_HW_PARAM_ACCESS,SNDRV_PCM_ACCESS_RW_INTERLEAVED);mask(&p,SNDRV_PCM_HW_PARAM_FORMAT,SNDRV_PCM_FORMAT_S16_LE);mask(&p,SNDRV_PCM_HW_PARAM_SUBFORMAT,SNDRV_PCM_SUBFORMAT_STD);
 exact(&p,SNDRV_PCM_HW_PARAM_CHANNELS,(unsigned)channels);exact(&p,SNDRV_PCM_HW_PARAM_RATE,(unsigned)rate);
 exact(&p,SNDRV_PCM_HW_PARAM_PERIOD_SIZE,PD10_PCM_PERIOD);exact(&p,SNDRV_PCM_HW_PARAM_BUFFER_SIZE,PD10_PCM_BUFFER);p.rmask=UINT_MAX;
 pcm_setup_stage="HW_PARAMS";
 if(ioctl(f,SNDRV_PCM_IOCTL_HW_PARAMS,&p)<0)goto fail;
 struct snd_pcm_sw_params s={0};s.period_step=1;s.avail_min=PD10_PCM_PERIOD;s.start_threshold=PD10_PCM_PERIOD;s.stop_threshold=PD10_PCM_BUFFER;s.boundary=PD10_PCM_BUFFER;
 while(s.boundary<=((snd_pcm_uframes_t)LONG_MAX-PD10_PCM_BUFFER)/2)s.boundary*=2;
 pcm_setup_stage="SW_PARAMS";
 if(ioctl(f,SNDRV_PCM_IOCTL_SW_PARAMS,&s)<0)goto fail;
 pcm_setup_stage="PREPARE";
 if(ioctl(f,SNDRV_PCM_IOCTL_PREPARE)<0)goto fail;
 pcm_setup_stage="READY";
 return f;
fail: {int save=errno;close(f);errno=save;return -1;}
}
struct pcm_sink { int fd; unsigned channels; uint64_t frames, frame_limit; };
static int pcm_write(struct pcm_sink *sink,const void *data,size_t frames){
 const unsigned char *p=data;unsigned retries=0;
 if(sink->frame_limit&&frames>sink->frame_limit-sink->frames)
  frames=(size_t)(sink->frame_limit-sink->frames);
 while(frames&&!stopped&&!matrix_expired){
  if(pcm_preemptible&&access("/run/pd10/alarm-pcm-priority",F_OK)==0){stopped=1;errno=EINTR;return -1;}
  if(pcm_is_bt_a2dp){
   size_t bytes=frames*sink->channels*2U,off=0;
   while(off<bytes&&!stopped&&!matrix_expired){
    if(pcm_preemptible&&access("/run/pd10/alarm-pcm-priority",F_OK)==0){stopped=1;errno=EINTR;return -1;}
    ssize_t nw=write(sink->fd,p+off,bytes-off);
    if(nw>0){off+=(size_t)nw;continue;}
    if(nw<0&&(errno==EAGAIN||errno==EINTR)){struct timespec ts={0,2000000L};nanosleep(&ts,NULL);continue;}
    if(nw<0)return -1;
    errno=EIO;return -1;
   }
   if(stopped||matrix_expired){errno=EINTR;return -1;}
   sink->frames+=frames;return 0;
  }
  struct snd_xferi a={.buf=(void*)p,.frames=frames};
  pcm_io_stage="WRITEI";
  int result=ioctl(sink->fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&a);
  int error=result<0?errno:a.result<0?(int)-a.result:0;
  if(error){
   if(error==EINTR)continue;
   if(error==EPIPE&&retries++<3){
    if(stopped){errno=EINTR;return -1;}
    pcm_io_stage="XRUN_PREPARE";
    if(ioctl(sink->fd,SNDRV_PCM_IOCTL_PREPARE)==0)continue;
    return -1; /* Preserve the failed PREPARE errno. */
   }
   errno=error;return -1;
  }
  if(a.result==0){errno=EIO;return -1;}
  if((size_t)a.result>frames){errno=EPROTO;return -1;}
  retries=0;frames-=(size_t)a.result;p+=(size_t)a.result*sink->channels*2U;sink->frames+=(uint64_t)a.result;
 }
 if(stopped||matrix_expired){errno=EINTR;return -1;}return 0;
}
static int resample_sink(void *ctx,const int16_t *p,size_t frames){return pcm_write(ctx,p,frames);}
static int16_t scale_alarm_sample(int16_t sample,unsigned volume){
 int32_t scaled=(int32_t)sample*(int32_t)volume/25;
 if(volume>25){
  int32_t magnitude=scaled<0?-scaled:scaled;
  const int32_t threshold=24576,headroom=8191;
  if(magnitude>threshold){
   int32_t excess=magnitude-threshold;
   magnitude=threshold+headroom*excess/(excess+headroom);
   scaled=scaled<0?-magnitude:magnitude;
  }
 }
 return (int16_t)scaled;
}
static int16_t scale_linear_sample(int16_t sample,unsigned volume){
 if(volume>=100)return sample;
 if(volume==0)return 0;
 return (int16_t)((int32_t)sample*(int32_t)volume/100);
}
/* Non-blocking live volume reader for local speaker playback (0..100).
 * Never used for offline alarms (alarm volume remains explicit and immutable). */
static unsigned read_live_local_volume(unsigned fallback){
 int fd=open("/run/pd10/local-volume.txt",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0)return fallback;
 struct stat st;
 char b[16];
 ssize_t n=-1;
 if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<(off_t)sizeof b)
  n=read(fd,b,sizeof b-1);
 close(fd);
 if(n<=0)return fallback;
 b[n]=0;
 char *end=NULL;
 errno=0;
 long v=strtol(b,&end,10);
 if(errno||end==b||v<0||v>100)return fallback;
 while(*end=='\r'||*end=='\n'||*end==' ')end++;
 return *end==0?(unsigned)v:fallback;
}
/* PD10 has one speaker. Keep both source channels audible on either DAC lane;
 * average in 32 bits so equal full-scale samples cannot wrap or clip. Keep the
 * diagnostic left/right masks separate from this local MP3-only conversion. */
static void mp3_stereo_to_mono(unsigned char *p,size_t bytes){
 for(size_t i=0;i<bytes;i+=4){
  int32_t left=(int16_t)((uint16_t)p[i]|((uint16_t)p[i+1]<<8));
  int32_t right=(int16_t)((uint16_t)p[i+2]|((uint16_t)p[i+3]<<8));
  int16_t mono=(int16_t)((left+right)/2);
  p[i]=p[i+2]=(unsigned char)mono;
  p[i+1]=p[i+3]=(unsigned char)((uint16_t)mono>>8);
 }
}
static int play_segment(const char *path,int test,unsigned seconds,unsigned volume){
 if(!regular(path,128*1024*1024))return 2;
 if(volume<1||volume>100)return 2;
 if(mpg123_init()!=MPG123_OK)return 3;
 int err=0,rc=3,fd=-1,ch=0,enc=0;long rate=0;uint64_t total=0;int convert=0;struct pd10_resampler rs={0};struct pcm_sink sink={.fd=-1};
 mpg123_handle *m=mpg123_new(NULL,&err);unsigned char *buf=malloc(65536);
 if(!m||!buf||mpg123_open(m,path)!=MPG123_OK||mpg123_getformat(m,&rate,&ch,&enc)!=MPG123_OK)goto done;
 if((ch!=1&&ch!=2)||rate<8000||rate>48000||enc!=MPG123_ENC_SIGNED_16){fprintf(stderr,"MP3 unsupported format: rate=%ld channels=%d encoding=%d\n",rate,ch,enc);goto done;}
 fprintf(stderr,"MP3 source: rate=%ld channels=%d encoding=%d\n",rate,ch,enc);
 if(!test){
  convert=rate!=PD10_PCM_RATE||ch!=2;
  if(convert&&pd10_resample_init(&rs,(unsigned)rate,(unsigned)ch))goto done;
  fd=pcm(PD10_PCM_RATE,2);
  if(fd<0){rc=pcm_setup_failed("MP3");goto done;}
  sink.fd=fd;sink.channels=2;
  sink.frame_limit=(uint64_t)seconds*PD10_PCM_RATE;
  fprintf(stderr,"MP3 PCM configured rate=%ld channels=%u buffer_frames=%u conversion=%s mix=%s\n",convert?(long)PD10_PCM_RATE:rate,sink.channels,PD10_PCM_BUFFER,convert?"resampled-stereo":"native",ch==2?"stereo-to-dual-mono":"mono");
 }
 unsigned vol_ticks=0;
 unsigned cur_vol=pcm_preemptible?read_live_local_volume(volume):volume;
 while(!stopped&&!matrix_expired){size_t bytes=0;int x=mpg123_read(m,buf,65536,&bytes);
  if(bytes%((unsigned)ch*2))goto done;
  if(x==MPG123_NEW_FORMAT){long nr;int nc,ne;if(mpg123_getformat(m,&nr,&nc,&ne)!=MPG123_OK||nr!=rate||nc!=ch||ne!=enc)goto done;}
  if(x!=MPG123_OK&&x!=MPG123_DONE&&x!=MPG123_NEW_FORMAT)goto done;
  total+=bytes;
  if(fd>=0){
   if(ch==2)mp3_stereo_to_mono(buf,bytes);
#if defined(PD10_NATIVE_AUDIO_TEST_VOLUME) && PD10_NATIVE_AUDIO_TEST_VOLUME
   /* Conservative initial output level: 25% of decoded S16LE samples. */
   for(size_t i=0;i<bytes;i+=2){int16_t v=(int16_t)((uint16_t)buf[i]|((uint16_t)buf[i+1]<<8));v/=4;buf[i]=(unsigned char)v;buf[i+1]=(unsigned char)((uint16_t)v>>8);}
#endif
   if(pcm_preemptible){
    if((vol_ticks++&7U)==0)cur_vol=read_live_local_volume(volume);
    if(cur_vol<100)for(size_t i=0;i<bytes;i+=2){
     int16_t v=(int16_t)((uint16_t)buf[i]|((uint16_t)buf[i+1]<<8));
     v=scale_linear_sample(v,cur_vol);
     buf[i]=(unsigned char)v;buf[i+1]=(unsigned char)((uint16_t)v>>8);
    }
   }else if(volume<100)for(size_t i=0;i<bytes;i+=2){
    int16_t v=(int16_t)((uint16_t)buf[i]|((uint16_t)buf[i+1]<<8));
    v=scale_alarm_sample(v,volume);
    buf[i]=(unsigned char)v;buf[i+1]=(unsigned char)((uint16_t)v>>8);
   }
   if(convert?pd10_resample_push(&rs,buf,bytes,resample_sink,&sink):pcm_write(&sink,buf,bytes/((unsigned)ch*2))){rc=5;goto done;}
  }
  if(x==MPG123_DONE||(sink.frame_limit&&sink.frames==sink.frame_limit)){
   if(!total)goto done;
   if(fd>=0){
    if(x==MPG123_DONE&&convert&&pd10_resample_finish(&rs,resample_sink,&sink)){rc=5;goto done;}
    pcm_io_stage="DRAIN";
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
 /* SIGTERM is used for STOP/NEXT and before giving the SD card to the PC.
  * A cancelled blocking WRITEI/DRAIN must not become a decoder/playback fault
  * just because the error path jumps directly here. */
 if(stopped)rc=130;
 if(fd>=0){
  int error=errno;
  if(rc)ioctl(fd,SNDRV_PCM_IOCTL_DROP);
  close(fd);errno=error;
  if(rc==5)pcm_transfer_failed("MP3");
  else pd10_audio_dump_diagnostics(stderr);
 }
 free(buf);if(m)mpg123_delete(m);mpg123_exit();return rc;
}
static int play(const char *path,int test){return play_segment(path,test,0,100);}
static int play_stream(unsigned volume){
 if(volume>100)return 2;
 if(mpg123_init()!=MPG123_OK)return 3;
 int err=0,rc=3,fd=-1,ch=0,enc=0,have_fmt=0,eof=0;long rate=0;int convert=0;
 unsigned cur_vol=read_live_local_volume(volume),vol_ticks=0,err_streak=0;
 struct pd10_resampler rs={0};struct pcm_sink sink={.fd=-1};
 mpg123_handle *m=mpg123_new(NULL,&err);
 unsigned char *inbuf=malloc(16384),*outbuf=malloc(65536);
 if(!m||!inbuf||!outbuf||mpg123_open_feed(m)!=MPG123_OK)goto done;
 while(!stopped&&!matrix_expired){
  if(!eof){
   ssize_t got=read(STDIN_FILENO,inbuf,16384);
   if(got<0&&errno==EINTR)continue;
   if(got<=0)eof=1;
   else if(mpg123_feed(m,inbuf,(size_t)got)!=MPG123_OK){rc=3;goto done;}
  }
  while(!stopped&&!matrix_expired){
   size_t bytes=0;
   int x=mpg123_read(m,outbuf,65536,&bytes);
   if(x==MPG123_NEW_FORMAT){
    if(mpg123_getformat(m,&rate,&ch,&enc)!=MPG123_OK||
       (ch!=1&&ch!=2)||rate<8000||rate>48000||enc!=MPG123_ENC_SIGNED_16){rc=3;goto done;}
    if(!have_fmt){
     convert=rate!=PD10_PCM_RATE||ch!=2;
     if(convert&&pd10_resample_init(&rs,(unsigned)rate,(unsigned)ch)){rc=3;goto done;}
     fd=pcm(PD10_PCM_RATE,2);
     if(fd<0){rc=pcm_setup_failed("RADIO");goto done;}
     sink.fd=fd;sink.channels=2;sink.frame_limit=0;have_fmt=1;
     fprintf(stderr,"RADIO stream PCM ready rate=%ld ch=%d\n",rate,ch);
    }
    continue;
   }
   if(bytes&&have_fmt){
    err_streak=0;
    if(bytes%((unsigned)ch*2)){rc=3;goto done;}
    if(ch==2)mp3_stereo_to_mono(outbuf,bytes);
    if((vol_ticks++&7U)==0)cur_vol=read_live_local_volume(volume);
    if(cur_vol<100)for(size_t i=0;i<bytes;i+=2){
     int16_t v=(int16_t)((uint16_t)outbuf[i]|((uint16_t)outbuf[i+1]<<8));
     v=scale_linear_sample(v,cur_vol);
     outbuf[i]=(unsigned char)v;outbuf[i+1]=(unsigned char)((uint16_t)v>>8);
    }
    if(convert?pd10_resample_push(&rs,outbuf,bytes,resample_sink,&sink):pcm_write(&sink,outbuf,bytes/((unsigned)ch*2))){rc=5;goto done;}
   }
   if(x==MPG123_NEED_MORE)break;
   if(x==MPG123_DONE){rc=have_fmt?0:3;goto finish;}
   if(x!=MPG123_OK){
    /* Live internet radio streams can carry occasional corrupt MP3 frames;
     * let libmpg123 resync instead of aborting playback on the first glitch. */
    if(++err_streak>64U){rc=3;goto done;}
    continue;
   }
  }
  if(eof){rc=have_fmt?0:3;break;}
 }
 finish:
 if(stopped)rc=130;
 if(!rc&&fd>=0){
  if(convert)pd10_resample_finish(&rs,resample_sink,&sink);
  (void)ioctl(fd,SNDRV_PCM_IOCTL_DRAIN);
 }
 done:
 if(stopped)rc=130;
 if(fd>=0){
  if(rc)ioctl(fd,SNDRV_PCM_IOCTL_DROP);
  close(fd);
 }
 free(inbuf);free(outbuf);if(m)mpg123_delete(m);mpg123_exit();
 return rc;
}
/* Quarter-wave lookup with interpolation: a continuous diagnostic sine needs
 * no floating point on the ARM target. Phase is measured in sample-rate units,
 * so 440/1000 Hz remain exact at both supported PCM rates (44100 and 48000). */
static int32_t sine_point(unsigned index){
 static const int16_t quarter[65]={
  0,804,1608,2410,3212,4011,4808,5602,
  6393,7179,7962,8739,9512,10278,11039,11793,
  12539,13279,14010,14732,15446,16151,16846,17530,
  18204,18868,19519,20159,20787,21403,22005,22594,
  23170,23731,24279,24811,25329,25832,26319,26790,
  27245,27683,28105,28510,28898,29268,29621,29956,
  30273,30571,30852,31113,31356,31580,31785,31971,
  32137,32285,32412,32521,32609,32678,32728,32757,32767
 };
 index&=255U;unsigned quadrant=index/64U,at=index%64U;
 int32_t value=quarter[(quadrant&1U)?64U-at:at];
 return (quadrant&2U)?-value:value;
}
static int32_t sine_sample(unsigned phase){
 unsigned scaled=phase*256U,index=scaled/PD10_PCM_RATE;
 int32_t first=sine_point(index),next=sine_point(index+1);
 return first+(next-first)*(int32_t)(scaled%PD10_PCM_RATE)/(int32_t)PD10_PCM_RATE;
}
enum tone_envelope { TONE_CONTINUOUS, TONE_ALARM, TONE_IMPULSES };
static int tone_signal_volume(unsigned seconds,int envelope_type,unsigned channel_mask,unsigned frequency,unsigned alarm_volume){
 int ramp=envelope_type==TONE_ALARM;
 int impulses=envelope_type==TONE_IMPULSES;
 if(!channel_mask||(channel_mask&~3U)||frequency>=PD10_PCM_RATE/2U||(ramp&&(alarm_volume<1||alarm_volume>70))){errno=EINVAL;return 2;}
 int fd=pcm(PD10_PCM_RATE,2);if(fd<0)return pcm_setup_failed("Tone");
 fprintf(stderr,"PCM_TEST_CHANNELS=%s DURATION_SECONDS=%u LEVEL_PERCENT=%u SIGNAL=%s FREQUENCY_HZ=%u ENVELOPE=%s\n",
         channel_mask==1?"LEFT":channel_mask==2?"RIGHT":"STEREO",seconds,ramp?(alarm_volume*5U+24U)/25U:(impulses||frequency)?20U:0U,
         ramp?"TRIANGLE":impulses?"IMPULSES":frequency?"SINE":"SILENCE",ramp?880U:frequency,
         ramp?"PULSE_300MS_1000MS":impulses?"SINGLE_FRAME_EVERY_250MS":"CONTINUOUS");
 struct pcm_sink sink={.fd=fd,.channels=2};int16_t samples[PD10_PCM_PERIOD*2];
 const uint64_t limit=seconds?(uint64_t)seconds*PD10_PCM_RATE:UINT64_MAX;
 const uint32_t step=ramp?(880U*32768U)/PD10_PCM_RATE:frequency;uint32_t phase=0;uint64_t frame=0;int rc=0;
 while(!stopped&&!matrix_expired&&frame<limit){
  size_t count=PD10_PCM_PERIOD;if(limit-frame<count)count=(size_t)(limit-frame);
  for(size_t i=0;i<count;i++){
   uint64_t at=frame+i,fade=PD10_PCM_RATE/100;int32_t wave;unsigned envelope;
   if(ramp){
    /* Preserve the offline alarm's 880 Hz pulse and 5 -> 25% ramp. */
    if(phase<16384)wave=(int32_t)phase*4-32768;
    else wave=98304-(int32_t)phase*4;
    uint64_t within=at%PD10_PCM_RATE,end=PD10_PCM_RATE*30/100;
    envelope=within>=end?0:within<fade?(unsigned)(within*100/fade):
             within>end-fade?(unsigned)((end-within)*100/fade):100U;
    phase=(phase+step)&32767U;
   }else if(impulses){
    wave=at%(PD10_PCM_RATE/4U)==0 ? 32767 : 0;
    envelope=100;
   }else{
    wave=frequency?sine_sample(phase):0;
    envelope=at<fade?(unsigned)(at*100/fade):
             limit-at<=fade?(unsigned)((limit-at-1)*100/fade):100U;
    phase+=step;if(phase>=PD10_PCM_RATE)phase-=PD10_PCM_RATE;
   }
   unsigned base=ramp?5U+(unsigned)((at/PD10_PCM_RATE<60?at/PD10_PCM_RATE:60)*20/60):20U;
   unsigned level=ramp?(base*alarm_volume+12U)/25U:base;
   int16_t sample=(int16_t)(wave*(int)level*(int)envelope/10000);
   samples[2*i]=(channel_mask&1)?sample:0;samples[2*i+1]=(channel_mask&2)?sample:0;
  }
  if(pcm_write(&sink,samples,count)){rc=5;break;}
  frame+=count;
 }
 if(stopped)rc=130;
 if(matrix_expired)rc=124;
 if(!rc){pcm_io_stage="DRAIN";if(ioctl(fd,SNDRV_PCM_IOCTL_DRAIN)<0)rc=stopped?130:5;}
 if(stopped)rc=130;
 int error=errno;
 if(rc)ioctl(fd,SNDRV_PCM_IOCTL_DROP);
 close(fd);errno=error;
 if(rc==5)pcm_transfer_failed("Tone");
 else pd10_audio_dump_diagnostics(stderr);
 if(!rc)printf("Tone submitted frames=%llu (not audible-output verification)\n",(unsigned long long)sink.frames);
 return rc;
}
static int tone_signal(unsigned seconds,int envelope_type,unsigned channel_mask,unsigned frequency){
 return tone_signal_volume(seconds,envelope_type,channel_mask,frequency,25);
}
static inline int tone_channels(unsigned seconds,int ramp,unsigned channel_mask){return tone_signal(seconds,ramp,channel_mask,ramp?880U:440U);}
static inline int tone(unsigned seconds,int ramp){return tone_channels(seconds,ramp,3);}
/* Keep the alarm's PCM ownership across repeated tracks. A missing or corrupt
 * cached file falls back to the built-in tone, while STOP never starts a tone.
 * A missing/broken PCM setup or busy owner cannot be repaired by reopening
 * the same device through the tone path. Preserve the actionable result. */
static int alarm_mp3(const char *path,unsigned volume){
 while(!stopped){
  int rc=play_segment(path,0,0,volume);
  if(stopped||rc==130)return 130;
  if(rc==0)continue;
  if(rc==4||rc==6||rc==75)return rc;
  return tone_signal_volume(0,TONE_ALARM,3,880,volume);
 }
 return 130;
}
/* Every stage uses the existing exclusive PCM lock and alarm preemption.
 * A successful software transfer never means that sound was heard. */
struct matrix_signal {
 const char *name;
 unsigned seconds, channels, hz;
 enum tone_envelope envelope;
};
static void matrix_publish_stage(unsigned device,const struct matrix_signal *signal)
{
 char tmp[]="/run/pd10/.audio-matrix-XXXXXX";
 int fd=mkstemp(tmp);
 if(fd<0)return;
 FILE *f=fdopen(fd,"w");
 if(!f){close(fd);unlink(tmp);return;}
 int ok=fprintf(f,"D%u %s %s / %s\n",device,
        device==3||device==5?"SYSRAM":"DRAM",device>=4?"IRQ1":"POLL",signal->name)>0;
 if(fclose(f)!=0)ok=0;
 if(ok)rename(tmp,"/run/pd10/audio-matrix-stage.txt");
 unlink(tmp);
}
static void matrix_clock_snapshot(void)
{
 static const char *const paths[]={
  "/sys/devices/system/clocksource/clocksource0/current_clocksource",
  "/sys/devices/system/clockevents/clockevent0/current_device",
 };
 static const char *const labels[]={"CLOCKSOURCE","CLOCKEVENT"};
 char line[256];
 for(unsigned i=0;i<sizeof paths/sizeof paths[0];i++){
  FILE *f=fopen(paths[i],"r");
  if(f){
   if(fgets(line,sizeof line,f)){
    line[strcspn(line,"\r\n")]=0;
    fprintf(stderr,"MATRIX_%s=%s\n",labels[i],line);
   }
   fclose(f);
  }
 }
 FILE *f=fopen("/proc/interrupts","r");
 if(!f)return;
 while(fgets(line,sizeof line,f)){
  const char *sysirq=strstr(line,"MT_SYSIRQ");
  if((sysirq&&strtoul(sysirq+strlen("MT_SYSIRQ"),NULL,10)==57)||
     strstr(line,"mtk-clkevt")||strstr(line,"timer@c1002000")||
     strstr(line,"local_timer")||strstr(line,"pd10-afe-irq1"))
   fprintf(stderr,"MATRIX_INTERRUPT %s",line);
 }
 fclose(f);
}
enum { MATRIX_UNSAFE_STOP=74 };
static int matrix_result(unsigned device,const char *name,int rc,int *first,
                         int (*safe_to_retry)(void),FILE *results)
{
 alarm(0);
 if(stopped)rc=130;
 else if(matrix_expired)rc=124;
 matrix_expired=0;
 if(rc!=130&&rc!=75&&!safe_to_retry()){
  fprintf(stderr,"MATRIX_UNSAFE_STOP DEVICE=D%u SIGNAL=%s STAGE_RC=%d\n",device,name,rc);
  rc=MATRIX_UNSAFE_STOP;
 }
 fprintf(stderr,"MATRIX_RESULT DEVICE=D%u SIGNAL=%s RC=%d AUDIBILITY=UNVERIFIED\n",device,name,rc);
 if(results&&(fprintf(results,"MATRIX_RESULT DEVICE=D%u SIGNAL=%s RC=%d AUDIBILITY=UNVERIFIED\n",device,name,rc)<0||
              pd10_audio_matrix_evidence(results)<0)){
  fprintf(stderr,"MATRIX_RESULTS_WRITE_ERROR errno=%d\n",errno);
  if(!*first)*first=5;
 }
 if(rc&&!*first)*first=rc;
 return rc;
}
static int audio_matrix(int (*run)(unsigned,int,unsigned,unsigned),
                        void (*stage)(unsigned,const struct matrix_signal *),
                        int (*safe_to_retry)(void),const char *mp3,FILE *results)
{
 static const unsigned devices[]={4,5,3,0};
 static const struct matrix_signal signals[]={
  {"MONO_440",3,3,440,TONE_CONTINUOUS},
  {"MONO_1000",3,3,1000,TONE_CONTINUOUS},
  {"SILENCE",1,3,0,TONE_CONTINUOUS},
  {"IMPULSES",1,3,0,TONE_IMPULSES},
  {"LEFT_440",1,1,440,TONE_CONTINUOUS},
  {"RIGHT_440",1,2,440,TONE_CONTINUOUS},
 };
 static const struct matrix_signal alarm_signal={"ALARM_TONE",3,3,880,TONE_ALARM};
 static const struct matrix_signal mp3_signal={"MP3",3,3,0,TONE_CONTINUOUS};
 unsigned pass=0,fail=0,skip=0,unavailable=0;
 int first=0;
 matrix_clock_snapshot();
 for(unsigned j=0;j<sizeof signals/sizeof signals[0];j++){
  const struct matrix_signal *signal=&signals[j];
  for(unsigned i=0;i<sizeof devices/sizeof devices[0];i++){
   if(stopped){first=130;goto done;}
   pcm_test_variant=devices[i];
   if(unavailable&(1U<<i)){
    fprintf(stderr,"MATRIX_SKIP DEVICE=D%u SIGNAL=%s REASON=setup_failed\n",devices[i],signal->name);
    if(results)fprintf(results,"MATRIX_SKIP DEVICE=D%u SIGNAL=%s REASON=setup_failed\n",devices[i],signal->name);
    skip++;continue;
   }
   stage(devices[i],signal);
   fprintf(stderr,"MATRIX_BEGIN DEVICE=D%u SIGNAL=%s FORMAT=S16_LE CHANNELS=2\n",devices[i],signal->name);
   alarm(signal->seconds+5);
   int rc=matrix_result(devices[i],signal->name,
                        run(signal->seconds,signal->envelope,signal->channels,signal->hz),&first,safe_to_retry,results);
   if(!rc){pass++;continue;}
   fail++;
   if(rc==130||rc==75||rc==MATRIX_UNSAFE_STOP){first=rc;goto done;}
   if(rc==4||rc==6)unavailable|=1U<<i;
  }
 }
 if(stopped){first=130;goto done;}
 pcm_test_variant=0;
 stage(0,&alarm_signal);
 fprintf(stderr,"MATRIX_BEGIN DEVICE=D0 SIGNAL=ALARM_TONE\n");
 alarm(alarm_signal.seconds+5);
 int rc=matrix_result(0,alarm_signal.name,
                      run(alarm_signal.seconds,alarm_signal.envelope,alarm_signal.channels,alarm_signal.hz),&first,safe_to_retry,results);
 if(rc){
  fail++;
  if(rc==130||rc==75||rc==MATRIX_UNSAFE_STOP){first=rc;goto done;}
 }else pass++;
 if(mp3){
  stage(0,&mp3_signal);
  fprintf(stderr,"MATRIX_BEGIN DEVICE=D0 SIGNAL=MP3\n");
  alarm(mp3_signal.seconds+8);
  rc=matrix_result(0,mp3_signal.name,play_segment(mp3,0,mp3_signal.seconds,100),&first,safe_to_retry,results);
  if(rc)fail++;else pass++;
  if(rc==130||rc==75||rc==MATRIX_UNSAFE_STOP)first=rc;
 }else{
  fprintf(stderr,"MATRIX_SKIP DEVICE=D0 SIGNAL=MP3 REASON=missing_fixture\n");
  if(results)fprintf(results,"MATRIX_SKIP DEVICE=D0 SIGNAL=MP3 REASON=missing_fixture\n");
  skip++;
 }
done:
 pcm_test_variant=0;
 if(stopped)first=130;
 matrix_clock_snapshot();
 if(results&&fprintf(results,"MATRIX_SUMMARY SOFTWARE_PASS=%u FAIL=%u SKIP=%u AUDIBILITY=UNVERIFIED\n",pass,fail,skip)<0&&!first)
  first=5;
 fprintf(stderr,"MATRIX_SUMMARY SOFTWARE_PASS=%u FAIL=%u SKIP=%u AUDIBILITY=UNVERIFIED\n",pass,fail,skip);
 return first;
}

static int parse_alarm_volume(const char *text,unsigned *volume){
 if(!text||!text[0]||!volume)return 0;
 for(const char *p=text;*p;p++)if(*p<'0'||*p>'9')return 0;
 char *end=NULL;errno=0;unsigned long value=strtoul(text,&end,10);
 if(errno||end==text||*end||value<1||value>70)return 0;
 *volume=(unsigned)value;return 1;
}
static int mic_test(unsigned seconds){
 if(!seconds||seconds>10)return 2;
 pcm_setup_stage="OPEN";
 int f=open("/dev/snd/pcmC0D0c",O_RDWR|O_CLOEXEC|O_NOFOLLOW);
 if(f<0)return pcm_setup_failed("Mic");
 struct snd_pcm_hw_params p={0};
 for(size_t n=0;n<sizeof(p.masks)/sizeof(p.masks[0]);n++)memset(&p.masks[n],255,sizeof(p.masks[n]));
 for(size_t n=0;n<sizeof(p.intervals)/sizeof(p.intervals[0]);n++)p.intervals[n].max=UINT_MAX;
 mask(&p,SNDRV_PCM_HW_PARAM_ACCESS,SNDRV_PCM_ACCESS_RW_INTERLEAVED);
 mask(&p,SNDRV_PCM_HW_PARAM_FORMAT,SNDRV_PCM_FORMAT_S16_LE);
 mask(&p,SNDRV_PCM_HW_PARAM_SUBFORMAT,SNDRV_PCM_SUBFORMAT_STD);
 exact(&p,SNDRV_PCM_HW_PARAM_CHANNELS,2U);
 exact(&p,SNDRV_PCM_HW_PARAM_RATE,16000U);
 exact(&p,SNDRV_PCM_HW_PARAM_PERIOD_SIZE,512U);
 exact(&p,SNDRV_PCM_HW_PARAM_BUFFER_SIZE,2048U);
 p.rmask=UINT_MAX;
 pcm_setup_stage="HW_PARAMS";
 if(ioctl(f,SNDRV_PCM_IOCTL_HW_PARAMS,&p)<0){int rc=pcm_setup_failed("Mic");close(f);return rc;}
 struct snd_pcm_sw_params s={0};
 s.period_step=1;s.avail_min=512;s.start_threshold=1;s.stop_threshold=2048;s.boundary=2048;
 while(s.boundary<=((snd_pcm_uframes_t)LONG_MAX-2048U)/2U)s.boundary*=2;
 pcm_setup_stage="SW_PARAMS";
 if(ioctl(f,SNDRV_PCM_IOCTL_SW_PARAMS,&s)<0){int rc=pcm_setup_failed("Mic");close(f);return rc;}
 pcm_setup_stage="PREPARE";
 if(ioctl(f,SNDRV_PCM_IOCTL_PREPARE)<0){int rc=pcm_setup_failed("Mic");close(f);return rc;}
 int16_t buf[512*2];
 uint64_t total=0,target=(uint64_t)seconds*16000U,nonzero=0;
 int peak=0,rc=0;
 while(total<target&&!stopped){
  size_t want=target-total>512?512:(size_t)(target-total);
  struct snd_xferi x={.buf=buf,.frames=want};
  if(ioctl(f,SNDRV_PCM_IOCTL_READI_FRAMES,&x)<0){
   if(errno==EINTR)continue;
   if(errno==EPIPE&&ioctl(f,SNDRV_PCM_IOCTL_PREPARE)==0)continue;
   pcm_io_stage="READI";pcm_transfer_failed("Mic");rc=5;break;
  }
  if(x.result<=0){rc=5;break;}
  size_t got=(size_t)x.result;
  for(size_t i=0;i<got*2;i++){
   int a=buf[i]<0?-buf[i]:buf[i];
   if(a>peak)peak=a;
   if(a>0)nonzero++;
  }
  total+=got;
 }
 if(stopped)rc=130;
 ioctl(f,SNDRV_PCM_IOCTL_DROP);
 close(f);
 if(!rc)printf("MIC_TEST PASS frames=%llu peak=%d nonzero=%llu\n",(unsigned long long)total,peak,(unsigned long long)nonzero);
 return rc;
}
int main(int argc,char **argv){struct sigaction sa={.sa_handler=stop};sigemptyset(&sa.sa_mask);sigaction(SIGTERM,&sa,NULL);sigaction(SIGINT,&sa,NULL);
 if(argc==4&&!strcmp(argv[1],"jpeg"))return jpg(argv[2],argv[3]);
 if(argc==4&&!strcmp(argv[1],"photo"))return photo_decode(argv[2],argv[3]);
 if(argc==3&&!strcmp(argv[1],"mp3-test"))return play(argv[2],1);
 /* All real PCM clients share the same kernel-released advisory lock.
  * Image decoding and MP3 decode-only tests never take this lock. */
 unsigned alarm_volume=25;const char *alarm_mp3_path=NULL;
 int alarm_tone_cmd=argc>=2&&!strcmp(argv[1],"alarm-tone");
 int alarm_mp3_cmd=argc>=2&&!strcmp(argv[1],"alarm-mp3");
 if(alarm_tone_cmd){
  if((argc==3&&!parse_alarm_volume(argv[2],&alarm_volume))||argc<2||argc>3)return 2;
 }
 if(alarm_mp3_cmd){
  if(argc==3)alarm_mp3_path=argv[2];
  else if(argc==4&&parse_alarm_volume(argv[2],&alarm_volume))alarm_mp3_path=argv[3];
  else return 2;
 }
 int alarm_cmd=alarm_tone_cmd||alarm_mp3_cmd;
 int left_cmd=argc==2&&!strcmp(argv[1],"test-tone-left");
 int right_cmd=argc==2&&!strcmp(argv[1],"test-tone-right");
 int mic_cmd=argc==2&&!strcmp(argv[1],"test-mic");
 if(mic_cmd)return mic_test(2);
 int late_cmd=argc==2&&!strcmp(argv[1],"test-tone-src2-late");
 int settled_cmd=argc==2&&!strcmp(argv[1],"test-tone-src2-settled");
 int high_cmd=argc==2&&!strcmp(argv[1],"test-tone-1000");
 int silence_cmd=argc==2&&!strcmp(argv[1],"test-silence");
 int matrix_cmd=(argc==2||argc==3)&&!strcmp(argv[1],"test-tone-matrix");
 int transport=argc==2&&!strcmp(argv[1],"test-tone-sysram")?3:
  argc==2&&!strcmp(argv[1],"test-tone-dram-irq")?4:
  argc==2&&!strcmp(argv[1],"test-tone-sysram-irq")?5:0;
 int test_cmd=argc==2&&(!strcmp(argv[1],"test-tone")||left_cmd||right_cmd||late_cmd||settled_cmd||high_cmd||silence_cmd||transport);
 int mp3_transport=argc==3&&!strcmp(argv[1],"mp3-play-sysram")?3:
  argc==3&&!strcmp(argv[1],"mp3-play-dram-irq")?4:
  argc==3&&!strcmp(argv[1],"mp3-play-sysram-irq")?5:0;
 int play_cmd=argc==3&&(!strcmp(argv[1],"mp3-play")||mp3_transport);
 int stream_cmd=(argc==2||argc==3)&&!strcmp(argv[1],"mp3-stream");
 unsigned stream_volume=60;
 if(stream_cmd&&argc==3){
  char *end=NULL;errno=0;long v=strtol(argv[2],&end,10);
  if(!argv[2][0]||*end||errno||v<0||v>100)return 2;
  stream_volume=(unsigned)v;
 }
 if(alarm_cmd||test_cmd||play_cmd||matrix_cmd||stream_cmd){
  pcm_preemptible=!alarm_cmd;
  int lockfd=pcm_owner_acquire("/run/pd10/pcm-owner.lock","/run/pd10/alarm-pcm-priority",alarm_cmd);
  if(lockfd<0)return 75;
  pcm_test_variant=transport?(unsigned)transport:mp3_transport?(unsigned)mp3_transport:late_cmd?1U:settled_cmd?2U:0U;
  if(test_cmd)fprintf(stderr,"PCM_TEST_VARIANT=%u\n",pcm_test_variant);
  FILE *results=NULL;
  if(matrix_cmd){
   sa.sa_handler=matrix_timeout;
   if(sigaction(SIGALRM,&sa,NULL)<0){close(lockfd);return 2;}
   /* Keep one bounded, live ledger in RAM. The storage worker owns SD. */
   int resultfd=open("/run/pd10/audio-matrix-results.txt",
                     O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
   struct stat st;
   if(resultfd>=0&&fstat(resultfd,&st)==0&&S_ISREG(st.st_mode)&&ftruncate(resultfd,0)==0)
    results=fdopen(resultfd,"w");
   if(!results){
    fprintf(stderr,"MATRIX_RESULTS_UNAVAILABLE errno=%d\n",errno);
    if(resultfd>=0)close(resultfd);
   }else setvbuf(results,NULL,_IONBF,0);
  }
  int rc=matrix_cmd?audio_matrix(tone_signal,matrix_publish_stage,pd10_audio_safe_to_retry,argc==3?argv[2]:NULL,results):alarm_mp3_cmd?alarm_mp3(alarm_mp3_path,alarm_volume):alarm_tone_cmd?tone_signal_volume(0,TONE_ALARM,3,880,alarm_volume):
   stream_cmd?play_stream(stream_volume):test_cmd?tone_signal(3,0,left_cmd?1U:right_cmd?2U:3U,silence_cmd?0U:high_cmd?1000U:440U):play_segment(argv[2],0,0,100);
  if(results&&fclose(results)!=0&&!rc)rc=5;
  if(matrix_cmd&&!results&&!rc)rc=5;
  close(lockfd);return rc;
 }
 return 2;
}
