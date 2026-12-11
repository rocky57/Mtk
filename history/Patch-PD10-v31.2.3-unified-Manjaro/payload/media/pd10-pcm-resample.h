/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_PCM_RESAMPLE_H
#define PD10_PCM_RESAMPLE_H
#include <stdint.h>
#include <stddef.h>
#ifndef PD10_PCM_RATE
#define PD10_PCM_RATE 48000U
#endif
#define PD10_PCM_PERIOD 512U
#define PD10_PCM_BUFFER 2048U
#define PD10_PCM_BATCH 512U
/* Streaming, bounded-memory S16LE mono/stereo -> 48 kHz stereo.
 * Retain phase and previous sample across MP3 decoder chunk boundaries. */
struct pd10_resampler {
 unsigned rate, channels, phase, used;
 int16_t prev[2], batch[2*PD10_PCM_BATCH];
 int have, finished;
};
typedef int (*pd10_pcm_sink)(void *,const int16_t *,size_t);
static inline int pd10_resample_init(struct pd10_resampler *r,unsigned rate,unsigned channels)
{
 if(rate<8000||rate>48000U||(channels!=1&&channels!=2))return -1;
 *r=(struct pd10_resampler){.rate=rate,.channels=channels};return 0;
}
static inline int pd10_resample_flush(struct pd10_resampler *r,pd10_pcm_sink sink,void *ctx)
{
 if(r->used&&sink(ctx,r->batch,r->used))return -1;
 r->used=0;return 0;
}
static inline int pd10_resample_segment(struct pd10_resampler *r,const int16_t next[2],pd10_pcm_sink sink,void *ctx)
{
 while(r->phase<PD10_PCM_RATE){
  for(unsigned c=0;c<2;c++){
   int64_t delta=(int32_t)next[c]-(int32_t)r->prev[c];
   r->batch[2*r->used+c]=(int16_t)(r->prev[c]+delta*r->phase/PD10_PCM_RATE);
  }
  r->used++;r->phase+=r->rate;
  if(r->used==PD10_PCM_BATCH&&pd10_resample_flush(r,sink,ctx))return -1;
 }
 r->phase-=PD10_PCM_RATE;r->prev[0]=next[0];r->prev[1]=next[1];return 0;
}
static inline int pd10_resample_push(struct pd10_resampler *r,const unsigned char *src,size_t bytes,pd10_pcm_sink sink,void *ctx)
{
 if(!r->rate||r->finished||bytes%(r->channels*2U))return -1;
 for(size_t i=0;i<bytes;i+=r->channels*2U){
  int16_t v[2];v[0]=(int16_t)((uint16_t)src[i]|((uint16_t)src[i+1]<<8));
  v[1]=r->channels==1?v[0]:(int16_t)((uint16_t)src[i+2]|((uint16_t)src[i+3]<<8));
  if(!r->have){r->have=1;r->prev[0]=v[0];r->prev[1]=v[1];}
  else if(pd10_resample_segment(r,v,sink,ctx))return -1;
 }
 return 0;
}
static inline int pd10_resample_finish(struct pd10_resampler *r,pd10_pcm_sink sink,void *ctx)
{
 if(r->finished)return -1;
 r->finished=1;
 if(r->have){int16_t last[2]={r->prev[0],r->prev[1]};if(pd10_resample_segment(r,last,sink,ctx))return -1;}
 return pd10_resample_flush(r,sink,ctx);
}
#endif
