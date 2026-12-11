#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "media/pd10-pcm-resample.h"
struct result {int16_t *v;size_t n,cap;int fail;};
static int collect(void *ctx,const int16_t *p,size_t n){struct result *r=ctx;if(r->fail)return -1;assert(r->n+n<=r->cap);memcpy(r->v+2*r->n,p,n*4);r->n+=n;return 0;}
static void input(unsigned char *buf,unsigned i,int val){buf[2*i]=(unsigned char)val;buf[2*i+1]=(unsigned char)(val>>8);}
static void run(unsigned rate,unsigned ch,unsigned frames){
 size_t cap=((uint64_t)frames*PD10_PCM_RATE+rate-1)/rate;
 unsigned char *in=malloc((size_t)frames*ch*2);assert(in);
 struct result a={.v=malloc(cap*4),.cap=cap},b={.v=malloc(cap*4),.cap=cap};assert(a.v&&b.v);
 for(unsigned i=0;i<frames;i++){input(in,i*ch,(int)((i*991U)%65536U)-32768);if(ch==2)input(in,i*ch+1,32767-(int)((i*617U)%65536U));}
 struct pd10_resampler r,s;assert(!pd10_resample_init(&r,rate,ch)&&!pd10_resample_init(&s,rate,ch));
 assert(!pd10_resample_push(&r,in,(size_t)frames*ch*2,collect,&a));assert(!pd10_resample_finish(&r,collect,&a));
 for(unsigned i=0;i<frames;){unsigned n=1+i%137;if(n>frames-i)n=frames-i;assert(!pd10_resample_push(&s,in+(size_t)i*ch*2,(size_t)n*ch*2,collect,&b));i+=n;}
 assert(!pd10_resample_finish(&s,collect,&b));assert(a.n==cap&&b.n==cap);assert(!memcmp(a.v,b.v,cap*4));assert(a.v[0]==-32768);
 if(ch==1)for(size_t i=0;i<cap;i++)assert(a.v[2*i]==a.v[2*i+1]);
 if(rate==PD10_PCM_RATE&&ch==2)assert(!memcmp(a.v,in,cap*4));
 assert(pd10_resample_finish(&s,collect,&b)<0);free(a.v);free(b.v);free(in);
}
int main(void){
 unsigned rates[]={8000,11025,16000,22050,24000,32000,44100,48000};
 for(unsigned i=0;i<sizeof(rates)/sizeof(rates[0]);i++)for(unsigned c=1;c<=2;c++){run(rates[i],c,rates[i]);run(rates[i],c,1);run(rates[i],c,997);}
 struct pd10_resampler r;assert(pd10_resample_init(&r,0,2)<0&&pd10_resample_init(&r,48000,3)<0);assert(!pd10_resample_init(&r,44100,2));
 unsigned char in[4]={0};struct result a={.fail=1};assert(pd10_resample_push(&r,in,3,collect,&a)<0);assert(!pd10_resample_push(&r,in,4,collect,&a));assert(pd10_resample_finish(&r,collect,&a)<0);
 assert(PD10_PCM_BUFFER*4<=12288U);assert(PD10_PCM_PERIOD*4>=256U);
 puts("PASS: PCM buffer bounds, 48 rate/channel/length cases, split-stream equality, mono duplication, native identity and sink error");return 0;
}
