/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#define _TIME_BITS 64
#include <errno.h>
#include <dirent.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/stat.h>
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
#include "../g2d/pd10-g2d-v30.h"
#include "glyphs.h"
#include "texture565.h"
#include "wifi-backend.h"
#include "gpu-dl.h"
#define W 1024
#define H 600
static uint16_t pixels_ram[W*H], overlay[W*H], area[W*H];
static uint16_t *pixels = pixels_ram;
#define PHOTO_PATH "/run/pd10/slides/current.ppm"
#define NEXT_PATH "/run/pd10/photo-next"
#define AUDIO_TEST_PATH "/run/pd10/audio-test-request"
#define AUDIO_HARDWARE_TEST_PATH "/run/pd10/audio-hardware-test-request"
static uint16_t photo[W*H];
static uint32_t photo_gen=0;
static ino_t photo_ino;
static struct timespec photo_mtime;
static int have_photo=0, photo_mode=0, force_day=0, touch_fd=-1;
static int photo_settings_screen=0,audio_settings_screen=0;
static int settings_screen,settings_return;
static const char *audio_test_request_path=AUDIO_TEST_PATH;
static const char *audio_matrix_test_request_path="/run/pd10/audio-test-matrix-request";
static char audio_matrix_stage[192];
static const char *audio_hardware_test_request_path=AUDIO_HARDWARE_TEST_PATH;
static const char *audio_left_test_request_path="/run/pd10/audio-test-left-request";
static const char *audio_right_test_request_path="/run/pd10/audio-test-right-request";
static const char *audio_late_test_request_path="/run/pd10/audio-test-src2-late-request";
static const char *audio_settled_test_request_path="/run/pd10/audio-test-src2-settled-request";
static const char *audio_stop_test_request_path="/run/pd10/audio-test-stop-request";
static char audio_test_status[192]="No sound test yet",audio_sd_status[192]="Logi SD: oczekiwanie na kartę";
static int audio_selected_test,audio_feedback_ready,audio_feedback_choice,audio_result_seen,audio_test_waiting;
static time_t audio_test_deadline;
static struct stat audio_result_before;
static char audio_observation_hint[128],audio_completed_state[16];
static time_t day_until=0;
enum photo_display_mode { PHOTO_AUTO, PHOTO_DAY, PHOTO_NIGHT };
static enum photo_display_mode photo_display_mode=PHOTO_AUTO;
static char photo_label[96]="Waiting for SD photos",photo_detail[192]="Photo diagnostics unavailable";
static int last_x=-1,last_y=-1;
static char sd_label[40]="SD STATUS UNAVAILABLE";
static int refresh_sd(void){
 char line[160],next[40];unsigned cd,card;
 FILE *f=fopen("/run/pd10/sd-stage.txt","r");
 if(f){
  int ok=fgets(line,sizeof(line),f)!=NULL;fclose(f);
  if(ok){line[strcspn(line,"\r\n")]=0;snprintf(next,sizeof(next),"SD: %.35s",line);
   if(!strcmp(next,sd_label))return 0;strcpy(sd_label,next);return 1;}
 }
 f=fopen("/sys/bus/platform/devices/c1230000.mmc/sd_status","r");
 if(!f)return 0;
 int ok=fgets(line,sizeof(line),f)!=NULL;fclose(f);
 const char *c=ok?strstr(line,"CARD="):NULL;
 if(!c||sscanf(line,"CD=%u",&cd)!=1||sscanf(c,"CARD=%u",&card)!=1||cd>1||card>1)return 0;
 snprintf(next,sizeof(next),"SD: %s",card?"CARD ENUMERATED":cd?"CD HIGH / ABSENT":"CD LOW / PRESENT");
 if(!strcmp(next,sd_label))return 0;
 strcpy(sd_label,next);return 1;
}
static char audio_label[48]="Waiting for SD media";
static int refresh_audio(void){char next[48]="Waiting for SD media";FILE *f=fopen("/run/pd10/audio-status.txt","r");if(f){if(fgets(next,sizeof(next),f))next[strcspn(next,"\r\n")]=0;fclose(f);}if(!strcmp(next,audio_label))return 0;strcpy(audio_label,next);return 1;}
static int refresh_photo_diagnostics(void){
 char status[96]="Photo status unavailable",detail[192]="Photo state unavailable",line[192];
 FILE*f=fopen("/run/pd10/photo-status.txt","r");if(f){if(fgets(status,sizeof status,f))status[strcspn(status,"\r\n")]=0;fclose(f);}
 f=fopen("/run/pd10/photo-state.txt","r");if(f){if(fgets(line,sizeof line,f)){line[strcspn(line,"\r\n")]=0;snprintf(detail,sizeof detail,"%s",line);}fclose(f);}
 int changed=strcmp(status,photo_label)||strcmp(detail,photo_detail);
 snprintf(photo_label,sizeof photo_label,"%s",status);snprintf(photo_detail,sizeof photo_detail,"%s",detail);return changed;
}
static int audio_request(const char *p){int fd=open(p,O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(fd<0)return 0;return close(fd)==0;}
static char usb_label[32]="USB: DIAG WAIT";
static int refresh_usb_path(const char *path){
 static const char *allowed[]={"CONNECTED","SD RO + DEBUG","SD RW + DEBUG","SUSPENDED","ENUMERATING","NO UDC","ROLE ERROR","WAIT HOST","NO VALID VBUS","DIAG WAIT","GADGET ERROR","GADGET SETUP"};
 char line[64],next[32]="USB: DIAG WAIT";FILE *f=fopen(path,"r");
 if(f){if(fgets(line,sizeof(line),f)){line[strcspn(line,"\r\n")]=0;
  for(size_t i=0;i<sizeof(allowed)/sizeof(allowed[0]);i++)if(!strcmp(line,allowed[i])){snprintf(next,sizeof(next),"USB: %s",allowed[i]);break;}}
  fclose(f);}
 if(!strcmp(next,usb_label))return 0;strcpy(usb_label,next);return 1;
}
static int refresh_usb(void){return refresh_usb_path("/run/pd10/usb-label.txt");}
struct battery_info {int mv,pct,external,present;};
static struct battery_info battery={-1,-1,-1,-1};
static int load_battery(const char *path,struct battery_info *out){
 struct battery_info b={-1,-1,-1,-1};char line[128];FILE *f=fopen(path,"r");int n=0;
 if(f){if(fgets(line,sizeof(line),f))n=sscanf(line,"MV=%d PERCENT=%d EXTERNAL=%d PRESENT=%d",&b.mv,&b.pct,&b.external,&b.present);fclose(f);}
 if(n!=4||b.external< -1||b.external>1||b.present< -1||b.present>1||
    !((b.mv==-1&&b.pct==-1)||(b.present==1&&b.mv>=2500&&b.mv<=4600&&b.pct>=0&&b.pct<=100)))
  b=(struct battery_info){-1,-1,-1,-1};
 int changed=b.mv!=out->mv||b.pct!=out->pct||b.external!=out->external||b.present!=out->present;
 *out=b;return changed;
}
static int charger_state=-1;
static int parse_charger_state(const char *line){
 int state;const char *v;
 if(strncmp(line,"NCP1851 STATUS=",15))return -1;
 v=strstr(line," STATE=");if(!v||sscanf(v," STATE=%d",&state)!=1||state<0||state>15)return -1;
 return state;
}
static int load_charger_state(const char *path){
 FILE *f=fopen(path,"r");char line[512];int next=-1;
 if(f){while(fgets(line,sizeof(line),f)){int n=parse_charger_state(line);if(n>=0){next=n;break;}}fclose(f);}
 int changed=next!=charger_state;charger_state=next;return changed;
}
static const char *charger_label(int s){
 switch(s){case 2:return "CHG SAFE";case 3:return "CHG PRE";case 9:case 10:return "CHG WEAK";case 4:case 5:return "CHG ACTIVE*";
 case 6:return "CHG DONE";case 11:case 14:case 15:return "CHG FAULT";
 case 0:return "EXT / CHG OFF";case 1:case 8:return "CHG WAIT";case 7:return "POWER PATH";
 case 12:case 13:return "OTG MODE";default:return "EXT / CHG ?";}
}
static int refresh_battery(void){int a=load_battery("/sys/bus/i2c/devices/0-0060/battery_status",&battery);int b=load_charger_state("/run/pd10/power.txt");return a||b;}
static int gpu=-1; static unsigned int caps=0; static volatile sig_atomic_t stop;
static uint16_t rgb(unsigned r,unsigned g,unsigned b){return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));}
static void rect(int x,int y,int w,int h,uint16_t c){if(gpu_dl_active()){gpu_dl_rect(x,y,w,h,gpu_dl_argb(c,255U));return;}for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)if(i>=0&&i<W&&j>=0&&j<H)pixels[j*W+i]=c;}
static uint16_t blend565(uint16_t s,uint16_t d,unsigned a);
static unsigned utf8_next(const char **s){
 const unsigned char*p=(const unsigned char*)*s;unsigned c=p[0];size_t n;unsigned value,min;
 if(c<0x80){(*s)++;return c;}
 if((c&0xe0)==0xc0){n=2;value=c&0x1f;min=0x80;}
 else if((c&0xf0)==0xe0){n=3;value=c&0x0f;min=0x800;}
 else if((c&0xf8)==0xf0){n=4;value=c&0x07;min=0x10000;}
 else {(*s)++;return '?';}
 for(size_t i=1;i<n;i++){if(!p[i]||(p[i]&0xc0)!=0x80){(*s)++;return '?';}value=(value<<6)|(p[i]&0x3f);}
 if(value<min||value>0x10ffff||(value>=0xd800&&value<=0xdfff)){(*s)++;return '?';}
 *s+=n;return value;
}
enum glyph_mark {
 GLYPH_MARK_NONE,GLYPH_MARK_ACUTE,GLYPH_MARK_DOT,GLYPH_MARK_OGONEK,GLYPH_MARK_STROKE,
 GLYPH_MARK_DEGREE,GLYPH_MARK_BULLET,GLYPH_MARK_LEFT,GLYPH_MARK_RIGHT,
 GLYPH_MARK_STOP,GLYPH_MARK_PLAY,GLYPH_MARK_CIRCLE,GLYPH_MARK_UP,GLYPH_MARK_DOWN
};
static unsigned char glyph_base(unsigned cp,int*mark){
 *mark=GLYPH_MARK_NONE;
 switch(cp){
  case 0x0105:case 0x0104:*mark=GLYPH_MARK_OGONEK;return cp==0x0104?'A':'a';
  case 0x0107:case 0x0106:*mark=GLYPH_MARK_ACUTE;return cp==0x0106?'C':'c';
  case 0x0119:case 0x0118:*mark=GLYPH_MARK_OGONEK;return cp==0x0118?'E':'e';
  case 0x0142:case 0x0141:*mark=GLYPH_MARK_STROKE;return cp==0x0141?'L':'l';
  case 0x0144:case 0x0143:*mark=GLYPH_MARK_ACUTE;return cp==0x0143?'N':'n';
  case 0x00f3:case 0x00d3:*mark=GLYPH_MARK_ACUTE;return cp==0x00d3?'O':'o';
  case 0x015b:case 0x015a:*mark=GLYPH_MARK_ACUTE;return cp==0x015a?'S':'s';
  case 0x017a:case 0x0179:*mark=GLYPH_MARK_ACUTE;return cp==0x0179?'Z':'z';
  case 0x017c:case 0x017b:*mark=GLYPH_MARK_DOT;return cp==0x017b?'Z':'z';
  case 0x00b0:*mark=GLYPH_MARK_DEGREE;return ' ';
  case 0x2013:case 0x2014:return '-';
  case 0x2018:case 0x2019:return '\'';
  case 0x201c:case 0x201d:return '"';
  case 0x2022:*mark=GLYPH_MARK_BULLET;return ' ';
  case 0x2026:return '.';
  case 0x2190:*mark=GLYPH_MARK_LEFT;return ' ';
  case 0x2191:*mark=GLYPH_MARK_UP;return ' ';
  case 0x2192:*mark=GLYPH_MARK_RIGHT;return ' ';
  case 0x2193:*mark=GLYPH_MARK_DOWN;return ' ';
  case 0x25a0:*mark=GLYPH_MARK_STOP;return ' ';
  case 0x25b6:*mark=GLYPH_MARK_PLAY;return ' ';
  case 0x25cf:*mark=GLYPH_MARK_CIRCLE;return ' ';
  default:return cp>=32&&cp<=126?(unsigned char)cp:'?';
 }
}
static void text_pixel(int x,int y,uint16_t c,int left,int top,int right,int bottom){
 if(x>=left&&x<right&&y>=top&&y<bottom&&x>=0&&x<W&&y>=0&&y<H)pixels[y*W+x]=c;
}
static void text_clip(int x,int y,const char*s,int scale,uint16_t c,int left,int top,int right,int bottom){
 if(scale<1||!s||!*s)return;
 if(left<0)left=0;
 if(top<0)top=0;
 if(right>W)right=W;
 if(bottom>H)bottom=H;
 if(left>=right||top>=bottom)return;
#ifdef PD10_GPU_DL_H
 if(gpu_dl_active()){gpu_dl_text_clip(x,y,s,scale,gpu_dl_argb(c,255U),left,top,right,bottom);return;}
#endif
 int w=10*scale,h=17*scale;
 if(y>=bottom||y+h<=top)return;
 unsigned cr=c>>11,cg=(c>>5)&63U,cb=c&31U;
 while(*s){
  if(x>=right)break;
  unsigned cp=utf8_next(&s);int mark;unsigned char ch=glyph_base(cp,&mark);
  if(x+w<=left){x+=w;continue;}
  const unsigned char*g=NULL;
  int sw=w,sh=h;
  if(scale==1)g=glyph_small[ch-32];else if(scale==2)g=glyph_medium[ch-32];
  else {
   const char*digits="0123456789:-";const char*p=strchr(digits,ch);
   if(p){
    if(scale==10){g=glyph_night[p-digits];sw=100;sh=170;}
    else {g=glyph_clock[p-digits];sw=90;sh=153;}
   }
  }
  if(g){
   int j0=top>y?top-y:0,j1=bottom<y+h?bottom-y:h;
   int i0=left>x?left-x:0,i1=right<x+w?right-x:w;
   if(sw==w&&sh==h){
    for(int j=j0;j<j1;j++){
     const unsigned char *grow=g+j*w;
     uint16_t *drow=pixels+(y+j)*W+x;
     for(int i=i0;i<i1;i++){
      unsigned a=grow[i];
      if(!a)continue;
      if(a>=255U){drow[i]=c;}
      else {
       uint16_t d=drow[i];
       unsigned b=255U-a;
       unsigned r=cr*a+(d>>11)*b+128U;
       unsigned gv=cg*a+((d>>5)&63U)*b+128U;
       unsigned bl=cb*a+(d&31U)*b+128U;
       drow[i]=(uint16_t)((((r+(r>>8))>>8)<<11)|(((gv+(gv>>8))>>8)<<5)|((bl+(bl>>8))>>8));
      }
     }
    }
   }else{
    for(int j=j0;j<j1;j++){
     int dy=y+j;
     unsigned sy_fp=((unsigned)j*(unsigned)(sh-1)*256U)/(unsigned)(h>1?h-1:1);
     unsigned sy0=sy_fp>>8,sy1=sy0+1<(unsigned)sh?sy0+1:sy0,fy=sy_fp&255U;
     uint16_t *drow=pixels+dy*W;
     for(int i=i0;i<i1;i++){
      unsigned sx_fp=((unsigned)i*(unsigned)(sw-1)*256U)/(unsigned)(w>1?w-1:1);
      unsigned sx0=sx_fp>>8,sx1=sx0+1<(unsigned)sw?sx0+1:sx0,fx=sx_fp&255U;
      unsigned a00=g[sy0*(unsigned)sw+sx0],a10=g[sy0*(unsigned)sw+sx1];
      unsigned a01=g[sy1*(unsigned)sw+sx0],a11=g[sy1*(unsigned)sw+sx1];
      unsigned top_a=(a00*(256U-fx)+a10*fx)>>8;
      unsigned bot_a=(a01*(256U-fx)+a11*fx)>>8;
      unsigned a=(top_a*(256U-fy)+bot_a*fy)>>8;
      if(a){uint16_t*d=&drow[x+i];*d=a>=255U?c:blend565(c,*d,a);}
     }
    }
   }
  }
  if(mark==GLYPH_MARK_ACUTE){text_pixel(x+5*scale,y+2*scale,c,left,top,right,bottom);text_pixel(x+6*scale,y+scale,c,left,top,right,bottom);text_pixel(x+7*scale,y,c,left,top,right,bottom);}
  else if(mark==GLYPH_MARK_DOT){for(int j=0;j<scale;j++)for(int i=0;i<scale;i++)text_pixel(x+4*scale+i,y+j,c,left,top,right,bottom);}
  else if(mark==GLYPH_MARK_OGONEK){for(int j=0;j<scale;j++)for(int i=0;i<scale;i++)text_pixel(x+7*scale+i,y+15*scale+j,c,left,top,right,bottom);text_pixel(x+8*scale,y+16*scale,c,left,top,right,bottom);}
  else if(mark==GLYPH_MARK_STROKE){for(int i=2*scale;i<9*scale;i++)for(int j=0;j<scale;j++)text_pixel(x+i,y+8*scale+j,c,left,top,right,bottom);}
  else if(mark==GLYPH_MARK_DEGREE){for(int i=0;i<3*scale;i++){text_pixel(x+4*scale+i,y,c,left,top,right,bottom);text_pixel(x+4*scale+i,y+2*scale,c,left,top,right,bottom);}for(int j=0;j<3*scale;j++){text_pixel(x+4*scale,y+j,c,left,top,right,bottom);text_pixel(x+6*scale,y+j,c,left,top,right,bottom);}}
  else if(mark==GLYPH_MARK_BULLET){for(int j=0;j<3*scale;j++)for(int i=0;i<3*scale;i++)text_pixel(x+4*scale+i,y+7*scale+j,c,left,top,right,bottom);}
  else if(mark==GLYPH_MARK_LEFT){
   for(int i=1*scale;i<9*scale;i++)for(int j=0;j<2*scale;j++)text_pixel(x+i,y+8*scale+j,c,left,top,right,bottom);
   for(int k=0;k<4*scale;k++){
    for(int t=0;t<2*scale;t++){
     text_pixel(x+1*scale+k,y+8*scale-k+t,c,left,top,right,bottom);
     text_pixel(x+1*scale+k,y+8*scale+k+t,c,left,top,right,bottom);
    }
   }
  }
  else if(mark==GLYPH_MARK_RIGHT){
   for(int i=1*scale;i<9*scale;i++)for(int j=0;j<2*scale;j++)text_pixel(x+i,y+8*scale+j,c,left,top,right,bottom);
   for(int k=0;k<4*scale;k++){
    for(int t=0;t<2*scale;t++){
     text_pixel(x+8*scale-k,y+8*scale-k+t,c,left,top,right,bottom);
     text_pixel(x+8*scale-k,y+8*scale+k+t,c,left,top,right,bottom);
    }
   }
  }
  else if(mark==GLYPH_MARK_UP){
   for(int j=4*scale;j<13*scale;j++)for(int i=0;i<2*scale;i++)text_pixel(x+4*scale+i,y+j,c,left,top,right,bottom);
   for(int k=0;k<4*scale;k++){
    for(int t=0;t<2*scale;t++){
     text_pixel(x+4*scale-k+t,y+4*scale+k,c,left,top,right,bottom);
     text_pixel(x+4*scale+k+t,y+4*scale+k,c,left,top,right,bottom);
    }
   }
  }
  else if(mark==GLYPH_MARK_DOWN){
   for(int j=4*scale;j<13*scale;j++)for(int i=0;i<2*scale;i++)text_pixel(x+4*scale+i,y+j,c,left,top,right,bottom);
   for(int k=0;k<4*scale;k++){
    for(int t=0;t<2*scale;t++){
     text_pixel(x+4*scale-k+t,y+12*scale-k,c,left,top,right,bottom);
     text_pixel(x+4*scale+k+t,y+12*scale-k,c,left,top,right,bottom);
    }
   }
  }
  else if(mark==GLYPH_MARK_STOP){
   for(int j=5*scale;j<12*scale;j++)for(int i=2*scale;i<9*scale;i++)text_pixel(x+i,y+j,c,left,top,right,bottom);
  }
  else if(mark==GLYPH_MARK_PLAY){
   for(int k=0;k<5*scale;k++){
    int dy=4*scale+k,dh=9*scale-2*k;
    for(int j=0;j<dh;j++)text_pixel(x+2*scale+k,y+dy+j,c,left,top,right,bottom);
   }
  }
  else if(mark==GLYPH_MARK_CIRCLE){
   int r=3*scale,cx=5*scale,cy=9*scale;
   for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++)if(i*i+j*j<=r*r)text_pixel(x+cx+i,y+cy+j,c,left,top,right,bottom);
  }
  x+=w;
 }
}
static int text_cols(const char *s){int n=0;while(*s){(void)utf8_next(&s);n++;}return n;}
static void text(int x,int y,const char*s,int scale,uint16_t c){text_clip(x,y,s,scale,c,0,0,W,H);}
static int text_wrap_clip(int x,int y,const char*s,int scale,uint16_t c,int columns,int max_lines,int clip_left,int clip_top,int clip_right,int clip_bottom){
 if(columns<1||max_lines<1||scale<1)return 0;
 int lines=0,line_height=17*scale;const char*cursor=s;
 while(*cursor&&lines<max_lines){
  while(*cursor==' ')cursor++;
  if(!*cursor)break;
  char line[512]={0};size_t len=0;int cols=0,space_cols=0;const char*start=cursor,*p=cursor,*space_start=NULL,*space_after=NULL;
  while(*p&&*p!='\n'&&*p!='\r'&&cols<columns){
   const char*next=p;unsigned cp=utf8_next(&next);
   if(cp==' '){space_start=p;space_after=next;space_cols=cols;}
   size_t bytes=(size_t)(next-p);if(len+bytes>=sizeof line)break;
   memcpy(line+len,p,bytes);len+=bytes;p=next;cols++;
  }
  const char*next_cursor=p;
  if(*p=='\n'||*p=='\r'){next_cursor=p+1;if(*p=='\r'&&*next_cursor=='\n')next_cursor++;}
  else if(*p&&space_start&&space_start>start){len=(size_t)(space_start-start);cols=space_cols;next_cursor=space_after;while(len&&line[len-1]==' '){len--;cols--;}}
  line[len]=0;
  const char*remaining=next_cursor;while(*remaining==' '||*remaining=='\r'||*remaining=='\n')remaining++;
  int truncated=lines==max_lines-1&&*remaining;
  if(truncated){
   int keep=columns>3?columns-3:0;
   if(keep>cols)keep=cols;
   size_t dots=columns<3?(size_t)columns:3U;const char*q=line;
   for(int i=0;i<keep&&*q;i++){const char*next=q;utf8_next(&next);if((size_t)(next-line)+dots>=sizeof line)break;q=next;}
   len=(size_t)(q-line);memcpy(line+len,"...",dots);len+=dots;
   next_cursor+=strlen(next_cursor);
  }
  line[len]=0;text_clip(x,y+lines*line_height,line,scale,c,clip_left,clip_top,clip_right,clip_bottom);
  lines++;cursor=next_cursor;
 }
 return lines;
}
static uint16_t blend565(uint16_t s,uint16_t d,unsigned a){return ui_over(s,d,a);}
static int inside(int x,int y,int w,int h){
 const int r=18;int cx=x<r?r-x:x>=w-r?x-(w-r-1):0;int cy=y<r?r-y:y>=h-r?y-(h-r-1):0;
 return cx*cx+cy*cy<=r*r;
}
static void panel(int x,int y,int w,int h,uint16_t color,unsigned alpha){
 if(gpu_dl_active()){uint32_t col=gpu_dl_argb(color,alpha);gpu_dl_rr_grad_clip(x,y,w,h,18,col,col,0U,0,0,0,W,H);return;}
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
static char net_url[80]="Network settings: waiting",net_pin[80]="",net_agenda[320]="Calendar not configured",net_alarm[80]="";
static char runtime_revision[32]="unknown",weather_view[96]="Set location for weather";
static int weather_code=-1,calendar_lines=0;
#include "bento-theme.h"
#include "wifi-ui.h"
#include "touch-filter.h"
#include "clock-touch-ui.h"
#include "music-ui.h"
#include "alarm-touch-ui.h"
#include "smb-log-ui.h"
#include "ota-ui.h"
#include "sgx-ui.h"
#include "sd-ui.h"
#include "hardware-keys.h"
static const char *photo_mode_name(void){return photo_display_mode==PHOTO_DAY?"DAY":photo_display_mode==PHOTO_NIGHT?"NIGHT":"AUTO";}
static int photo_night(time_t now){
 struct tm t;
 if(force_day)return 0;
 if(photo_display_mode==PHOTO_NIGHT)return 1;
 if(photo_display_mode==PHOTO_DAY||clock_estimated||!clock_valid(now))return 0;
 return localtime_r(&now,&t)&&(t.tm_hour>=22||t.tm_hour<6);
}
static void photo_choose_mode(void){photo_display_mode=(enum photo_display_mode)((photo_display_mode+1)%3);}
static const char*photo_next_path=NEXT_PATH;
static int request_next_photo(void){int fd=open(photo_next_path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);if(fd<0)return 0;return close(fd)==0;}
static char photo_hint[80];
static void photo_display_state(const char *path,time_t now){
 int night=photo_night(now),other=cal_screen||clock_screen||wifi_screen||photo_settings_screen||audio_settings_screen||music_screen||alarm_settings_screen||smb_log_screen||ota_screen||sgx_screen||sd_screen;
 char tmp[PATH_MAX];if(strlen(path)>sizeof(tmp)-5)return;snprintf(tmp,sizeof(tmp),"%s.tmp",path);
 FILE *f=fopen(tmp,"w");if(!f)return;
 fprintf(f,"MODE=%s NIGHT=%d FRAME=%d FULLSCREEN=%d VISIBLE=%d REASON=%s\n",photo_mode_name(),night,have_photo,photo_mode,
  have_photo&&!night&&!other,other?"other-screen":!have_photo?"no-frame":night?"night":photo_mode?"fullscreen":"background");
 if(fclose(f)||rename(tmp,path))unlink(tmp);
}
static void photo_settings_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188),warn=rgb(243,181,123);
 bento_sub_bg();text(32,20,"Zdjęcia i ekran",2,white);wifi_button(850,18,142,48,"WRÓĆ",0,2);
 wifi_button(32,92,300,52,"NASTĘPNE ZDJĘCIE",0,1);
 wifi_button(354,92,300,52,photo_mode?"PEŁNY EKRAN: WŁ":"PEŁNY EKRAN: WYŁ",photo_mode,1);
 char mode[32];snprintf(mode,sizeof mode,"TRYB: %s",photo_mode_name());wifi_button(32,158,300,52,mode,0,1);
 wifi_button(354,158,300,52,"BUDŹ DZIEŃ 5 MIN",0,1);
 wifi_button(32,224,300,52,"AUDIO I DŹWIĘK",0,1);
 wifi_button(354,224,300,52,"WSZYSTKIE USTAWIENIA",0,1);
 text(32,296,"Stan ramki zdjęć (SD read-only)",1,mint);
 text_wrap_clip(32,322,photo_label,1,white,92,2,32,316,992,356);
 text_wrap_clip(32,362,photo_detail,1,muted,92,3,32,358,992,438);
 text(32,456,photo_hint[0]?photo_hint:"Ramka zdjęć działa z pamięci RAM; karta SD pozostaje tylko do odczytu.",1,photo_hint[0]?warn:muted);
}
static void photo_settings_touch(int x,int y,time_t monotonic_now,time_t now){
 (void)now;
 if(hit(x,y,850,18,142,48)){photo_settings_screen=0;photo_hint[0]=0;return;}
 if(hit(x,y,32,92,300,52)){snprintf(photo_hint,sizeof photo_hint,"%s",request_next_photo()?"Next photo requested":"Cannot request next photo");return;}
 if(hit(x,y,354,92,300,52)){photo_mode=!photo_mode;return;}
 if(hit(x,y,32,158,300,52)){photo_choose_mode();return;}
 if(hit(x,y,354,158,300,52)){force_day=1;day_until=monotonic_now+300;snprintf(photo_hint,sizeof photo_hint,"Day mode awake for 5 minutes");return;}
 if(hit(x,y,32,224,300,52)){photo_settings_screen=0;audio_settings_screen=1;return;}
 if(hit(x,y,354,224,300,52)){photo_settings_screen=0;settings_screen=1;settings_return=0;return;}
}
static const char *audio_test_name(void){static const char *names[]={"none","pcm","amplifier","pcm-left","pcm-right","pcm-src2-late","pcm-src2-settled","pcm-matrix","mp3-selftest","mic"};return names[audio_selected_test];}
static void audio_settings_start(const char *request,int kind){
 if(audio_test_waiting){snprintf(audio_observation_hint,sizeof audio_observation_hint,"Poczekaj na wynik albo naciśnij STOP TESTU");return;}
 char previous[128];audio_result_seen=music_read("audio-test-result.txt",previous,sizeof previous,&audio_result_before);
 if(!audio_request(request)){snprintf(audio_test_status,sizeof audio_test_status,"Could not request sound test");return;}
 audio_selected_test=kind;audio_feedback_ready=0;audio_feedback_choice=0;audio_test_waiting=1;audio_test_deadline=music_now()+(kind==7?90:20);audio_matrix_stage[0]=0;audio_observation_hint[0]=0;audio_completed_state[0]=0;
 snprintf(audio_test_status,sizeof audio_test_status,"%s",kind==2?"Amplifier test requested: 500 ms, not PCM":kind==3?"PCM left test requested":kind==4?"PCM right test requested":kind==5?"PCM C: SRC2 after AFE":kind==6?"PCM D: SRC2 after AFE + 200us":kind==7?"DRAM/SYSRAM + IRQ1 comparison requested":kind==8?"MP3 44.1k mono test requested":"PCM sound test requested");
}
static int audio_feedback_poll(void){
 if(!audio_test_waiting)return 0;
 if(music_now()>=audio_test_deadline){audio_test_waiting=0;audio_feedback_ready=0;snprintf(audio_observation_hint,sizeof audio_observation_hint,"Brak wyniku usługi. Sprawdź log testu dźwięku.");return 1;}
 char body[128],test[24],state[16];struct stat st;int end=0;
 if(!music_read("audio-test-result.txt",body,sizeof body,&st)||sscanf(body,"TEST=%23s STATE=%15s%n",test,state,&end)!=2||strspn(body+end,"\n ")!=strlen(body+end)||strcmp(test,audio_test_name()))return 0;
 if(audio_result_seen&&st.st_ino==audio_result_before.st_ino&&st.st_mtim.tv_sec==audio_result_before.st_mtim.tv_sec&&st.st_mtim.tv_nsec==audio_result_before.st_mtim.tv_nsec)return 0;
 if(strcmp(state,"DONE")&&strcmp(state,"FAILED")&&strcmp(state,"STOPPED"))return 0;
 audio_test_waiting=0;audio_feedback_ready=1;snprintf(audio_completed_state,sizeof audio_completed_state,"%s",state);return 1;
}
static void audio_observe(int heard){
 audio_feedback_poll();if(!audio_feedback_ready){snprintf(audio_observation_hint,sizeof audio_observation_hint,"Najpierw uruchom próbę i poczekaj na jej zakończenie");return;}
 char target[PATH_MAX],tmp[PATH_MAX],body[2049],previous[2049];if(!music_path(target,sizeof target,"audio-observation.txt")||!music_path(tmp,sizeof tmp,".audio-observation.XXXXXX"))return;
 if(!music_read("audio-observation.txt",previous,sizeof previous,NULL))previous[0]=0;
 const char *keep=previous;size_t length=strlen(previous);if(length>1400){keep=previous+length-1400;while(*keep&&*keep!='\n')keep++;if(*keep)keep++;}
 int n=snprintf(body,sizeof body,"%sTEST=%s RESULT=%s SERVICE_STATE=%s MONOTONIC=%lld\n",keep,audio_test_name(),heard?"HEARD":"SILENT",audio_completed_state,(long long)music_now());
 int fd=mkstemp(tmp),ok=fd>=0;if(ok){ok=!fchmod(fd,0600);size_t off=0;while(ok&&off<(size_t)n){ssize_t z=write(fd,body+off,(size_t)n-off);if(z<0&&errno==EINTR)continue;if(z<=0)ok=0;else off+=(size_t)z;}if(close(fd))ok=0;}
 if(ok&&rename(tmp,target))ok=0;if(!ok)unlink(tmp);
 snprintf(audio_observation_hint,sizeof audio_observation_hint,"%s",ok?(heard?"Zapisano Twoją obserwację: SŁYCHAĆ":"Zapisano Twoją obserwację: CISZA"):"Nie udało się zapisać obserwacji");
}
static void audio_settings_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188);
 bento_sub_bg();text(32,20,"Testy dźwięku",2,white);wifi_button(850,18,142,48,"WRÓĆ",0,2);
 panel(32,92,960,326,rgb(23,43,59),235);text(58,112,"Krótkie próby na tablecie",2,mint);
 wifi_button(58,174,300,56,"B: PCM STEREO / 3 s",audio_selected_test==1,1);
 wifi_button(390,174,300,56,"A: TON / 0.5 s",audio_selected_test==2,1);wifi_button(722,174,244,56,"STOP TESTU",0,1);
 wifi_button(58,246,300,56,"PCM LEWY / 3 s",audio_selected_test==3,1);wifi_button(390,246,300,56,"PCM PRAWY / 3 s",audio_selected_test==4,1);
 wifi_button(722,246,244,56,"C: SRC2 PO AFE",audio_selected_test==5,1);
 wifi_button(722,310,244,56,"D: SRC2 + 200us",audio_selected_test==6,1);
 wifi_button(58,310,390,56,"E: DRAM / SYSRAM / IRQ - TEST",audio_selected_test==7,1);
 wifi_button(468,310,222,56,"TEST MIKROFONU",audio_selected_test==9,1);
 text_wrap_clip(58,376,audio_selected_test==7&&audio_test_waiting&&audio_matrix_stage[0]?audio_matrix_stage:audio_test_status,1,white,90,2,58,372,966,414);
 wifi_button(58,440,300,56,"SŁYCHAĆ",audio_feedback_choice==1,1);wifi_button(390,440,300,56,"CISZA",audio_feedback_choice==2,1);wifi_button(722,440,244,56,"TEST MP3",audio_selected_test==8,1);
 text_wrap_clip(58,514,audio_observation_hint[0]?audio_observation_hint:"Po próbie zaznacz, czy było słychać dźwięk. Wynik trafi do logu.",1,mint,90,2,58,508,966,552);
 text_wrap_clip(32,574,audio_sd_status,1,muted,96,1,32,566,992,596);
}
static void audio_settings_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){audio_settings_screen=0;return;}
 audio_feedback_poll();
 if(hit(x,y,58,174,300,56))audio_settings_start(audio_test_request_path,1);
 else if(hit(x,y,390,174,300,56))audio_settings_start(audio_hardware_test_request_path,2);
 else if(hit(x,y,58,246,300,56))audio_settings_start(audio_left_test_request_path,3);
 else if(hit(x,y,390,246,300,56))audio_settings_start(audio_right_test_request_path,4);
 else if(hit(x,y,722,246,244,56))audio_settings_start(audio_late_test_request_path,5);
 else if(hit(x,y,722,310,244,56))audio_settings_start(audio_settled_test_request_path,6);
 else if(hit(x,y,58,310,390,56))audio_settings_start(audio_matrix_test_request_path,7);
 else if(hit(x,y,468,310,222,56))audio_settings_start("/run/pd10/audio-test-mic-request",9);
 else if(hit(x,y,722,174,244,56)){snprintf(audio_observation_hint,sizeof audio_observation_hint,"%s",audio_request(audio_stop_test_request_path)?"Wysłano STOP testu":"Nie udało się wysłać STOP");}
 else if(hit(x,y,58,440,300,56)){audio_feedback_choice=1;audio_observe(1);}
 else if(hit(x,y,390,440,300,56)){audio_feedback_choice=2;audio_observe(0);}
 else if(hit(x,y,722,440,244,56))audio_settings_start("/run/pd10/audio-test-mp3-request",8);
}
static void touch_wake_policy(int photo_settings_action,time_t monotonic_now){
 if(photo_settings_action)return;
 force_day=1;day_until=monotonic_now+300;
}
static int refresh_runtime_revision_file(const char*path){
 char next[32]="unknown",line[64];FILE*f=fopen(path,"r");
 if(f){if(fgets(line,sizeof line,f)){char*p=strstr(line,"RUNTIME_REVISION=");if(p){p+=17;size_t n=strcspn(p,"\r\n");if(n<sizeof next){memcpy(next,p,n);next[n]=0;}}}fclose(f);}
 int valid=next[0]=='v';for(size_t i=1;valid&&next[i];i++)if(!isdigit((unsigned char)next[i])&&next[i]!='.')valid=0;
 if(!valid)snprintf(next,sizeof next,"unknown");
 int changed=strcmp(runtime_revision,next)!=0;snprintf(runtime_revision,sizeof runtime_revision,"%s",next);return changed;
}
static int refresh_runtime_revision(void){return refresh_runtime_revision_file("/run/pd10/runtime-revision.txt");}
static const char *weather_condition(int code){
 switch(code){
  case 0:return "Bezchmurnie";case 1:return "Pogodnie";case 2:return "Częściowe zachmurzenie";case 3:return "Pochmurno";
  case 45:case 48:return "Mgła";case 51:case 53:case 55:return "Mżawka";case 56:case 57:return "Marznąca mżawka";
  case 61:case 63:case 65:return "Deszcz";case 66:case 67:return "Marznący deszcz";case 71:case 73:case 75:return "Śnieg";
  case 77:return "Ziarnisty śnieg";case 80:case 81:case 82:return "Przelotny deszcz";case 85:case 86:return "Przelotny śnieg";
  case 95:case 96:case 99:return "Burza";default:return "Warunki nieznane";
 }
}
static int refresh_weather_file(const char*path){
 char line[192],state[20],next[96];double temp;int code=-1;long long updated=0;int previous_code=weather_code;weather_code=-1;
 FILE*f=fopen(path,"r");
 if(!f){snprintf(next,sizeof next,"Weather offline");}
 else if(!fgets(line,sizeof line,f)){fclose(f);snprintf(next,sizeof next,"Weather offline");}
 else {
  fclose(f);line[strcspn(line,"\r\n")]=0;
  if(!strncmp(line,"STATE=NO_LOCATION",17))snprintf(next,sizeof next,"Set location for weather");
  else if(sscanf(line,"STATE=%19s TEMP=%lf CODE=%d UPDATED=%lld",state,&temp,&code,&updated)==4&&
          temp>=-90&&temp<=65&&code>=0&&code<=99&&updated>0){
   weather_code=code;int stale=!strcmp(state,"STALE")||(time(NULL)>updated&&time(NULL)-updated>3600);
   if(stale)snprintf(next,sizeof next,"%.1f°C STALE",temp);
   else if(!strcmp(state,"OFFLINE"))snprintf(next,sizeof next,"%.1f°C OFFLINE",temp);
   else snprintf(next,sizeof next,"%.1f°C %s",temp,weather_condition(code));
  }else if(!strncmp(line,"STATE=OFFLINE",13))snprintf(next,sizeof next,"Weather offline");
  else snprintf(next,sizeof next,"Weather data unavailable");
 }
 int changed=strcmp(weather_view,next)!=0||previous_code!=weather_code;snprintf(weather_view,sizeof weather_view,"%s",next);return changed;
}
static int refresh_weather(void){return refresh_weather_file("/run/pd10/net-weather.txt");}
static void icon_line(int x,int y,int x2,int y2,uint16_t c){
 if(gpu_dl_active()){gpu_dl_line_clip(x,y,x2,y2,gpu_dl_argb(c,255U),610,108,958,290);return;}
 int dx=abs(x2-x),sx=x<x2?1:-1,dy=-abs(y2-y),sy=y<y2?1:-1,err=dx+dy;
 for(;;){if(x>=610&&x<958&&y>=108&&y<290)pixels[y*W+x]=c;if(x==x2&&y==y2)break;int e=2*err;if(e>=dy){err+=dy;x+=sx;}if(e<=dx){err+=dx;y+=sy;}}
}
static void icon_circle(int cx,int cy,int r,uint16_t c){
 if(gpu_dl_active()){int d=r*2+1;uint32_t col=gpu_dl_argb(c,255U);gpu_dl_rr_grad_clip(cx-r,cy-r,d,d,r+1,col,col,0U,0,610,108,958,290);return;}
 for(int y=-r;y<=r;y++)for(int x=-r;x<=r;x++)if(x*x+y*y<=r*r&&cx+x>=610&&cx+x<958&&cy+y>=108&&cy+y<290)pixels[(cy+y)*W+cx+x]=c;
}
static void __attribute__((unused)) weather_icon(int code,int x,int y){
 uint16_t sun=rgb(243,197,105),cloud=rgb(177,208,222),wet=rgb(107,195,231);
 if(code==0||code==1){icon_circle(x+12,y+10,5,sun);icon_line(x+12,y+1,x+12,y+3,sun);icon_line(x+12,y+17,x+12,y+20,sun);icon_line(x+3,y+10,x+5,y+10,sun);icon_line(x+19,y+10,x+22,y+10,sun);icon_line(x+6,y+4,x+8,y+6,sun);icon_line(x+17,y+14,x+19,y+16,sun);return;}
 if(code==45||code==48){icon_line(x+2,y+7,x+22,y+7,cloud);icon_line(x+4,y+12,x+20,y+12,cloud);icon_line(x+2,y+17,x+22,y+17,cloud);return;}
 icon_circle(x+7,y+11,5,cloud);icon_circle(x+13,y+8,6,cloud);icon_circle(x+20,y+11,5,cloud);rect(x+5,y+10,17,7,cloud);
 if((code>=51&&code<=67)||(code>=80&&code<=82)){icon_line(x+7,y+18,x+5,y+22,wet);icon_line(x+14,y+18,x+12,y+22,wet);icon_line(x+21,y+18,x+19,y+22,wet);}
 else if(code==71||code==73||code==75||code==77||code==85||code==86){for(int cx=x+7;cx<=x+19;cx+=6){icon_line(cx-2,y+20,cx+2,y+20,wet);icon_line(cx,y+18,cx,y+22,wet);}}
 else if(code>=95){icon_line(x+15,y+16,x+11,y+21,sun);icon_line(x+11,y+21,x+15,y+21,sun);icon_line(x+15,y+21,x+12,y+25,sun);}
}
static int read_photo(const char *path){
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK); if(fd<0)return 0;
 struct stat st; const char hdr[]="P6\n1024 600\n255\n";
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=(off_t)(sizeof(hdr)-1+W*H*3)){close(fd);return 0;}
 FILE *f=fdopen(fd,"rb");if(!f){close(fd);return 0;}
 char head[sizeof(hdr)-1];unsigned char row[W*3];
 if(fread(head,1,sizeof(head),f)!=sizeof(head)||memcmp(head,hdr,sizeof(head))){fclose(f);return 0;}
 for(int y=0;y<H;y++){
  if(fread(row,1,sizeof(row),f)!=sizeof(row)){fclose(f);return 0;}
  for(int x=0;x<W;x++)area[y*W+x]=rgb(row[3*x],row[3*x+1],row[3*x+2]);
 }
 fclose(f);memcpy(photo,area,sizeof(photo));photo_gen++;if(!photo_gen)photo_gen=1U;return 1;
}
/* The SD worker publishes complete frames by rename into tmpfs. Never
 * read SD from the UI; a stuck card must not prevent touch/clock updates. */
