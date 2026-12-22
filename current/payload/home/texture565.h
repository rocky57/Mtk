#ifndef PD10_TEXTURE565_H
#define PD10_TEXTURE565_H
#include <stdint.h>
static inline uint16_t ui565(uint32_t c)
{
 return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);
}
static inline uint16_t ui_over(uint16_t s,uint16_t d,unsigned a)
{
 unsigned b=255-a;
 return ((((s>>11)*a+(d>>11)*b+127)/255)<<11) |
        (((((s>>5)&63)*a+((d>>5)&63)*b+127)/255)<<5) |
        (((s&31)*a+(d&31)*b+127)/255);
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
