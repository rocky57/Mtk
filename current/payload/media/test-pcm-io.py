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
#include <signal.h>
#include <stdarg.h>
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
#define MPG123_ENC_SIGNED_16 0xd0

struct reply { int rc, error; snd_pcm_sframes_t frames; int cancel; };
static struct reply replies[16];
static unsigned replies_count, replies_at, prepares, drains, drops, closes, opens;
static int prepare_error, hw_params_error, sw_params_error, drain_error, cancel_drain, cancel_decode, decode_error;
static int pcm_open_error, cancel_after_decodes;
static unsigned decode_calls;
static int capture_tone, tone_max;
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
 stopped=0; errno=0; decode_rate=48000; decode_channels=2;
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
 if(request==SNDRV_PCM_IOCTL_HW_PARAMS){if(hw_params_error){errno=hw_params_error;return -1;}return 0;}
 if(request==SNDRV_PCM_IOCTL_SW_PARAMS){if(sw_params_error){errno=sw_params_error;return -1;}return 0;}
 assert(request==SNDRV_PCM_IOCTL_WRITEI_FRAMES);
 va_list ap;va_start(ap,request);struct snd_xferi *a=va_arg(ap,struct snd_xferi *);va_end(ap);
 if(expected_data){
  assert((const unsigned char *)a->buf==expected_data+bytes_consumed);
  assert(a->frames==expected_frames);
 }
 struct reply r={.rc=0,.frames=(snd_pcm_sframes_t)a->frames};
 if(replies_at<replies_count)r=replies[replies_at++];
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
static int mpg123_getformat(mpg123_handle *h,long *rate,int *channels,int *enc)
{ assert(h==&handle);*rate=decode_rate;*channels=decode_channels;*enc=MPG123_ENC_SIGNED_16;return MPG123_OK; }
static int mpg123_read(mpg123_handle *h,unsigned char *p,size_t n,size_t *got)
{
 assert(h==&handle&&n>=1024);*got=0;
 decode_calls++;
 if(cancel_decode||(cancel_after_decodes&&decode_calls==(unsigned)cancel_after_decodes))stopped=1;
 if(decode_error)return -1;
 memset(p,0,1024);*got=1024;return MPG123_DONE;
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
int main(int argc,char **argv)
{
 assert(argc==2);unsigned char data[4096]={0};struct pcm_sink sink;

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
 assert(tone_nonzero>0&&tone_max>0&&tone_max<=7000);
 pass("one-second test tone is bounded and uses the production PCM sink");

 reset();capture_tone=1;
 assert(tone_channels(3,0,1)==0 && tone_frames==3*PD10_PCM_RATE);
 assert(tone_left_nonzero>0 && !tone_right_nonzero && tone_max>0 && tone_max<=7000);
 reset();capture_tone=1;
 assert(tone_channels(3,0,2)==0 && tone_frames==3*PD10_PCM_RATE);
 assert(tone_right_nonzero>0 && !tone_left_nonzero && tone_max>0 && tone_max<=7000);
 reset();assert(tone_channels(3,0,0)==2 && !opens);
 assert(tone_channels(3,0,4)==2 && !opens);
 pass("left/right tests last three seconds, silence the other channel and reject invalid masks before PCM");
 for(unsigned variant=1;variant<=2;variant++){
  reset();capture_tone=1;pcm_test_variant=variant;
  expected_pcm_path=variant==1?"/dev/snd/pcmC0D1p":"/dev/snd/pcmC0D2p";
  assert(tone_channels(3,0,3)==0 && tone_frames==3*PD10_PCM_RATE);
  assert(tone_left_nonzero>0 && tone_right_nonzero>0 && tone_max<=7000);
 }
 pcm_test_variant=0;expected_pcm_path="/dev/snd/pcmC0D0p";
 pass("alternate PCM test streams select separate device nodes at bounded stereo level; default restored");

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
 assert(alarm_mp3(argv[1])==6 && opens==1 && closes==1 && prepares==1 && !decode_calls);
 pass("only absent PCM returns4; EIO returns6 with exact setup stage and alarm does not retry the same broken route as a tone");

 reset();pcm_open_error=EBUSY;
 assert(tone(1,0)==75 && opens==1 && !closes);
 reset();pcm_open_error=EBUSY;
 assert(alarm_mp3(argv[1])==75 && opens==1 && !closes && !decode_calls);
 reset();stopped=1;pcm_open_error=EINTR;
 assert(tone(1,0)==130 && opens==1 && !closes);
 pass("hardware PCM contention retains busy75 and cancellation stays130 instead of missing-device status");

 reset();capture_tone=1;reply(0,0,PD10_PCM_PERIOD,1);
 assert(tone(0,1)==130&&opens==1&&drops==1&&closes==1&&!drains);
 pass("offline alarm tone stops cleanly on cancellation");

 reset();cancel_after_decodes=3;
 assert(alarm_mp3(argv[1])==130&&decode_calls==3&&opens==3&&closes==3&&drains==2&&drops==1);
 pass("offline MP3 alarm repeats in the same worker until STOP");

 reset();capture_tone=1;reply(0,0,PD10_PCM_PERIOD,1);
 char missing[4096];assert(snprintf(missing,sizeof missing,"%s.missing",argv[1])<(int)sizeof missing);
 assert(alarm_mp3(missing)==130&&!decode_calls&&opens==1&&closes==1&&drops==1&&tone_nonzero>0);
 pass("missing offline MP3 falls back to the real built-in tone path");

 reset();capture_tone=1;decode_error=1;reply(0,0,PD10_PCM_PERIOD,1);
 assert(alarm_mp3(argv[1])==130&&decode_calls==1&&opens==2&&closes==2&&drops==2&&tone_nonzero>0);
 pass("corrupt offline MP3 closes failed playback before tone fallback");

 reset();pcm_open_error=ENODEV;
 assert(alarm_mp3(argv[1])==4&&opens==1&&!closes&&!decode_calls);
 pass("missing PCM remains unavailable without a misleading tone attempt");

 reset();cancel_decode=1;
 assert(alarm_mp3(argv[1])==130&&opens==1&&closes==1&&drops==1&&!drains);
 pass("cancelled offline MP3 never starts a fallback tone");

 printf("PASS: %u production PCM/MP3 control-flow groups; no hardware audio assertion.\n",groups);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='pd10-pcm-io-') as td:
    work = Path(td)
    program = work / 'pcm.c'
    program.write_text(prefix + regular + '\n' + production + '\n' + suffix)
    executable = work / 'pcm'
    command = shlex.split(os.environ.get('CC', 'cc')) + [
        '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-Wno-misleading-indentation', '-I', str(ROOT), str(program), '-o', str(executable),
    ]
    subprocess.run(command, check=True)
    fixture = work / 'input.mp3'
    fixture.write_bytes(b'host MP3 decoder control-flow fixture, not real media')
    subprocess.run([str(executable), str(fixture)], check=True, timeout=20)