static int refresh_photo(void){
 struct stat st;
 if(stat(PHOTO_PATH,&st)){
  if(have_photo){have_photo=0;photo_mode=0;photo_ino=0;return 1;}
  return 0;
 }
 if(st.st_ino==photo_ino && st.st_mtim.tv_sec==photo_mtime.tv_sec && st.st_mtim.tv_nsec==photo_mtime.tv_nsec)return 0;
 if(!read_photo(PHOTO_PATH))return 0;
 photo_ino=st.st_ino;photo_mtime=st.st_mtim;
 have_photo=1;return 1;
}
static int open_touch(void){
 for(int i=0;i<32;i++){
  char path[64],name[128]={0};snprintf(path,sizeof(path),"/dev/input/event%d",i);
  int fd=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC);if(fd<0)continue;
  if(ioctl(fd,EVIOCGNAME(sizeof(name)-1),name)>=0&&!strcmp(name,"PD10 Goodix GT827")){
   int clockid=CLOCK_MONOTONIC;(void)ioctl(fd,EVIOCSCLOCKID,&clockid);tf_resync(&touch_state,fd);return fd;
  }
  close(fd);
 }
 return -1;
}
static void __attribute__((unused)) battery_badge(int night){
 int x=742,y=24;char label[32];uint16_t ink=night?rgb(146,139,130):rgb(188,214,220);
 uint16_t fill=battery.pct>=0&&battery.pct<=15?rgb(239,126,110):rgb(118,228,190);
 if(!night&&have_photo)panel(x-12,y-8,254,46,rgb(9,24,36),200);
 rect(x,y+3,46,3,ink);rect(x,y+22,46,3,ink);rect(x,y+3,3,22,ink);rect(x+43,y+3,3,22,ink);rect(x+46,y+9,4,10,ink);
 if(battery.pct>=0){int width=38*battery.pct/100;if(width)rect(x+4,y+7,width,14,night?ink:fill);}
 else text(x+18,y+5,"?",1,ink);
 if(battery.present==0)snprintf(label,sizeof(label),"NO BATTERY");
 else if(battery.pct>=0)snprintf(label,sizeof(label),"~%d%% %d.%02dV",battery.pct,battery.mv/1000,battery.mv%1000/10);
 else snprintf(label,sizeof(label),"BAT --%%");
 text(x+60,y+5,label,1,ink);
 if(battery.external==1)text(x+60,y+23,charger_label(charger_state),1,ink);
}
static int ui_daylight,sgx_wall_visible;
#include "kms-present.h"
#include "sgx-present.h"
#include "mesa-perf.h"
#include "sgx-desktop.h"
/* Preserve the centre strip containing the label. Side panels and the
 * equalizer are ordered ISP draws. At x=624..648 at most two bars
 * share a 16px column, plus the panel behind them. */
