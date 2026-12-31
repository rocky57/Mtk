#!/usr/bin/env python3
"""Exercise the production MP3/PCM control flow with a deterministic ioctl sink.

No ALSA device is fabricated or registered. These host fixtures check partial
writes, bounded underrun handling and cancellation during SD ownership handoff;
they do not establish audible output or timing on MT6575.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
source = (ROOT / 'pd10-media.c').read_text()
regular = source[source.index('static int regular('):]
# The image conversion code may insert helpers after regular(). Only extract
# that single, presently one-line, input validation function.
regular = regular.split('\n', 1)[0]
start = source.index('static struct snd_interval *ival(')
end = source.index('\nint main(', start)
production = source[start:end]
prefix = r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sound/asound.h>
#include "pd10-pcm-resample.h"
#include "pd10-audio-diagnostics.h"

static volatile sig_atomic_t stopped;
typedef struct mpg123_handle_struct { int unused; } mpg123_handle;
#define MPG123_OK 0
#define MPG123_DONE (-12)
#define MPG123_NEW_FORMAT (-11)
#define MPG123_NEED_MORE (-10)
#define MPG123_ENC_SIGNED_16 0xd0

struct reply { int rc, error; snd_pcm_sframes_t frames; int cancel; };
static struct reply replies[16];
static unsigned replies_count, replies_at, prepares, drains, drops, closes, opens;
static int prepare_error, hw_params_error, sw_params_error, drain_error, cancel_drain, cancel_decode, decode_error;
static int pcm_open_error, cancel_after_decodes;
static unsigned decode_calls;
static int capture_tone, tone_max;
static int capture_pcm, require_native_pcm;
static unsigned configured_channels;
static int16_t captured[3*PD10_PCM_RATE*2];
static size_t captured_samples;
static const unsigned char *decoded_data;
static size_t decoded_bytes;
static unsigned long tone_nonzero;
static unsigned long tone_left_nonzero,tone_right_nonzero,tone_frames;
static long decode_rate;
static int decode_channels;
static const unsigned char *expected_data;
static size_t expected_frames, bytes_consumed;
static unsigned expected_channels;
static mpg123_handle handle;

static void reset(void)
{
 memset(replies, 0, sizeof(replies)); replies_count=replies_at=0;
 prepares=drains=drops=closes=opens=0;
 prepare_error=hw_params_error=sw_params_error=drain_error=cancel_drain=cancel_decode=decode_error=0;
 pcm_open_error=cancel_after_decodes=0;decode_calls=0;
 capture_tone=0;tone_max=0;tone_nonzero=tone_left_nonzero=tone_right_nonzero=tone_frames=0;
 capture_pcm=require_native_pcm=0;configured_channels=2;captured_samples=0;
 decoded_data=NULL;decoded_bytes=0;
 stopped=0; errno=0; decode_rate=PD10_PCM_RATE; decode_channels=2;
 expected_data=NULL; expected_frames=bytes_consumed=0; expected_channels=2;
}
static void reply(int rc, int error, snd_pcm_sframes_t frames, int cancel)
{
 assert(replies_count<sizeof(replies)/sizeof(replies[0]));
 replies[replies_count++]=(struct reply){rc,error,frames,cancel};
}
static const char *expected_pcm_path="/dev/snd/pcmC0D0p";
static int fake_open(const char *path, int flags, ...)
{
 assert(!strcmp(path,expected_pcm_path));
 assert((flags&O_RDWR)==O_RDWR); opens++;
 if(pcm_open_error){errno=pcm_open_error;return -1;}
 return 77;
}
static int fake_close(int fd) { assert(fd==77); closes++; return 0; }
static int fake_ioctl(int fd, unsigned long request, ...)
{
 assert(fd==77);
 if(request==SNDRV_PCM_IOCTL_PREPARE){
  prepares++;
  if(prepare_error){errno=prepare_error;return -1;}
  return 0;
 }
 if(request==SNDRV_PCM_IOCTL_DRAIN){
  drains++;
  if(cancel_drain)stopped=1;
  if(drain_error){errno=drain_error;return -1;}
  return 0;
 }
 if(request==SNDRV_PCM_IOCTL_DROP){drops++;return 0;}
 if(request==SNDRV_PCM_IOCTL_HW_PARAMS){
  va_list ap;va_start(ap,request);struct snd_pcm_hw_params *p=va_arg(ap,struct snd_pcm_hw_params *);va_end(ap);
  unsigned rate=p->intervals[SNDRV_PCM_HW_PARAM_RATE-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min;
  unsigned channels=p->intervals[SNDRV_PCM_HW_PARAM_CHANNELS-SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min;
  if(hw_params_error){errno=hw_params_error;return -1;}
  if(require_native_pcm&&(rate!=PD10_PCM_RATE||channels!=2)){errno=EINVAL;return -1;}
  configured_channels=channels;return 0;
 }
 if(request==SNDRV_PCM_IOCTL_SW_PARAMS){if(sw_params_error){errno=sw_params_error;return -1;}return 0;}
 if(request==SNDRV_PCM_IOCTL_READI_FRAMES){
  va_list ap;va_start(ap,request);struct snd_xferi *a=va_arg(ap,struct snd_xferi *);va_end(ap);
  struct reply r={.rc=0,.frames=(snd_pcm_sframes_t)a->frames};
  if(replies_at<replies_count)r=replies[replies_at++];
  if(r.rc==0&&r.frames>0&&(snd_pcm_uframes_t)r.frames<=a->frames){
   int16_t *samples=a->buf;
   for(snd_pcm_sframes_t i=0;i<r.frames*2;i++)samples[i]=(int16_t)((i&1)?-1234:1234);
  }
  a->result=r.frames;
  if(r.cancel)stopped=1;
  if(r.rc<0)errno=r.error;
  return r.rc;
 }
 assert(request==SNDRV_PCM_IOCTL_WRITEI_FRAMES);
 va_list ap;va_start(ap,request);struct snd_xferi *a=va_arg(ap,struct snd_xferi *);va_end(ap);
 if(expected_data){
  assert((const unsigned char *)a->buf==expected_data+bytes_consumed);
  assert(a->frames==expected_frames);
 }
 struct reply r={.rc=0,.frames=(snd_pcm_sframes_t)a->frames};
 if(replies_at<replies_count)r=replies[replies_at++];
 if((capture_pcm||capture_tone)&&r.rc==0&&r.frames>0&&(snd_pcm_uframes_t)r.frames<=a->frames){
  size_t count=(size_t)r.frames*configured_channels;
  assert(captured_samples+count<=sizeof(captured)/sizeof(captured[0]));
  memcpy(captured+captured_samples,a->buf,count*sizeof(captured[0]));captured_samples+=count;
 }
 if(capture_tone&&r.rc==0&&r.frames>0){
  const int16_t *samples=a->buf;
  tone_frames+=(unsigned long)r.frames;
  for(snd_pcm_sframes_t i=0;i<r.frames*2;i++){
   int value=samples[i]<0?-samples[i]:samples[i];
   if(value){tone_nonzero++;if(i&1)tone_right_nonzero++;else tone_left_nonzero++;if(value>tone_max)tone_max=value;}
  }
 }
 a->result=r.frames;
 if(r.cancel)stopped=1;
 if(r.rc<0)errno=r.error;
 else if(expected_data&&r.frames>0&&(snd_pcm_uframes_t)r.frames<=a->frames){
  bytes_consumed+=(size_t)r.frames*expected_channels*2U;
  expected_frames-=(size_t)r.frames;
 }
 return r.rc;
}
static int mpg123_init(void) { return MPG123_OK; }
static void mpg123_exit(void) {}
static mpg123_handle *mpg123_new(const char *unused,int *error)
{ assert(!unused);*error=0;return &handle; }
static void mpg123_delete(mpg123_handle *h) { assert(h==&handle); }
static int mpg123_open(mpg123_handle *h,const char *path)
{ assert(h==&handle&&path);return MPG123_OK; }
static int mpg123_open_feed(mpg123_handle *h)
{ assert(h==&handle);return MPG123_OK; }
static int mpg123_feed(mpg123_handle *h,const unsigned char *p,size_t n)
{ assert(h==&handle&&(p||!n));return MPG123_OK; }
static int mpg123_getformat(mpg123_handle *h,long *rate,int *channels,int *enc)
{ assert(h==&handle);*rate=decode_rate;*channels=decode_channels;*enc=MPG123_ENC_SIGNED_16;return MPG123_OK; }
static int mpg123_read(mpg123_handle *h,unsigned char *p,size_t n,size_t *got)
{
 assert(h==&handle&&n>=1024);*got=0;
 decode_calls++;
 if(cancel_decode||(cancel_after_decodes&&decode_calls==(unsigned)cancel_after_decodes))stopped=1;
 if(decode_error)return -1;
 if(decoded_data){assert(decoded_bytes<=n);memcpy(p,decoded_data,decoded_bytes);*got=decoded_bytes;}
 else {memset(p,0,1024);*got=1024;}
 return MPG123_DONE;
}
#define open fake_open
#define close fake_close
#define ioctl fake_ioctl
'''
suffix = r'''
#undef open
#undef close
#undef ioctl

static unsigned groups;
static void pass(const char *name) { groups++;printf("PASS PCM I/O: %s\n",name); }
static void put_s16le(unsigned char *p,int16_t sample)
{ p[0]=(unsigned char)sample;p[1]=(unsigned char)((uint16_t)sample>>8); }
static void check_sine(unsigned seconds,unsigned frequency)
{
 assert(tone_frames==(unsigned long)seconds*PD10_PCM_RATE);
 assert(captured_samples==2*tone_frames);
 assert(!captured[0]&&!captured[captured_samples-2]);
 unsigned crossings=0;double pi=acos(-1.0);unsigned fade=PD10_PCM_RATE/100;
 for(size_t frame=0;frame<tone_frames;frame++){
  assert(captured[frame*2]==captured[frame*2+1]);
  if(frame&&captured[2*(frame-1)]<0&&captured[frame*2]>=0)crossings++;
  if(frame>=fade&&tone_frames-frame>fade){
   double expected=32767.0*0.2*sin(2.0*pi*frequency*(double)frame/PD10_PCM_RATE);
   assert(fabs(captured[frame*2]-expected)<3.0);
  }
 }
 assert(crossings>=seconds*frequency-1&&crossings<=seconds*frequency);
 assert(tone_max>=6500&&tone_max<=6554);
}
#ifndef TEST_PCM_DIVISOR
#define TEST_PCM_DIVISOR 1
#endif
static unsigned matrix_calls,matrix_stages,matrix_bad_device,matrix_cancel_device,matrix_timeout_device;
static int safe_matrix=1;
static int test_matrix_safe(void){return safe_matrix||pcm_test_variant!=3;}
static void test_matrix_stage(unsigned device,const struct matrix_signal *signal){
 assert(device==pcm_test_variant && signal->name);matrix_stages++;
}
static int test_matrix_tone(unsigned seconds,int envelope,unsigned channels,unsigned hz){
 assert((seconds==1||seconds==3) && channels>=1 && channels<=3);
 assert((envelope==TONE_ALARM && hz==880) || (envelope==TONE_IMPULSES && !hz) ||
        (envelope==TONE_CONTINUOUS && (!hz||hz==440||hz==1000)));
 matrix_calls++;
 if(pcm_test_variant==matrix_cancel_device)return 130;
 if(pcm_test_variant==matrix_bad_device)return 4;
 if(pcm_test_variant==matrix_timeout_device)matrix_timeout(SIGALRM);
 return 0;
}
int main(int argc,char **argv)
{
 assert(argc==2);unsigned char data[4096]={0};struct pcm_sink sink;
 (void)play_stream; /* stdin stream path is wired via main(); compiled here for type checks */
 unsigned parsed_volume=0;
 assert(parse_alarm_volume("1",&parsed_volume)&&parsed_volume==1);
 assert(parse_alarm_volume("70",&parsed_volume)&&parsed_volume==70);
 assert(!parse_alarm_volume("0",&parsed_volume)&&!parse_alarm_volume("71",&parsed_volume));
 assert(!parse_alarm_volume("-1",&parsed_volume)&&!parse_alarm_volume("25x",&parsed_volume));
 assert(scale_alarm_sample(5000,25)==5000);
 assert(scale_alarm_sample(30000,70)>30000&&scale_alarm_sample(30000,70)<INT16_MAX);
 assert(scale_alarm_sample(-30000,70)==-scale_alarm_sample(30000,70));
 pass("alarm volume input is bounded, default gain is unchanged, and boosted MP3 peaks are smoothly limited");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 expected_data=data;expected_frames=256;
 reply(0,0,40,0);reply(0,0,60,0);reply(0,0,156,0);
 assert(!pcm_write(&sink,data,256));assert(sink.frames==256&&replies_at==3&&bytes_consumed==1024);
 pass("partial writes preserve byte offset and remaining frames");

 reset();sink=(struct pcm_sink){.fd=77,.channels=1};
 expected_data=data;expected_frames=256;expected_channels=1;
 reply(0,0,128,0);reply(0,0,128,0);
 assert(!pcm_write(&sink,data,256)&&bytes_consumed==512&&sink.frames==256);
 pass("mono partial writes advance two bytes per frame");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 reply(-1,EINTR,0,0);reply(0,0,256,0);
 assert(!pcm_write(&sink,data,256)&&sink.frames==256&&!prepares);
 pass("non-cancelling EINTR retries the same transfer");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 reply(-1,EPIPE,0,0);reply(0,0,256,0);
 assert(!pcm_write(&sink,data,256)&&sink.frames==256&&prepares==1);
 pass("target Linux errno underrun is recovered with PREPARE");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 reply(0,0,-EPIPE,0);reply(0,0,256,0);
 assert(!pcm_write(&sink,data,256)&&sink.frames==256&&prepares==1);
 pass("negative transfer result is handled defensively");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 for(unsigned i=0;i<4;i++)reply(-1,EPIPE,0,0);
 assert(pcm_write(&sink,data,256)==-1&&errno==EPIPE&&prepares==3&&replies_at==4&&!sink.frames);
 pass("three underrun retries are bounded, no false frame accounting");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};
 reply(-1,EPIPE,0,0);prepare_error=ENODEV;
 assert(pcm_write(&sink,data,256)==-1&&errno==ENODEV&&prepares==1);
 pass("failed recovery preserves PREPARE errno");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};reply(0,0,0,0);errno=ENOENT;
 assert(pcm_write(&sink,data,256)==-1&&errno==EIO&&!sink.frames);
 pass("zero progress produces EIO instead of stale errno");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};reply(0,0,257,0);errno=ENOENT;
 assert(pcm_write(&sink,data,256)==-1&&errno==EPROTO&&!sink.frames);
 pass("oversized transfer count is rejected without advancing buffer");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};reply(-1,ENODEV,0,0);
 assert(pcm_write(&sink,data,256)==-1&&errno==ENODEV&&!prepares);
 pass("device loss is not mistaken for an underrun");

 reset();sink=(struct pcm_sink){.fd=77,.channels=2};stopped=1;
 assert(pcm_write(&sink,data,256)==-1&&errno==EINTR&&!replies_at);
 pass("cancelled sink makes no additional PCM transfer");

 reset();assert(play(argv[1],0)==0&&opens==1&&prepares==1&&drains==1&&!drops&&closes==1);
 pass("normal playback drains and closes exactly once");

 {
  const int16_t source[][2]={{32767,32767},{-32768,-32768},{32767,-32768},{-32768,32767},{20000,0},{0,-20000},{1,-2}};
  const int16_t mono[]={32767,-32768,0,0,10000,-10000,0};
  unsigned char decoded[sizeof(source)];
  for(size_t i=0;i<sizeof(mono)/sizeof(mono[0]);i++){
   put_s16le(decoded+4*i,source[i][0]);put_s16le(decoded+4*i+2,source[i][1]);
  }
  reset();capture_pcm=1;decoded_data=decoded;decoded_bytes=sizeof(decoded);decode_rate=PD10_PCM_RATE;
  reply(0,0,1,0);reply(0,0,2,0);reply(0,0,4,0);
  assert(play(argv[1],0)==0&&opens==1&&replies_at==3&&drains==1&&captured_samples==14);
  for(size_t i=0;i<sizeof(mono)/sizeof(mono[0]);i++)
   assert(captured[i*2]==mono[i]/TEST_PCM_DIVISOR&&captured[i*2+1]==mono[i]/TEST_PCM_DIVISOR);
 }
 pass("MP3 averages both channels without full-scale overflow and preserves mixed samples across partial writes");

 {
  const int16_t mono[]={5000,-5000,8000,-8000};const int16_t expected[]={14000,-14000,22400,-22400};
  unsigned char decoded[sizeof(mono)];
  for(unsigned i=0;i<4;i++)put_s16le(decoded+2*i,mono[i]);
  reset();capture_pcm=require_native_pcm=1;decode_rate=PD10_PCM_RATE;decode_channels=1;
  decoded_data=decoded;decoded_bytes=sizeof(decoded);
  assert(play_segment(argv[1],0,0,70)==0&&opens==1&&closes==1&&drains==1&&captured_samples==8);
  for(unsigned i=0;i<4;i++)assert(captured[i*2]==expected[i]/TEST_PCM_DIVISOR&&captured[i*2+1]==expected[i]/TEST_PCM_DIVISOR);
 }
 pass("configured MP3 alarm gain boosts below-threshold samples without changing polarity or channel balance");

 {
  const int16_t source[][2]={{0,10000},{-10000,0},{20000,-10000},{0,10000}};
  const int16_t expected[]={5000,0,-5000,0,5000,5000,5000,5000};
  unsigned char decoded[sizeof(source)];
  for(unsigned i=0;i<4;i++){put_s16le(decoded+4*i,source[i][0]);put_s16le(decoded+4*i+2,source[i][1]);}
  reset();capture_pcm=require_native_pcm=1;decode_rate=PD10_PCM_RATE/2;
  decoded_data=decoded;decoded_bytes=sizeof(decoded);reply(0,0,3,0);reply(0,0,5,0);
  assert(play(argv[1],0)==0&&opens==1&&closes==1&&drains==1&&captured_samples==16);
  for(unsigned i=0;i<8;i++)assert(captured[i*2]==expected[i]/TEST_PCM_DIVISOR&&captured[i*2+1]==expected[i]/TEST_PCM_DIVISOR);
 }
 pass("non-native MP3 rate is mixed before resampling and both output lanes retain the expected interpolated audio");

 {
  const int16_t mono[]={32767,-32768,12000,-12000};unsigned char decoded[sizeof(mono)];
  for(unsigned i=0;i<4;i++)put_s16le(decoded+2*i,mono[i]);
  reset();capture_pcm=require_native_pcm=1;decode_rate=PD10_PCM_RATE;decode_channels=1;
  decoded_data=decoded;decoded_bytes=sizeof(decoded);
  assert(play(argv[1],0)==0&&opens==1&&closes==1&&drains==1&&captured_samples==8);
  for(unsigned i=0;i<4;i++)assert(captured[i*2]==mono[i]/TEST_PCM_DIVISOR&&captured[i*2+1]==mono[i]/TEST_PCM_DIVISOR);
 }
   pass("mono MP3 retains amplitude and duplicates to both lanes when native PCM requires stereo");

  reset();require_native_pcm=1;decode_rate=PD10_PCM_RATE==48000?44100:48000;
  assert(play(argv[1],0)==0&&opens==1&&closes==1&&prepares==1&&drains==1);
  pass("44.1/48 kHz mismatch: direct native stereo negotiation without fallback open");

 reset();assert(play(argv[1],1)==0&&!opens&&!prepares&&!drains&&!drops&&!closes);
 pass("decode-only path never opens ALSA");

 reset();reply(-1,EINTR,0,1);
 assert(play(argv[1],0)==130&&drops==1&&closes==1&&!drains);
 pass("STOP during blocking WRITEI is cancellation, not playback failure");

 reset();drain_error=EINTR;cancel_drain=1;
 assert(play(argv[1],0)==130&&drops==1&&closes==1&&drains==1);
 pass("STOP during DRAIN is cancellation, not playback failure");

 reset();decode_error=1;cancel_decode=1;
 assert(play(argv[1],0)==130&&drops==1&&closes==1&&!drains);
 pass("STOP while decoder exits cleans PCM without reporting decode failure");

 reset();reply(-1,EIO,0,0);
 assert(play(argv[1],0)==5&&drops==1&&closes==1&&!drains);
 pass("real PCM I/O failure remains a nonzero playback failure");

 reset();decode_error=1;
 assert(play(argv[1],0)==3&&drops==1&&closes==1&&!drains);
 pass("real decoder error remains a nonzero decoder failure");

 reset();capture_tone=1;
 assert(tone(1,0)==0&&opens==1&&prepares==1&&drains==1&&!drops&&closes==1);
 check_sine(1,440);
 pass("default test is a continuous 440 Hz sine at 20 percent with bounded fades, checked against an independent sine reference");

 reset();capture_tone=1;
 assert(tone_signal(3,0,3,1000)==0&&drains==1&&!drops);
 check_sine(3,1000);
 pass("1000 Hz diagnostic is spectrally clean, continuous for three seconds and identical on both lanes");

 reset();capture_tone=1;
 assert(tone_signal(3,0,3,0)==0&&tone_frames==3*PD10_PCM_RATE&&drains==1&&!drops);
 assert(!tone_nonzero&&!tone_max);
 assert(tone_signal(3,0,3,PD10_PCM_RATE/2)==2&&opens==1);
 pass("silence diagnostic submits three seconds of exact zero PCM and rejects invalid frequency before another open");

 reset();capture_tone=1;
 assert(tone(1,1)==0&&tone_frames==PD10_PCM_RATE&&tone_max>1500&&tone_max<=1639);
 for(unsigned i=PD10_PCM_RATE*30/100;i<PD10_PCM_RATE;i++)assert(!captured[2*i]&&!captured[2*i+1]);
 pass("offline alarm retains its initial 5 percent level and 300 ms pulse followed by 700 ms silence");
 reset();capture_tone=1;
 assert(tone_signal_volume(1,TONE_ALARM,3,880,70)==0&&tone_frames==PD10_PCM_RATE);
 assert(tone_max>=4500&&tone_max<=4588);
 pass("configured alarm-tone level raises the initial ramp to 14 percent while keeping the pulse envelope");

 reset();capture_tone=1;
 assert(tone_channels(3,0,1)==0 && tone_frames==3*PD10_PCM_RATE);
 assert(tone_left_nonzero>0 && !tone_right_nonzero && tone_max>0 && tone_max<=7000);
 reset();capture_tone=1;
 assert(tone_channels(3,0,2)==0 && tone_frames==3*PD10_PCM_RATE);
 assert(tone_right_nonzero>0 && !tone_left_nonzero && tone_max>0 && tone_max<=7000);
 reset();assert(tone_channels(3,0,0)==2 && !opens);
 assert(tone_channels(3,0,4)==2 && !opens);
 pass("left/right tests last three seconds, silence the other channel and reject invalid masks before PCM");
 for(unsigned variant=1;variant<=5;variant++){
  reset();capture_tone=1;pcm_test_variant=variant;
  static const char *paths[]={"/dev/snd/pcmC0D0p","/dev/snd/pcmC0D1p","/dev/snd/pcmC0D2p","/dev/snd/pcmC0D3p","/dev/snd/pcmC0D4p","/dev/snd/pcmC0D5p"};
  expected_pcm_path=paths[variant];
  assert(tone_channels(3,0,3)==0 && tone_frames==3*PD10_PCM_RATE);
  assert(tone_left_nonzero>0 && tone_right_nonzero>0 && tone_max<=7000);
 }
 pcm_test_variant=0;expected_pcm_path="/dev/snd/pcmC0D0p";
 pass("alternate PCM test streams select separate device nodes at bounded stereo level; default restored");
 (void)matrix_publish_stage;
 stopped=0;matrix_calls=matrix_stages=0;matrix_bad_device=matrix_cancel_device=matrix_timeout_device=99;
 FILE *results=tmpfile();assert(results);
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,NULL,results)==0 && matrix_calls==25 && matrix_stages==25 && pcm_test_variant==0);
 rewind(results);
 char matrix_line[128];
 const unsigned first_devices[]={4,5,3,0};
 for(unsigned i=0;i<4;i++){
  unsigned device=99;
  assert(fgets(matrix_line,sizeof matrix_line,results));
  assert(sscanf(matrix_line,"MATRIX_RESULT DEVICE=D%u",&device)==1 && device==first_devices[i]);
  assert(strstr(matrix_line,"SIGNAL=MONO_440 RC=0"));
  assert(fgets(matrix_line,sizeof matrix_line,results) &&
         !strcmp(matrix_line,"PCM_CALLBACKS TIMER_REARMS=3 IRQ_PERIODS=4\n"));
  assert(fgets(matrix_line,sizeof matrix_line,results) &&
         !strcmp(matrix_line,"SYSRAM_COPY_CHECK REASON=stream-owner\n"));
 }
 unsigned remaining=0,evidence=0;
 while(fgets(matrix_line,sizeof matrix_line,results)){
  if(!strncmp(matrix_line,"PCM_CALLBACKS ",14)||!strncmp(matrix_line,"SYSRAM_COPY_CHECK ",18))evidence++;
  else{assert(!strstr(matrix_line,"UNRELATED"));remaining++;}
 }
 assert(remaining==23 && evidence==42 && fclose(results)==0);
 matrix_calls=matrix_stages=0;matrix_bad_device=3;
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,NULL,NULL)==4 && matrix_calls==20 && matrix_stages==20 && pcm_test_variant==0);
 matrix_calls=matrix_stages=0;safe_matrix=0;
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,NULL,NULL)==MATRIX_UNSAFE_STOP && matrix_calls==3 && pcm_test_variant==0);
 matrix_calls=matrix_stages=0;safe_matrix=1;matrix_bad_device=99;matrix_timeout_device=4;
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,NULL,NULL)==124 && matrix_calls==25 && !matrix_expired);
 matrix_calls=matrix_stages=0;matrix_timeout_device=99;matrix_cancel_device=3;
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,NULL,NULL)==130 && matrix_calls==3 && matrix_stages==3 && pcm_test_variant==0);
 pass("matrix exercises all four transports, stops on unsafe rollback, bounds a failed stage, and honors cancellation");
 reset();matrix_calls=matrix_stages=0;matrix_cancel_device=99;
 results=tmpfile();assert(results);
 assert(audio_matrix(test_matrix_tone,test_matrix_stage,test_matrix_safe,argv[1],results)==0);
 assert(matrix_calls==25 && matrix_stages==26 && decode_calls==1 && drains==1);
 rewind(results);
 remaining=0;bool alarm_result=false,mp3_result=false,all_results=false;
 while(fgets(matrix_line,sizeof matrix_line,results)){
  if(!strncmp(matrix_line,"MATRIX_RESULT ",14))remaining++;
  if(strstr(matrix_line,"DEVICE=D0 SIGNAL=ALARM_TONE RC=0"))alarm_result=true;
  if(strstr(matrix_line,"DEVICE=D0 SIGNAL=MP3 RC=0"))mp3_result=true;
  if(strstr(matrix_line,"MATRIX_SUMMARY SOFTWARE_PASS=26 FAIL=0 SKIP=0"))all_results=true;
 }
 assert(remaining==26 && alarm_result && mp3_result && all_results && fclose(results)==0);
 pass("complete 26-stage matrix retains the offline alarm and MP3 results");

 for(unsigned n=0;n<3;n++){
  const int errors[]={ENOENT,ENODEV,ENXIO};
  reset();pcm_open_error=errors[n];assert(tone(1,0)==4 && opens==1 && !closes);
 }
 reset();pcm_open_error=EIO;
 assert(tone(1,0)==6 && opens==1 && !closes && !strcmp(pcm_setup_stage,"OPEN"));
 reset();hw_params_error=EIO;
 assert(tone(1,0)==6 && opens==1 && closes==1 && !prepares && !strcmp(pcm_setup_stage,"HW_PARAMS"));
 reset();sw_params_error=EIO;
 assert(tone(1,0)==6 && opens==1 && closes==1 && !prepares && !strcmp(pcm_setup_stage,"SW_PARAMS"));
 reset();prepare_error=EIO;
 assert(tone(1,0)==6 && opens==1 && closes==1 && prepares==1 && !strcmp(pcm_setup_stage,"PREPARE"));
 assert(errno==EIO); /* Missing diagnostics must not replace the operation's errno. */
 reset();prepare_error=EIO;
 assert(alarm_mp3(argv[1],25)==6 && opens==1 && closes==1 && prepares==1 && !decode_calls);
 pass("only absent PCM returns4; EIO returns6 with exact setup stage and alarm does not retry the same broken route as a tone");

 reset();pcm_open_error=EBUSY;
 assert(tone(1,0)==75 && opens==1 && !closes);
 reset();pcm_open_error=EBUSY;
 assert(alarm_mp3(argv[1],25)==75 && opens==1 && !closes && !decode_calls);
 reset();stopped=1;pcm_open_error=EINTR;
 assert(tone(1,0)==130 && opens==1 && !closes);
 pass("hardware PCM contention retains busy75 and cancellation stays130 instead of missing-device status");

 reset();capture_tone=1;reply(0,0,PD10_PCM_PERIOD,1);
 assert(tone(0,1)==130&&opens==1&&drops==1&&closes==1&&!drains);
 pass("offline alarm tone stops cleanly on cancellation");

 reset();cancel_after_decodes=3;
 assert(alarm_mp3(argv[1],25)==130&&decode_calls==3&&opens==3&&closes==3&&drains==2&&drops==1);
 pass("offline MP3 alarm repeats in the same worker until STOP");

 reset();capture_tone=1;reply(0,0,PD10_PCM_PERIOD,1);
 char missing[4096];assert(snprintf(missing,sizeof missing,"%s.missing",argv[1])<(int)sizeof missing);
 assert(alarm_mp3(missing,25)==130&&!decode_calls&&opens==1&&closes==1&&drops==1&&tone_nonzero>0);
 pass("missing offline MP3 falls back to the real built-in tone path");

 reset();capture_tone=1;decode_error=1;reply(0,0,PD10_PCM_PERIOD,1);
 assert(alarm_mp3(argv[1],25)==130&&decode_calls==1&&opens==2&&closes==2&&drops==2&&tone_nonzero>0);
 pass("corrupt offline MP3 closes failed playback before tone fallback");

 reset();pcm_open_error=ENODEV;
 assert(alarm_mp3(argv[1],25)==4&&opens==1&&!closes&&!decode_calls);
 pass("missing PCM remains unavailable without a misleading tone attempt");

 reset();cancel_decode=1;
 assert(alarm_mp3(argv[1],25)==130&&opens==1&&closes==1&&drops==1&&!drains);
 pass("cancelled offline MP3 never starts a fallback tone");

 assert(mic_test(0)==2&&mic_test(11)==2);
 reset();expected_pcm_path="/dev/snd/pcmC0D0c";
 reply(-1,EPIPE,0,0);reply(0,0,512,0);
 assert(mic_test(1)==0&&opens==1&&prepares==2&&drops==1&&closes==1);
 reset();expected_pcm_path="/dev/snd/pcmC0D0c";pcm_open_error=ENODEV;
 assert(mic_test(1)==4&&opens==1&&!closes);
 reset();expected_pcm_path="/dev/snd/pcmC0D0c";reply(0,0,512,1);
 assert(mic_test(1)==130&&opens==1&&prepares==1&&drops==1&&closes==1);
 expected_pcm_path="/dev/snd/pcmC0D0p";
 pass("mic_test validates duration, recovers overrun, maps missing capture device, and honors cancellation");

 printf("PASS: %u production PCM/MP3 control-flow groups; no hardware audio assertion.\n",groups);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='pd10-pcm-io-') as td:
    work = Path(td)
    program = work / 'pcm.c'
    program.write_text(prefix + regular + '\n' + production + '\n' + suffix)
    executable = work / 'pcm'
    diagnostics = work / 'diagnostics.txt'
    diagnostics.write_text('PCM_CALLBACKS TIMER_REARMS=3 IRQ_PERIODS=4\n'
                           'UNRELATED\nSYSRAM_COPY_CHECK REASON=stream-owner\n')
    command = shlex.split(os.environ.get('CC', 'cc')) + [
        '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        f'-DPD10_AUDIO_DIAGNOSTICS_PATH="{diagnostics}"',
        '-Wno-misleading-indentation', '-I', str(ROOT), str(program), '-o', str(executable), '-lm',
    ]
    fixture = work / 'input.mp3'
    fixture.write_bytes(b'host MP3 decoder control-flow fixture, not real media')
    for label, flags in (
        ('48000 Hz, full decoded amplitude', []),
        ('44100 Hz, full decoded amplitude', ['-DPD10_PCM_RATE=44100U']),
        ('48000 Hz, native conservative amplitude', ['-DPD10_NATIVE_AUDIO_TEST_VOLUME=1', '-DTEST_PCM_DIVISOR=4']),
        ('44100 Hz, native conservative amplitude', ['-DPD10_PCM_RATE=44100U', '-DPD10_NATIVE_AUDIO_TEST_VOLUME=1', '-DTEST_PCM_DIVISOR=4']),
    ):
        print(f'PCM behavior configuration: {label}', flush=True)
        subprocess.run(command + flags, check=True)
        subprocess.run([str(executable), str(fixture)], check=True, timeout=20)
