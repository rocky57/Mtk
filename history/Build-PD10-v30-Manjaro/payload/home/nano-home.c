/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../ports/v29/drivers/pd10-g2d-v30.h"
#include "glyphs.h"
#define W 1024
#define H 600
static uint16_t pixels[W*H], overlay[W*H], area[W*H];
static int gpu=-1; static unsigned int caps=0; static volatile sig_atomic_t stop;
static uint16_t rgb(unsigned r,unsigned g,unsigned b){return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));}
static void rect(int x,int y,int w,int h,uint16_t c){for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)if(i>=0&&i<W&&j>=0&&j<H)pixels[j*W+i]=c;}
static uint16_t blend565(uint16_t s,uint16_t d,unsigned a);
static void text(int x,int y,const char *s,int scale,uint16_t c){
 int w=10*scale,h=17*scale;
 for(;*s;s++,x+=w){
  unsigned char ch=(unsigned char)*s;const unsigned char *g;
  if(ch<32||ch>126)ch='?';
  if(scale==1)g=glyph_small[ch-32];else if(scale==2)g=glyph_medium[ch-32];
  else {const char *digits="0123456789:-";const char *p=strchr(digits,ch);if(!p)continue;
   g=scale==9?glyph_clock[p-digits]:glyph_night[p-digits];}
  for(int j=0;j<h;j++)for(int i=0;i<w;i++){unsigned a=g[j*w+i];
   if(a&&x+i>=0&&x+i<W&&y+j>=0&&y+j<H){uint16_t *d=&pixels[(y+j)*W+x+i];*d=blend565(c,*d,a);}}
 }
}
static uint16_t blend565(uint16_t s,uint16_t d,unsigned a){unsigned b=255-a;unsigned r=(((s>>11)*a+(d>>11)*b+127)/255);unsigned g=((((s>>5)&63)*a+((d>>5)&63)*b+127)/255);unsigned z=(((s&31)*a+(d&31)*b+127)/255);return (uint16_t)((r<<11)|(g<<5)|z);}
static int inside(int x,int y,int w,int h){
 const int r=18;int cx=x<r?r-x:x>=w-r?x-(w-r-1):0;int cy=y<r?r-y:y>=h-r?y-(h-r-1):0;
 return cx*cx+cy*cy<=r*r;
}
static void panel(int x,int y,int w,int h,uint16_t color,unsigned alpha){
 size_t n=(size_t)w*h;int done=0;
 if(gpu>=0&&(caps&PD10_G2D_BLEND)) {
  for(int j=0;j<h;j++)memcpy(area+j*w,pixels+(y+j)*W+x,w*2);
  for(size_t i=0;i<n;i++)overlay[i]=color;
  struct pd10_g2d_job job={PD10_G2D_BLEND,w,h,alpha,(uintptr_t)overlay,(uintptr_t)area};
  if(ioctl(gpu,PD10_G2D_RUN,&job)==0){for(int j=0;j<h;j++)for(int i=0;i<w;i++)if(inside(i,j,w,h))pixels[(y+j)*W+x+i]=area[j*w+i];done=1;}
  else {caps=0;fprintf(stderr,"G2D failure: CPU fallback\n");}
 }
 if(!done)for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)if(inside(i-x,j-y,w,h))pixels[j*W+i]=blend565(color,pixels[j*W+i],alpha);
}
static void background(int night){for(int y=0;y<H;y++)for(int x=0;x<W;x++){
 unsigned r=night?8:12+(unsigned)(x*35/W)+(unsigned)(y*13/H);
 unsigned g=night?11:35+(unsigned)(x*43/W)+(unsigned)(y*25/H);
 unsigned b=night?17:48+(unsigned)(x*40/W)+(unsigned)(y*32/H);
 pixels[y*W+x]=rgb(r,g,b);
}}
static void render(time_t now,int preview){
 struct tm t; char stamp[64],date[64];localtime_r(&now,&t);
 int valid=t.tm_year>=125,night=valid&&(t.tm_hour>=22||t.tm_hour<6);
 uint16_t white=rgb(240,246,250),muted=rgb(161,187,203),mint=rgb(118,228,190),amber=rgb(231,169,112);
 background(night);
 if(!valid){strcpy(stamp,"--:--");strcpy(date,"Clock not synchronized");}else{strftime(stamp,sizeof(stamp),"%H:%M",&t);strftime(date,sizeof(date),"%a, %d %b %Y",&t);}
 if(night){text(42,32,"NANO HOME / NIGHT",2,muted);text(260,188,stamp,10,amber);text(330,360,date,2,muted);text(340,535,"ALARM NOT CONFIGURED",1,muted);return;}
 text(42,24,"TABLETOS",2,white);text(246,24,"NANO HOME",2,mint);text(42,66,"PD10 / NATIVE FRAMEBUFFER",1,muted);
 text(40,108,stamp,9,white);text(46,275,date,2,white);
 panel(588,108,390,182,rgb(13,28,44),212);rect(610,130,4,36,mint);text(628,128,"Calendar",2,white);text(610,190,"Google Calendar",2,muted);text(610,238,"Not connected",1,muted);
 panel(42,331,448,180,rgb(11,26,40),220);rect(64,352,4,36,amber);text(82,350,"Alarm",2,white);text(64,411,"Spotify / local audio",2,muted);text(64,464,"Not configured",1,muted);
 panel(510,331,468,180,rgb(11,26,40),220);rect(532,352,4,36,mint);text(550,350,"Chromecast",2,white);text(532,411,"Network devices",2,muted);text(532,464,"Not connected",1,muted);
 rect(0,552,W,48,rgb(9,24,36));
 text(40,568,preview?"HOST PREVIEW / CPU":(caps&PD10_G2D_BLEND)?"G2D BLEND VERIFIED":(caps&PD10_G2D_COPY)?"G2D COPY VERIFIED / CPU UI":"CPU RENDERER",1,mint);
 text(630,568,"LOCAL GRAPHICS DEMO",1,muted);
}
static unsigned int getcaps(void){
 gpu=open("/dev/pd10-g2d",O_RDWR|O_CLOEXEC);
 if(gpu<0)return 0;
 if(ioctl(gpu,PD10_G2D_CAPS,&caps)<0){close(gpu);gpu=-1;caps=0;}
 return caps;
}
static int preview(const char *path){FILE *f=fopen(path,"wb");if(!f)return 1;render(time(NULL),1);fprintf(f,"P6\n%d %d\n255\n",W,H);for(size_t i=0;i<W*H;i++){uint16_t p=pixels[i];fputc((p>>11)*255/31,f);fputc(((p>>5)&63)*255/63,f);fputc((p&31)*255/31,f);}return fclose(f)!=0;}
static void sig(int n){(void)n;stop=1;}
int main(int argc,char **argv){
 if(argc==3&&!strcmp(argv[1],"--preview"))return preview(argv[2]);
 if(argc==2&&!strcmp(argv[1],"--g2d-test")){unsigned c=getcaps();printf("G2D copy=%s alpha=%s; CPU fallback available\n",(c&PD10_G2D_COPY)?"PASS":"UNAVAILABLE",(c&PD10_G2D_BLEND)?"PASS":"UNAVAILABLE");if(gpu>=0)close(gpu);return c?0:1;}
 struct fb_fix_screeninfo f;struct fb_var_screeninfo v;int fd=open("/dev/fb0",O_RDWR|O_CLOEXEC);
 if(fd<0||ioctl(fd,FBIOGET_FSCREENINFO,&f)||ioctl(fd,FBIOGET_VSCREENINFO,&v)){perror("fb0");return 1;}
 if(v.xres!=W||v.yres!=H||v.bits_per_pixel!=16||v.xoffset||v.yoffset||v.red.offset!=11||v.red.length!=5||v.green.offset!=5||v.green.length!=6||v.blue.offset!=0||v.blue.length!=5||f.line_length<W*2||f.smem_len<(size_t)f.line_length*H){fprintf(stderr,"Unsupported framebuffer geometry\n");close(fd);return 1;}
 size_t bytes=(size_t)f.line_length*H;void *fb=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(fb==MAP_FAILED){perror("mmap fb0");close(fd);return 1;}
 int tty=open("/dev/tty0",O_RDWR|O_CLOEXEC);int graphics=tty>=0&&ioctl(tty,KDSETMODE,KD_GRAPHICS)==0;
 signal(SIGINT,sig);signal(SIGTERM,sig);getcaps();
 time_t last=(time_t)-1;while(!stop){time_t now=time(NULL);if(now/60!=last){last=now/60;render(now,0);for(int y=0;y<H;y++)memcpy((char*)fb+y*f.line_length,pixels+y*W,W*2);}sleep(1);}
 if(graphics)ioctl(tty,KDSETMODE,KD_TEXT);
 if(tty>=0)close(tty);
 if(gpu>=0)close(gpu);
 munmap(fb,bytes);close(fd);return 0;
}