static void __attribute__((unused)) sgx_music_button(void)
{
 if(!sgx_active||hw_menu||hw_overlay_until||hw_alarm()||sgx_count>PD10_RECT_MAX-5){
  wifi_button(614,544,180,48,"MUSIC",0,1);
  return;
 }
 uint16_t panel_colour=rgb(31,53,71),ink=rgb(118,228,190);
 wifi_button(662,544,84,48,"MUSIC",0,1);
 sgx_accent(614,544,48,48,panel_colour);
 sgx_accent(746,544,48,48,panel_colour);
 sgx_accent(624,564,5,12,ink);
 sgx_accent(634,556,5,20,ink);
 sgx_accent(644,560,5,16,ink);
}
static int sgx_wall(void){
 if(gpu_dl_active())return 0;
 if(getenv("NANO_CPU_ONLY"))return 0;
 FILE *f=fopen("/run/pd10/sgx-wall.rgb565","rb");
 if(!f)return 0;
 int ok=fread(pixels,sizeof(uint16_t),W*H,f)==W*H;
 fclose(f);
 return ok;
}
static void background(int night){
 sgx_wall_visible=0;
 if(gpu_dl_active()){
  if(!night&&have_photo){gpu_dl_publish_image(GPU_IMG_PHOTO,W,H,photo,photo_gen?photo_gen:1U);gpu_dl_image_clip(GPU_IMG_PHOTO,0,0,W,H,0,0xffffffffU,0,0,W,H);return;}
  gpu_dl_bg_mesh(night?2:ui_daylight?1:0);return;
 }
 if(!night&&have_photo){memcpy(pixels,photo,sizeof(photo));return;}
 if(!night&&!ui_daylight&&sgx_wall()){sgx_wall_visible=1;return;}
 for(int y=0;y<H;y++)for(int x=0;x<W;x++){
 unsigned r=night?8:12+(unsigned)(x*35/W)+(unsigned)(y*13/H);
 unsigned g=night?11:35+(unsigned)(x*43/W)+(unsigned)(y*25/H);
 unsigned b=night?17:48+(unsigned)(x*40/W)+(unsigned)(y*32/H);
 if(!night&&!ui_daylight){
  int dx=x-740,dy=y-155;
  int light=120-(dx*dx+dy*dy)/2800;
  if(light<0)light=0;
  r=19+(H-y)*42/H;g=19+light*3/4;b=55+light/2+(W-x)*34/W;
 }
 pixels[y*W+x]=rgb(r,g,b);
}}
#include "calendar-ui.h"
#include "bt-ui.h"
#include "settings-ui.h"
#include "bento-ui.h"
static int desktop_page; /* -1 = Home Assistant, 0 = Home, 1 = YouTube */
#include "media-player-ui.h"
#include "yt-ui.h"
#include "ha-ui.h"
static int net_label(const char *file,char *one,size_t n,char *two,size_t m){
 char a[512]="",b[80]="";FILE*f=fopen(file,"r");if(f){if(fgets(a,sizeof a,f))a[strcspn(a,"\r\n")]=0;if(two&&fgets(b,sizeof b,f))b[strcspn(b,"\r\n")]=0;fclose(f);}
 if(!*a)return 0;int changed=strncmp(one,a,n-1)!=0;snprintf(one,n,"%.*s",(int)n-1,a);if(two){changed|=strncmp(two,b,m-1)!=0;snprintf(two,m,"%.*s",(int)m-1,b);}return changed;
}
static int refresh_net(void){int c=net_label("/run/pd10/net-display.txt",net_url,sizeof net_url,net_pin,sizeof net_pin);c|=net_label("/run/pd10/net-calendar.txt",net_agenda,sizeof net_agenda,NULL,0);c|=calendar_load_events();c|=refresh_weather();c|=refresh_runtime_revision();c|=net_label("/run/pd10/alarm-status.txt",net_alarm,sizeof net_alarm,NULL,0);c|=net_label("/run/pd10/audio-test-status.txt",audio_test_status,sizeof audio_test_status,NULL,0);if(audio_selected_test==7&&audio_test_waiting)c|=net_label("/run/pd10/audio-matrix-stage.txt",audio_matrix_stage,sizeof audio_matrix_stage,NULL,0);c|=refresh_music();c|=alarm_settings_poll();c|=smb_ui_poll();c|=ota_ui_poll();c|=audio_feedback_poll();c|=net_label("/run/pd10/sd-audio-export.txt",audio_sd_status,sizeof audio_sd_status,NULL,0);int old=clock_estimated;refresh_clock_source();return c||old!=clock_estimated;}
static void render_alarm(void){if(!strncmp(net_alarm,"ALARM RINGING",13)){ui_dirty_full();panel(220,5,584,58,rgb(130,53,30),250);wifi_button(232,12,270,44,"SNOOZE 5 MIN",0,1);wifi_button(516,12,276,44,"STOP ALARM",1,1);}}
static void render_desktop_page(time_t now,int preview){
 if(desktop_page==1){bento_on_screen=0;yt_ui_render();return;}
 yt_kb_drawn=0;yt_kb_text_only=0;
 if(desktop_page==-1){bento_on_screen=0;ha_ui_render();return;}
 int night=photo_night(now);
 if(!night&&photo_mode&&have_photo){bento_on_screen=0;background(0);return;}
 bento_render_home(now,night,preview);
}
static void render(time_t now,int preview){
 ui_dirty_full();
 if(cal_screen){desktop_slide_active=0;bento_on_screen=0;cal_render();return;}
 if(mp_active){desktop_slide_active=0;bento_on_screen=0;media_player_render();return;}
 if(clock_screen){desktop_slide_active=0;bento_on_screen=0;clock_render();return;}
 if(calendar_screen){desktop_slide_active=0;bento_on_screen=0;calendar_render(now);return;}
 if(settings_screen){desktop_slide_active=0;bento_on_screen=0;settings_render();return;}
 if(sd_screen){desktop_slide_active=0;bento_on_screen=0;sd_ui_render();return;}
 if(alarm_settings_screen){desktop_slide_active=0;bento_on_screen=0;alarm_settings_render();return;}
 if(smb_log_screen){desktop_slide_active=0;bento_on_screen=0;smb_log_render();return;}
 if(ota_screen){desktop_slide_active=0;bento_on_screen=0;ota_ui_render();return;}
 if(sgx_screen){desktop_slide_active=0;bento_on_screen=0;sgx_ui_render();return;}
 if(bt_screen){desktop_slide_active=0;bento_on_screen=0;bt_ui_render();return;}
 if(audio_settings_screen){desktop_slide_active=0;bento_on_screen=0;audio_settings_render();return;}
 if(photo_settings_screen){desktop_slide_active=0;bento_on_screen=0;photo_settings_render();return;}
 if(music_screen){desktop_slide_active=0;bento_on_screen=0;music_render();return;}
 if(wifi_screen){desktop_slide_active=0;bento_on_screen=0;wifi_render(preview);return;}
 if(desktop_slide_active){
  bento_on_screen=0;
  if(!desktop_slide_have_frames){
   render_desktop_page(now,preview);
   if(!gpu_dl_active())memcpy(desktop_next_frame,pixels,sizeof desktop_next_frame);
   desktop_slide_have_frames=1;
  }
  bento_desktop_composite_slide();
  return;
 }
 render_desktop_page(now,preview);
}
static unsigned int getcaps(void){
 if(getenv("NANO_CPU_ONLY"))return 0;
 gpu=open("/dev/pd10-g2d",O_RDWR|O_CLOEXEC);
 if(gpu<0)return 0;
 if(ioctl(gpu,PD10_G2D_CAPS,&caps)<0){close(gpu);gpu=-1;caps=0;}
 return caps;
}
static int preview(const char *path){FILE *f=fopen(path,"wb");if(!f)return 1;render(time(NULL),1);fprintf(f,"P6\n%d %d\n255\n",W,H);for(size_t i=0;i<W*H;i++){uint16_t p=pixels[i];fputc((p>>11)*255/31,f);fputc(((p>>5)&63)*255/63,f);fputc((p&31)*255/31,f);}return fclose(f)!=0;}
static void sig(int n){(void)n;stop=1;}
int main(int argc,char **argv){
 if(argc==2&&!strcmp(argv[1],"--seed-clock"))return seed_clock();
 if(argc==3&&!strcmp(argv[1],"--sync-rtc"))return sync_rtc(argv[2]);
 if(argc==3&&!strcmp(argv[1],"--preview-clock")){clock_open(time(NULL));return preview(argv[2]);}
 if(argc==3&&!strcmp(argv[1],"--preview-calibration")){cal_open();return preview(argv[2]);}
 #ifdef NANO_HOST_TEST
 if(argc==2&&!strcmp(argv[1],"--touch-filter-test"))return tf_test();
 if(argc==2&&!strcmp(argv[1],"--clock-cal-test"))return clock_cal_test();
 if(argc==2&&!strcmp(argv[1],"--photo-mode-test")){
  time_t night,day;if(!parse_rtc("2026-12-13 23:00:00",&night)||!parse_rtc("2026-12-13 12:00:00",&day))return 1;
  setenv("TZ","UTC0",1);tzset();clock_estimated=0;force_day=0;
  if(!photo_night(night)||photo_night(day))return 2;
  clock_estimated=1;if(photo_night(night))return 3;clock_estimated=0;
  force_day=1;if(photo_night(night))return 4;force_day=0;
  photo_display_mode=PHOTO_DAY;if(photo_night(night)||photo_night(day))return 5;
  photo_display_mode=PHOTO_NIGHT;if(!photo_night(night)||!photo_night(day))return 6;
  have_photo=1;photo_display_mode=PHOTO_AUTO;
  if(!photo_night(night)||photo_night(day))return 7;
  if(photo_display_mode!=PHOTO_AUTO)return 8;
  photo_mode=1;if(!photo_mode)return 9;photo_mode=0;
  puts("PASS: AUTO / DAY / NIGHT, estimated clock, manual wake and fullscreen state");return 0;
 }
 if(argc==4&&!strcmp(argv[1],"--photo-display-test")){
  have_photo=1;photo_display_mode=PHOTO_AUTO;clock_estimated=0;force_day=0;
  if(!strcmp(argv[3],"day"))force_day=1;
  else if(!strcmp(argv[3],"fullscreen")){force_day=1;photo_mode=1;}
  else if(!strcmp(argv[3],"empty"))have_photo=0;
  else if(!strcmp(argv[3],"settings"))photo_settings_screen=1;
  else if(!strcmp(argv[3],"music"))music_screen=1;
  else if(!strcmp(argv[3],"wifi"))wifi_screen=1;
  else if(strcmp(argv[3],"night"))return 2;
  photo_display_state(argv[2],1797202800);return 0;
 }
 if(argc==3&&!strcmp(argv[1],"--photo-controls-test")){
  photo_next_path=argv[2];time_t night,day;if(!parse_rtc("2026-12-13 23:00:00",&night)||!parse_rtc("2026-12-13 12:00:00",&day))return 1;
  setenv("TZ","UTC0",1);tzset();clock_estimated=0;force_day=0;photo_display_mode=PHOTO_AUTO;
  photo_settings_touch(80,110,100,day);if(access(argv[2],F_OK)||photo_hint[0]==0)return 2;
  photo_settings_touch(80,175,100,day);if(photo_display_mode!=PHOTO_DAY||photo_night(night))return 3;
  photo_settings_touch(80,175,100,day);touch_wake_policy(1,200);if(photo_display_mode!=PHOTO_NIGHT||!photo_night(day)||force_day)return 4;
  photo_settings_touch(80,175,100,day);if(photo_display_mode!=PHOTO_AUTO)return 5;
  photo_settings_touch(400,175,100,night);touch_wake_policy(1,200);if(!force_day||photo_night(night)||day_until!=400)return 6;
  photo_mode=0;photo_settings_touch(400,110,100,day);if(!photo_mode)return 7;
  puts("PASS: NEXT PHOTO, AUTO / DAY / NIGHT, fullscreen and manual day wake");return 0;
 }
 if(argc==3&&!strcmp(argv[1],"--audio-settings-test")){
  char hardware[PATH_MAX];int length=snprintf(hardware,sizeof hardware,"%s.hardware",argv[2]);if(length<0||(size_t)length>=sizeof hardware)return 1;
  audio_test_request_path=argv[2];audio_hardware_test_request_path=hardware;unlink(argv[2]);unlink(hardware);photo_settings_screen=1;photo_settings_touch(80,240,100,time(NULL));
  if(!audio_settings_screen)return 2;audio_settings_touch(80,190);
  if(access(argv[2],F_OK)||!access(hardware,F_OK))return 3;
  unlink(argv[2]);audio_test_waiting=0;audio_settings_touch(410,190);
  if(access(hardware,F_OK)||!access(argv[2],F_OK)||!strstr(audio_test_status,"500 ms, not PCM"))return 4;
  audio_settings_touch(900,40);if(audio_settings_screen)return 5;
  puts("PASS: audio settings route separate PCM and amplifier touches, without triggering both tests");return 0;
 }
 if(argc==3&&!strcmp(argv[1],"--preview-photo-settings")){
  photo_settings_screen=1;force_day=1;strcpy(photo_label,"Photo ready (JPEG)");strcpy(photo_detail,"WORKER=READY SEEN=27 DECODED=14 FAILED=2 FRAME=1 FORMAT=JPEG LAST_ERROR=none REASON=decoded image was copied to the RAM frame and is ready for display");return preview(argv[2]);
 }
 if(argc==3&&!strcmp(argv[1],"--preview-calendar-test")){
  force_day=1;snprintf(net_agenda,sizeof net_agenda,"14.12 09:30 Długa nazwa wydarzenia Zażółć gęślą jaźń - spotkanie w Krakowie oraz dalszy tekst przeznaczony do sprawdzenia zawijania w wąskim panelu kalendarza");
  snprintf(weather_view,sizeof weather_view,"12.3°C Partly cloudy");weather_code=3;int rc=preview(argv[2]);printf("CALENDAR_RENDER_LINES=%d\n",calendar_lines);return rc;
 }
 if(argc==4&&!strcmp(argv[1],"--preview-weather-test")){
  force_day=1;refresh_weather_file(argv[2]);int rc=preview(argv[3]);printf("WEATHER_LABEL=%s\n",weather_view);return rc;
 }
 if(argc==4&&!strcmp(argv[1],"--preview-version-test")){
  force_day=1;refresh_runtime_revision_file(argv[2]);int rc=preview(argv[3]);printf("RUNTIME_UI_VERSION=%s\n",runtime_revision);return rc;
 }
 if(argc==3&&!strcmp(argv[1],"--preview-wifi")){
  wifi_screen=1;wifi_data.state=W_IP;wifi_data.count=8;wifi_data.iface[0]='w';wifi_data.iface[1]='l';wifi_data.iface[2]='a';wifi_data.iface[3]='n';wifi_data.iface[4]='0';wifi_data.ip[0]='1';wifi_data.ip[1]='9';wifi_data.ip[2]='2';wifi_data.ip[3]='.';wifi_data.ip[4]='1';wifi_data.ip[5]='6';wifi_data.ip[6]='8';wifi_data.ip[7]='.';wifi_data.ip[8]='1';wifi_data.ip[9]='.';wifi_data.ip[10]='2';wifi_data.ip[11]='3';wifi_data.ip[12]=0;
  for(int i=0;i<wifi_data.count;i++){snprintf(wifi_data.list[i].ssid,sizeof wifi_data.list[i].ssid,"PD10 test network %d",i+1);wifi_data.list[i].signal=-45-i;wifi_data.list[i].security=W_PSK;}
  snprintf(net_url,sizeof net_url,"http://192.168.1.23:8080");snprintf(net_pin,sizeof net_pin,"PIN 12345678 (login nano)");return preview(argv[2]);
 }
 if(argc==4&&!strcmp(argv[1],"--wifi-address-test")){
  char url[80]="http://192.168.1.10:8080",pin[80]="PIN 12345678";
  if(!net_label(argv[2],url,sizeof url,pin,sizeof pin)||!net_label(argv[3],url,sizeof url,pin,sizeof pin))return 2;
  printf("%s\n%s\n",url,pin);return 0;
 }
 if(argc==2&&!strcmp(argv[1],"--weather-codes-test")){
  const int codes[]={0,1,2,3,45,48,51,53,55,56,57,61,63,65,66,67,71,73,75,77,80,81,82,85,86,95,96,99};
  for(size_t i=0;i<sizeof codes/sizeof *codes;i++)if(!strcmp(weather_condition(codes[i]),"Warunki nieznane"))return 1;
  if(strcmp(weather_condition(42),"Warunki nieznane"))return 2;
  puts("PASS: Open-Meteo weather codes have readable conditions");return 0;
 }
 #endif
 if(argc==2&&!strcmp(argv[1],"--keyboard-test"))return wifi_keyboard_selftest();
 if(argc==3&&!strcmp(argv[1],"--preview-wifi")){wifi_screen=1;return preview(argv[2]);}
 if(argc==3&&!strcmp(argv[1],"--preview-keyboard")){wifi_screen=1;wifi_open_form(NULL);strcpy(wifi_form.ssid,"Home Wi-Fi");strcpy(wifi_form.pass,"sample123");wifi_field=1;return preview(argv[2]);}
 #ifdef NANO_HOST_TEST
 /* Test mode operates on an explicitly provided local mock socket only. */
 if(argc==4&&!strcmp(argv[1],"--wifi-control-test")){
  enum wifi_op op;struct wifi_credentials cred={.security=W_PSK,.hidden=1};
  if(!strcmp(argv[3],"scan"))op=W_SCAN;else if(!strcmp(argv[3],"status"))op=W_STATUS;else if(!strcmp(argv[3],"disconnect"))op=W_DISCONNECT;
  else if(!strcmp(argv[3],"connect")){op=W_CONNECT;char line[128];if(!fgets(line,sizeof(line),stdin))return 2;size_t n=strcspn(line,"\r\n");if(n>32)return 2;memcpy(cred.ssid,line,n);if(!fgets(line,sizeof(line),stdin))return 2;n=strcspn(line,"\r\n");if(n>64)return 2;memcpy(cred.pass,line,n);wifi_clear(line,sizeof(line));}
  else return 2;
  struct wifi_result r=wifi_perform(op,&cred,argv[2],"/tmp");wifi_clear(&cred,sizeof(cred));
  printf("STATE=%s OK=%d COUNT=%d\n",wifi_state_text(r.state),r.ok,r.count);for(int i=0;i<r.count;i++)printf("%s|%d|%d\n",r.list[i].ssid,r.list[i].signal,r.list[i].security);return r.ok?0:1;
 }
 #endif

 if(argc==3&&!strcmp(argv[1],"--usb-test")){refresh_usb_path(argv[2]);puts(usb_label);return 0;}
 if(argc==4&&!strcmp(argv[1],"--preview-usb")){refresh_usb_path(argv[2]);force_day=1;return preview(argv[3]);}
 if(argc==3&&!strcmp(argv[1],"--preview")){force_day=1;return preview(argv[2]);}
 if(argc==4&&!strcmp(argv[1],"--preview-battery")){load_battery(argv[2],&battery);force_day=1;return preview(argv[3]);}
 if(argc==3&&!strcmp(argv[1],"--charger-test")){load_charger_state(argv[2]);printf("%d %s\n",charger_state,charger_label(charger_state));return 0;}
 if(argc==3&&!strcmp(argv[1],"--battery-test")){load_battery(argv[2],&battery);printf("%d %d %d %d\n",battery.mv,battery.pct,battery.external,battery.present);return 0;}
 if(argc==4&&!strcmp(argv[1],"--preview-photo")){have_photo=read_photo(argv[2]);if(!have_photo)return 2;force_day=1;return preview(argv[3]);}
 if(argc==2&&!strcmp(argv[1],"--g2d-test")){unsigned c=getcaps();printf("G2D copy=%s alpha=%s; CPU fallback available\n",(c&PD10_G2D_COPY)?"PASS":"UNAVAILABLE",(c&PD10_G2D_BLEND)?"PASS":"UNAVAILABLE");if(gpu>=0)close(gpu);return c?0:1;}
 struct fb_fix_screeninfo f;struct fb_var_screeninfo v;int fd=open("/dev/fb0",O_RDWR|O_CLOEXEC);
 if(fd<0||ioctl(fd,FBIOGET_FSCREENINFO,&f)||ioctl(fd,FBIOGET_VSCREENINFO,&v)){perror("fb0");return 1;}
 if(v.xres!=W||v.yres!=H||v.bits_per_pixel!=16||v.xoffset||v.yoffset||v.red.offset!=11||v.red.length!=5||v.green.offset!=5||v.green.length!=6||v.blue.offset!=0||v.blue.length!=5||f.line_length<W*2||f.smem_len<(size_t)f.line_length*H){fprintf(stderr,"Unsupported framebuffer geometry\n");close(fd);return 1;}
 size_t bytes=(size_t)f.line_length*H;void *fb=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(fb==MAP_FAILED){perror("mmap fb0");close(fd);return 1;}
 sgx_fb=fb;sgx_stride=f.line_length;g_gpu_publish_img_fn=sgx_publish_image;
 int tty=open("/dev/tty0",O_RDWR|O_CLOEXEC);int graphics=tty>=0&&ioctl(tty,KDSETMODE,KD_GRAPHICS)==0;
 signal(SIGINT,sig);signal(SIGTERM,sig);getcaps();refresh_photo();refresh_clock_source();touch_fd=open_touch();
 fprintf(stderr,"HOME G2D capabilities copy=%s blend=%s\n",caps&PD10_G2D_COPY?"PASS":"NO",caps&PD10_G2D_BLEND?"PASS":"NO");
 int ready=0;
 struct timespec mono;clock_gettime(CLOCK_MONOTONIC,&mono);
 int cal_started=touch_fd>=0;if(cal_started)(void)cal_boot_init(mono.tv_sec);
 time_t last=(time_t)-1,reopen=0,sd_next=0,wifi_next=0;int dirty=1;
 while(!stop){time_t now=time(NULL);clock_gettime(CLOCK_MONOTONIC,&mono);
  if(mono.tv_sec>=sd_next){sd_next=mono.tv_sec+1;if(refresh_sd())dirty=1;if(sd_ui_poll())dirty=1;if(refresh_audio())dirty=1;if(refresh_photo_diagnostics())dirty=1;if(refresh_usb())dirty=1;if(refresh_battery())dirty=1;if(refresh_photo())dirty=1;if(refresh_net())dirty=1;int ui_busy=clock_screen||calendar_screen||settings_screen||sd_screen||wifi_screen||photo_settings_screen||audio_settings_screen||music_screen||alarm_settings_screen||smb_log_screen||ota_screen||sgx_screen;if(cal_boot_poll(mono.tv_sec,ui_busy))dirty=1;}
  if(touch_fd<0&&mono.tv_sec>=reopen){reopen=mono.tv_sec+5;touch_fd=open_touch();if(touch_fd>=0){dirty=1;if(!cal_started){(void)cal_boot_init(mono.tv_sec);cal_started=1;}}}
  if(cal_screen&&mono.tv_sec>=cal_deadline){cal_screen=0;cal_manual=0;dirty=1;}
  int prev_wstate=wifi_data.state;
  if(bt_ui_poll())dirty=1;
  if(wifi_poll()){if(wifi_page*5>=wifi_data.count)wifi_page=0;dirty=1;if(wifi_screen&&(prev_wstate==W_NO_DEVICE||prev_wstate==W_NO_SERVICE)&&wifi_data.state==W_IDLE&&wifi_pid<0)wifi_start(W_SCAN,NULL);}
  if(mono.tv_sec>=wifi_next&&wifi_pid<0){int wwait=(wifi_data.state==W_NO_DEVICE||wifi_data.state==W_NO_SERVICE)?3:(wifi_screen?5:30);wifi_next=mono.tv_sec+wwait;wifi_start(W_STATUS,NULL);}
  dirty|=hw_keys_tick(mono);
  dirty|=sgx_tick_pipe();
  dirty|=sgx_ui_tick(hw_msec(mono), !hw_blanked && !hw_alarm());
  dirty|=music_ui_tick(hw_msec(mono), !hw_blanked && !hw_alarm());
  dirty|=bento_ui_tick(hw_msec(mono));
  dirty|=media_player_tick(hw_msec(mono), hw_alarm());
  if(desktop_page==-1&&ha_cam_active&&!hw_blanked){static time_t ha_cam_ui_sec;if(now!=ha_cam_ui_sec){ha_cam_ui_sec=now;dirty=1;}}
  if(desktop_page==1&&!yt_keyboard&&!hw_blanked){static uint64_t yt_ui_ms;uint64_t now_ms=hw_msec(mono);uint64_t step=yt_ui_busy()?150ULL:1000ULL;if(now_ms>=yt_ui_ms){yt_ui_ms=now_ms+step;if(yt_ui_poll_dirty())dirty=1;}}
  int bento_home_interactive = !hw_blanked && !hw_menu && !hw_alarm() && !cal_screen && !clock_screen && !calendar_screen && !settings_screen && !sd_screen && !wifi_screen &&
                        !photo_settings_screen && !audio_settings_screen && !music_screen &&
                        !alarm_settings_screen && !smb_log_screen && !ota_screen && !sgx_screen && !bt_screen &&
                        desktop_page==0 && !photo_night(now);
  if(sgx_link<0)dirty|=sgx_desktop_tick(now);
  int night_visible=photo_night(now);
  int action=touch_action(),photo_settings_action=0;if(hw_blanked)action=0;
  if(action&&m12.active&&!hw_alarm()&&strncmp(net_alarm,"ALARM RINGING",13)){
   m12_stop("TOUCH");
   bento_on_screen=0;
   action=0;
   dirty=1;
  }
  /* Track the latest finger position while the compositor is busy. */
  if(!action&&bento_home_interactive&&touch_state.drag_active&&touch_state.drag_moved&&!(photo_mode&&have_photo&&!night_visible)){
   int dy0=touch_state.drag_y0,dx0=touch_state.drag_x0,dy1=touch_state.drag_y1,dx1=touch_state.drag_x1;
   cal_map(&dx0,&dy0);cal_map(&dx1,&dy1);
   if(!topbar_open&&dy0<BENTO_TOP_H+24&&(dy1>BENTO_TOP_H||topbar_drag_y>0)){
    dirty|=bento_shade_move(dy1);
   } else if(topbar_open&&dy0>BENTO_TOP_SHADE_H-80&&(dy1<dy0||topbar_drag_y>0)){
    dirty|=bento_shade_move(dy1);
   } else if(!topbar_open&&!night_visible&&hit(dx0,dy0,BENTO_LEFT_X,BENTO_ROW1_Y,BENTO_LEFT_W,BENTO_HERO_H)&&abs(dx1-dx0)>10&&abs(dx1-dx0)>=abs(dy1-dy0)){
    int ndx=dx1-dx0;
    if(ndx!=hero_drag_dx){hero_drag_dx=ndx;dirty=1;}
   }
  }
  if(action||!touch_state.drag_active){
   if(topbar_drag_y||hero_drag_dx)dirty=1;
   topbar_drag_y=0;hero_drag_dx=0;
  }
  if(action){
   if(cal_screen)cal_touch(last_x,last_y,action);
   else {
    cal_map(&last_x,&last_y);
    if(!strncmp(net_alarm,"ALARM RINGING",13)&&action==1&&hit(last_x,last_y,220,5,584,58)){if(hit(last_x,last_y,232,12,270,44))audio_request("/run/pd10/alarm-snooze");else if(hit(last_x,last_y,516,12,276,44))audio_request("/run/pd10/alarm-dismiss");dirty=1;}
    else if(hw_keys_touch(last_x,last_y,action,hw_msec(mono))){}
    else if(action==3){
     int sx0=swipe_x0,sy0=swipe_y0;cal_map(&sx0,&sy0);
     int dx=last_x-sx0,dy=last_y-sy0;
     if(calendar_screen&&abs(dx)>70&&abs(dx)>abs(dy)){calendar_step_month(dx<0?1:-1);}
     else if(!clock_screen&&!alarm_settings_screen&&!smb_log_screen&&!ota_screen&&!sgx_screen&&!audio_settings_screen&&!photo_settings_screen&&!wifi_screen&&!music_screen&&!settings_screen&&!sd_screen&&!(photo_mode&&have_photo&&!night_visible)){
      if(topbar_open&&dy<-60){bento_topbar_set_open(0);}
      else if(!topbar_open&&sy0<BENTO_TOP_H+24&&dy>60){bento_topbar_set_open(1);}
      else if(!topbar_open&&!night_visible&&desktop_page==0&&hit(sx0,sy0,BENTO_LEFT_X,BENTO_ROW1_Y,BENTO_LEFT_W,BENTO_HERO_H)&&abs(dx)>55&&abs(dx)>abs(dy)){bento_hero_set_page(dx<0?1:0);}
      else if(!topbar_open&&!night_visible&&abs(dx)>80&&abs(dx)>abs(dy)){if(dx<0&&desktop_page<1){bento_desktop_start_slide(1);desktop_page++;}else if(dx>0&&desktop_page>-1){bento_desktop_start_slide(-1);desktop_page--;}}
     }
    }
    else if(action==2&&!wifi_screen&&!smb_log_screen&&!ota_screen&&!sgx_screen&&!calendar_screen&&!settings_screen&&!sd_screen){cal_open();}
    else if(action==1){
     if(calendar_screen)calendar_touch(last_x,last_y,now);
     else if(settings_screen)settings_touch(last_x,last_y,now);
     else if(sd_screen)sd_ui_touch(last_x,last_y);
     else if(alarm_settings_screen)alarm_settings_touch(last_x,last_y);
     else if(smb_log_screen)smb_log_touch(last_x,last_y);
    else if(ota_screen)ota_ui_touch(last_x,last_y);
    else if(sgx_screen)sgx_ui_touch(last_x,last_y);
     else if(bt_screen)bt_ui_touch(last_x,last_y);
     else if(audio_settings_screen)audio_settings_touch(last_x,last_y);
     else if(clock_screen)clock_touch(last_x,last_y);
     else if(wifi_screen)wifi_touch(last_x,last_y);
     else if(photo_settings_screen){photo_settings_action=1;photo_settings_touch(last_x,last_y,mono.tv_sec,now);}
     else if(music_screen)music_touch(last_x,last_y);
     else if(photo_mode&&have_photo&&!night_visible)photo_settings_screen=1;
     else if(mp_active)media_player_touch(last_x,last_y,hw_msec(mono));
     else if(desktop_page==1)yt_ui_touch(last_x,last_y);
     else if(desktop_page==-1)ha_ui_touch(last_x,last_y);
     else bento_touch_home(last_x,last_y,night_visible,now);
    }
   }
   if(m12_request)settings_return=0;
   if(settings_return&&!(cal_screen||clock_screen||calendar_screen||settings_screen||sd_screen||alarm_settings_screen||smb_log_screen||ota_screen||sgx_screen||bt_screen||audio_settings_screen||photo_settings_screen||wifi_screen||music_screen)){settings_screen=1;settings_return=0;}
   touch_wake_policy(photo_settings_action,mono.tv_sec);dirty=1;
  }
  if(force_day&&mono.tv_sec>=day_until){force_day=0;dirty=1;}
  now=time(NULL);
  kms_drain_events();
  if(kms_failed){
   kms_failed=0;
   sgx_stop_pipe();
   bento_on_screen=0;
   dirty=1;
   sgx_report("nano-home","RENDERER=CPU_SAFE CPU_UI=1 GPU_UI=0 DIRECT_KMS=0 DETAILS=sgx-kms.txt\n");
   sgx_report("stage9","RENDERER=CPU_SAFE CPU_UI=1 GPU_UI=0 DIRECT_KMS=0 DETAILS=sgx-kms.txt\n");
   sgx_summary_mode("CPU_SAFE",kms_active?"DRM_KMS_CPU":"FB0");
  }
  if(!kms_active&&kms_try_init(W,H))bento_on_screen=0;
  int pure_gpu=sgx_live_gpu_ui()&&kms_active;
  int buddy_visible=bento_home_interactive&&!topbar_open&&!topbar_anim_h&&!topbar_drag_y&&
                    !(photo_mode&&have_photo&&!night_visible);
  if(m12_request){
   m12_request=0;
   if(pure_gpu&&!mp_active&&!hw_alarm()&&!hw_blanked&&!desktop_slide_active&&desktop_page==0&&
      !photo_night(now)&&!(photo_mode&&have_photo)){
    topbar_drag_y=topbar_anim_h=topbar_open=0;
    m12_begin(now);
    action=0;
   } else fprintf(stderr,"[m12] unavailable: need daytime GPU home without photo/video\n");
  } else if(m12.active){
   if(action||!pure_gpu||!buddy_visible||desktop_slide_active||mp_active||hw_alarm()||hw_blanked)
    m12_stop("CANCEL");
   else if(!sgx_busy&&!kms_flip_pending)m12_confirm(kms_confirmed,sgx_mono_us());
   if(!m12.active)bento_on_screen=0;
   dirty=1;
  }
  int bento_anim_tick=bento_buddy_tick(hw_msec(mono),buddy_visible);
  if(pure_gpu && !hw_blanked && !sgx_busy && !kms_flip_pending &&
     kms_confirmed<KMS_TEST_FRAMES)dirty=1;
  if(pure_gpu&&bento_anim_tick){dirty=1;bento_anim_tick=0;}
  if(!(kms_active&&kms_flip_pending)&&(dirty||now/60!=last)){
   if(pure_gpu&&sgx_busy){sgx_pending=1;}
   else if(pure_gpu){
    last=now/60;dirty=0;
    int shade_moving=topbar_drag_y>0||topbar_anim_h!=(topbar_open?BENTO_TOP_SHADE_H:0);
    sgx_shared->ui_perf_mode=shade_moving?SGX_UI_PERF_SHADE:
                             buddy_visible?SGX_UI_PERF_BUDDY:SGX_UI_PERF_NONE;
    sgx_shared->perf_id=0;
    if(m12.active){
     sgx_shared->perf_id=++m12.frame;
     sgx_shared->perf_scene=m12.scene;
     sgx_shared->ui_perf_mode=m12.scene==5?SGX_UI_PERF_SHADE:SGX_UI_PERF_BUDDY;
    }
    sgx_shared->ui_frame_start_us=sgx_shared->ui_perf_mode?sgx_mono_us():0;
    if(have_photo&&(!m12.active||m12.scene>=3))sgx_publish_image(GPU_IMG_PHOTO,W,H,photo,photo_gen?photo_gen:1U);
    int keep_slide_dl=(desktop_slide_active&&desktop_slide_have_frames&&sgx_shared->slide_gen==desktop_slide_gen);
    if(!keep_slide_dl){
     g_gpu_dl_enabled=1;gpu_dl_begin(&sgx_shared->dl_cur);
     if(m12.active&&m12.scene<3){
      /* The compositor draws these probes directly, without a display list. */
      sgx_new_scene();
     }else if(m12.active){
      unsigned phase=bento_cube_phase;
      int drag=topbar_drag_y, height=topbar_anim_h;
      bento_cube_phase=m12.scene==4?m12.index:0;
      if(m12.scene==5)
       topbar_drag_y=topbar_anim_h=1+(BENTO_TOP_SHADE_H-2)*m12.index/(M12_PERIOD-1);
      bento_on_screen=0;
      sgx_new_scene();render(m12.frozen,0);
      bento_cube_phase=phase;
      topbar_drag_y=drag;topbar_anim_h=height;
      bento_on_screen=0;
     }else{
      sgx_new_scene();render(now,0);hw_keys_render();render_alarm();
     }
     gpu_dl_end();g_gpu_dl_enabled=0;
    }
    photo_display_state("/run/pd10/photo-display.txt",now);
    sgx_shared->gpu_ui_mode=1;
    sgx_shared->slide_active=desktop_slide_active;
    sgx_shared->slide_x=desktop_slide_x;
    sgx_shared->slide_dir=desktop_slide_dir;
    sgx_shared->slide_gen=desktop_slide_gen;
    if(sgx_shared->ui_frame_start_us)
     sgx_shared->ui_prepare_us=sgx_mono_us()-sgx_shared->ui_frame_start_us;
    if(!sgx_submit_view(now,0)){
     if(m12.active)m12_stop("SUBMIT_ERROR");
     dirty=1;
    }else if(m12.active){
     m12.pending=1;
     m12.start=sgx_shared->ui_frame_start_us;
     if(!m12.index)m12.last=m12.start;
     m12.expect=kms_confirmed+1;
    }
    if(!ready){int r=open("/run/pd10/home-ready",O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(r>=0){close(r);ready=1;}}
   } else {
    last=now/60;dirty=0;if(!kms_active&&kms_try_init(W,H))bento_on_screen=0;uint16_t *kms_dst=kms_prepare_backbuffer(W,H,0);pixels=kms_dst?kms_dst:pixels_ram;sgx_new_scene();render(now,0);hw_keys_render();render_alarm();photo_display_state("/run/pd10/photo-display.txt",now);if(sgx_shared&&!sgx_busy){sgx_shared->gpu_ui_mode=0;if(desktop_slide_active&&sgx_shared->slide_gen!=desktop_slide_gen){memcpy(sgx_shared->prev_image,desktop_prev_frame,sizeof sgx_shared->prev_image);memcpy(sgx_shared->image,desktop_next_frame,sizeof sgx_shared->image);sgx_shared->offset=0;sgx_shared->bytes=SGX_VISIBLE;sgx_shared->slide_gen=desktop_slide_gen;}sgx_shared->slide_active=desktop_slide_active;sgx_shared->slide_x=desktop_slide_x;sgx_shared->slide_dir=desktop_slide_dir;}int sgx_ok=sgx_submit_view(now,0);int direct_gpu=(sgx_ok&&sgx_shared&&sgx_shared->direct_kms);if(!direct_gpu&&(!sgx_ok||(sgx_shared&&sgx_shared->mesa_active))){if(!sgx_ok&&sgx_count){bento_on_screen=0;sgx_new_scene();render(now,0);hw_keys_render();render_alarm();}int y0=ui_dirty_y0<0?0:ui_dirty_y0,y1=ui_dirty_y1>H?H:ui_dirty_y1,x0=ui_dirty_x0<0?0:ui_dirty_x0,x1=ui_dirty_x1>W?W:ui_dirty_x1;if(kms_dst){if(!kms_flip_direct(x0,y0,x1,y1)){bento_on_screen=0;dirty=1;}}else if(x1>x0){size_t rb=(size_t)(x1-x0)*2U;for(int y=y0;y<y1;y++)memcpy((char*)fb+(size_t)y*f.line_length+(size_t)x0*2U,pixels+y*W+x0,rb);}}pixels=pixels_ram;if(!ready){int r=open("/run/pd10/home-ready",O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(r>=0){close(r);ready=1;}}
   }
  }
  else if(!pure_gpu&&!(kms_active&&kms_flip_pending)&&bento_anim_tick&&!hw_blanked&&!sgx_busy&&!(photo_mode&&have_photo&&!night_visible)){uint16_t *kms_dst=kms_prepare_backbuffer(W,H,0);pixels=kms_dst?kms_dst:pixels_ram;if(bento_anim_redraw(ui_daylight,bento_eq_active())){int eq_redrawn=bento_eq_redraw(ui_daylight);int skip_mesa=(sgx_shared&&sgx_shared->mesa_active);if(skip_mesa||!sgx_submit_view(now,0)){int ax0=BENTO_ANIM_X,ay0=BENTO_ANIM_Y,ax1=BENTO_ANIM_X+BENTO_ANIM_W,ay1=BENTO_ANIM_Y+BENTO_ANIM_H;if(eq_redrawn){if(BENTO_EQ_X<ax0)ax0=BENTO_EQ_X;if(BENTO_EQ_Y<ay0)ay0=BENTO_EQ_Y;if(BENTO_EQ_X+BENTO_EQ_W>ax1)ax1=BENTO_EQ_X+BENTO_EQ_W;if(BENTO_EQ_Y+BENTO_EQ_H>ay1)ay1=BENTO_EQ_Y+BENTO_EQ_H;}if(kms_dst){if(!kms_flip_direct(ax0,ay0,ax1,ay1)){bento_on_screen=0;dirty=1;}}else{for(int y=BENTO_ANIM_Y;y<BENTO_ANIM_Y+BENTO_ANIM_H;y++)memcpy((char*)fb+y*f.line_length+BENTO_ANIM_X*2,pixels+y*W+BENTO_ANIM_X,BENTO_ANIM_W*2);if(eq_redrawn){for(int y=BENTO_EQ_Y;y<BENTO_EQ_Y+BENTO_EQ_H;y++)memcpy((char*)fb+y*f.line_length+BENTO_EQ_X*2,pixels+y*W+BENTO_EQ_X,BENTO_EQ_W*2);}}}}pixels=pixels_ram;}
  else if(!kms_flip_pending&&sgx_active&&!hw_blanked&&!sgx_busy&&sgx_dots>=0&&sgx_second!=(int)(now&1)&&!sgx_submit_view(now,1))dirty=1;
  struct pollfd waits[6];nfds_t nw=0;
  if(sgx_link>=0)waits[nw++]=(struct pollfd){.fd=sgx_link,.events=POLLIN};
  if(touch_fd>=0)waits[nw++]=(struct pollfd){.fd=touch_fd,.events=POLLIN};
  if(wifi_pipe>=0)waits[nw++]=(struct pollfd){.fd=wifi_pipe,.events=POLLIN};
  if(bt_pipe>=0)waits[nw++]=(struct pollfd){.fd=bt_pipe,.events=POLLIN};
  if(hw_key_fd>=0)waits[nw++]=(struct pollfd){.fd=hw_key_fd,.events=POLLIN};
  if(kms_active&&kms_fd>=0&&kms_flip_pending)waits[nw++]=(struct pollfd){.fd=kms_fd,.events=POLLIN};
  (void)poll(waits,nw,kms_flip_pending?25:mp_active?33:bento_ui_animating()?20:music_ui_animating()?100:(desktop_page==1&&!yt_keyboard&&yt_ui_busy())?150:sgx_ui_animating()?150:buddy_visible?75:(hw_keys.power_down?100:1000));
 }
 media_player_close(1);
 sgx_stop_pipe();pixels=pixels_ram;kms_close();hw_keys_close();wifi_stop();wifi_forget_form();smb_ui_clear_secrets();
 if(touch_fd>=0)close(touch_fd);
 if(graphics)ioctl(tty,KDSETMODE,KD_TEXT);
 if(tty>=0)close(tty);
 if(gpu>=0)close(gpu);
 munmap(fb,bytes);close(fd);return 0;
}
