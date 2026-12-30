#ifndef PD10_TEXTURE565_H
#define PD10_TEXTURE565_H
#include <stdint.h>
static inline uint16_t ui565(uint32_t c)
{
 return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);
}
static inline uint16_t ui_over(uint16_t s,uint16_t d,unsigned a)
{
 if(a==0U)return d;
 if(a>=255U)return s;
 unsigned b=255U-a;
 unsigned r=(s>>11)*a+(d>>11)*b+128U;
 unsigned g=((s>>5)&63U)*a+((d>>5)&63U)*b+128U;
 unsigned bl=(s&31U)*a+(d&31U)*b+128U;
 return (uint16_t)((((r+(r>>8))>>8)<<11)|(((g+(g>>8))>>8)<<5)|((bl+(bl>>8))>>8));
}
static inline void ui_fill565_span(uint16_t *dst,int count,uint16_t color)
{
 if(count<=0)return;
 if(((uintptr_t)dst&2U)&&count>0){*dst++=color;count--;}
 uint32_t pair=((uint32_t)color<<16)|(uint32_t)color;
 uint32_t *d32=(uint32_t *)dst;
 int pairs=count>>1;
 while(pairs--)*d32++=pair;
 if(count&1)*(uint16_t *)d32=color;
}
static inline void ui_blend565_span(uint16_t *dst,int count,uint16_t color,unsigned a)
{
 if(count<=0||a==0U)return;
 if(a>=248U){ui_fill565_span(dst,count,color);return;}
 unsigned b=255U-a;
 unsigned sr=(color>>11)*a+128U;
 unsigned sg=((color>>5)&63U)*a+128U;
 unsigned sb=(color&31U)*a+128U;
 for(int i=0;i<count;i++){
  uint16_t d=dst[i];
  unsigned r=sr+(d>>11)*b;
  unsigned g=sg+((d>>5)&63U)*b;
  unsigned bl=sb+(d&31U)*b;
  dst[i]=(uint16_t)((((r+(r>>8))>>8)<<11)|(((g+(g>>8))>>8)<<5)|((bl+(bl>>8))>>8));
 }
}
/* Internal, pre-clipped RGB565 surfaces. */
static inline void ui_scale(uint16_t *dst,unsigned pitch,unsigned w,unsigned h,
                            const uint16_t *src,unsigned sw,unsigned sh)
{
 for(unsigned y=0;y<h;y++)
  for(unsigned x=0;x<w;x++)
   dst[y*pitch+x]=src[(y*sh/h)*sw+x*sw/w];
}
#endif
