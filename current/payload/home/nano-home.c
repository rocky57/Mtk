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
#include "wifi-backend.h"
#define W 1024
#define H 600
static uint16_t pixels[W*H], overlay[W*H], area[W*H];
#define PHOTO_PATH "/run/pd10/slides/current.ppm"
#define NEXT_PATH "/run/pd10/photo-next"
static uint16_t photo[W*H];
static ino_t photo_ino;
static struct timespec photo_mtime;
static int have_photo=0, photo_mode=0, force_day=0, touch_fd=-1;
enum photo_display_mode { PHOTO_AUTO, PHOTO_DAY, PHOTO_NIGHT };
static enum photo_display_mode photo_display_mode=PHOTO_AUTO;
static char photo_label[48]="Waiting for SD photos";
static unsigned touch_count;static int last_x=-1,last_y=-1;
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
static int refresh_photo_status(void){char next[48]="Waiting for SD photos";FILE *f=fopen("/run/pd10/photo-status.txt","r");if(f){if(fgets(next,sizeof(next),f))next[strcspn(next,"\r\n")]=0;fclose(f);}if(!strcmp(next,photo_label))return 0;strcpy(photo_label,next);return 1;}
static void audio_request(const char *p){int fd=open(p,O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(fd>=0)close(fd);}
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
#include "wifi-ui.h"
#include "touch-filter.h"
#include "clock-touch-ui.h"
static const char *photo_mode_name(void){return photo_display_mode==PHOTO_DAY?"DAY":photo_display_mode==PHOTO_NIGHT?"NIGHT":"AUTO";}
static int photo_night(time_t now){
 struct tm t;
 if(photo_display_mode==PHOTO_NIGHT)return 1;
 if(photo_display_mode==PHOTO_DAY||force_day||clock_estimated||!clock_valid(now))return 0;
 return localtime_r(&now,&t)&&(t.tm_hour>=22||t.tm_hour<6);
}
static void photo_choose_mode(void){photo_display_mode=(enum photo_display_mode)((photo_display_mode+1)%3);}
static void photo_show(void){photo_mode=have_photo;photo_display_mode=PHOTO_DAY;}
static void photo_mode_button(int x,int y,int w,int h){char s[24];snprintf(s,sizeof(s),"MODE: %s",photo_mode_name());wifi_button(x,y,w,h,s,0,1);}
static void photo_display_state(const char *path,time_t now){
 int night=photo_night(now),other=cal_screen||clock_screen||wifi_screen;
 char tmp[PATH_MAX];if(strlen(path)>sizeof(tmp)-5)return;snprintf(tmp,sizeof(tmp),"%s.tmp",path);
 FILE *f=fopen(tmp,"w");if(!f)return;
 fprintf(f,"MODE=%s NIGHT=%d FRAME=%d FULLSCREEN=%d VISIBLE=%d REASON=%s\n",photo_mode_name(),night,have_photo,photo_mode,
  have_photo&&!night&&!other,other?"other-screen":!have_photo?"no-frame":night?"night":photo_mode?"fullscreen":"background");
 if(fclose(f)||rename(tmp,path))unlink(tmp);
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
 fclose(f);memcpy(photo,area,sizeof(photo));return 1;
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
static void request_next_photo(void){
 int fd=open(NEXT_PATH,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
 if(fd>=0)close(fd);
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
static void battery_badge(int night){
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
static void background(int night){
 if(!night&&have_photo){memcpy(pixels,photo,sizeof(photo));return;}for(int y=0;y<H;y++)for(int x=0;x<W;x++){
 unsigned r=night?8:12+(unsigned)(x*35/W)+(unsigned)(y*13/H);
 unsigned g=night?11:35+(unsigned)(x*43/W)+(unsigned)(y*25/H);
 unsigned b=night?17:48+(unsigned)(x*40/W)+(unsigned)(y*32/H);
 pixels[y*W+x]=rgb(r,g,b);
}}
static char net_url[80]="Network settings: waiting",net_pin[80]="",net_agenda[192]="Calendar not configured",net_weather[80]="",net_alarm[80]="";
static int net_label(const char *file,char *one,size_t n,char *two,size_t m){
 char a[192]="",b[80]="";FILE*f=fopen(file,"r");if(f){if(fgets(a,sizeof a,f))a[strcspn(a,"\r\n")]=0;if(two&&fgets(b,sizeof b,f))b[strcspn(b,"\r\n")]=0;fclose(f);}
 if(!*a)return 0;int changed=strncmp(one,a,n-1)!=0;snprintf(one,n,"%.*s",(int)n-1,a);if(two){changed|=strncmp(two,b,m-1)!=0;snprintf(two,m,"%.*s",(int)m-1,b);}return changed;
}
static int refresh_net(void){int c=net_label("/run/pd10/net-display.txt",net_url,sizeof net_url,net_pin,sizeof net_pin);c|=net_label("/run/pd10/net-calendar.txt",net_agenda,sizeof net_agenda,NULL,0);c|=net_label("/run/pd10/net-weather.txt",net_weather,sizeof net_weather,NULL,0);c|=net_label("/run/pd10/alarm-status.txt",net_alarm,sizeof net_alarm,NULL,0);int old=clock_estimated;refresh_clock_source();return c||old!=clock_estimated;}
static void render_alarm(void){if(!strncmp(net_alarm,"ALARM RINGING",13)){panel(220,5,584,58,rgb(130,53,30),250);text(240,22,"ALARM - TAP TO DISMISS",2,rgb(255,255,255));}}
static void render(time_t now,int preview){
 if(cal_screen){cal_render();return;}
 if(clock_screen){clock_render();return;}
 if(wifi_screen){wifi_render(preview);return;}
 struct tm t; char stamp[64],date[64];localtime_r(&now,&t);
 int valid=clock_valid(now),night=photo_night(now);
 uint16_t white=rgb(240,246,250),muted=rgb(161,187,203),mint=rgb(118,228,190),amber=rgb(231,169,112);
 background(night);
 if(!valid){strcpy(stamp,"--:--");strcpy(date,"Tap clock to set time");}else{strftime(stamp,sizeof(stamp),"%H:%M",&t);strftime(date,sizeof(date),"%a, %d %b %Y",&t);if(clock_estimated)snprintf(date,sizeof(date),"ESTIMATE - SET CLOCK");}
 if(photo_mode&&!night&&have_photo){panel(22,20,190,52,rgb(9,24,36),200);text(40,29,stamp,2,white);battery_badge(0);text(250,35,usb_label,1,muted);wifi_button(500,18,222,46,"WI-FI",0,1);wifi_button(42,532,220,48,"HOME",0,1);wifi_button(288,532,270,48,"NEXT PHOTO",0,1);photo_mode_button(600,532,350,48);return;}
 if(night){text(42,32,"NANO HOME / NIGHT",2,muted);text(260,188,stamp,10,amber);text(330,360,date,2,muted);wifi_button(42,493,240,48,"SHOW PHOTO",0,1);wifi_button(310,493,360,48,"TIME / TOUCH SETTINGS",0,1);photo_mode_button(714,493,264,48);battery_badge(1);text(42,568,usb_label,1,muted);text(420,568,have_photo?"PHOTO IN RAM / TAP SHOW PHOTO":"NO PHOTO IN RAM",1,muted);wifi_button(500,18,222,46,"WI-FI",0,1);return;}
 if(have_photo){panel(20,15,480,88,rgb(9,24,36),200);panel(20,103,552,203,rgb(9,24,36),155);}
 text(42,24,"TABLETOS",2,white);text(246,24,"NANO HOME",2,mint);wifi_button(500,18,222,46,wifi_data.state==W_IP?"WI-FI CONNECTED":"WI-FI / SETTINGS",wifi_data.state==W_IP,1);text(42,66,"PD10 / NATIVE FRAMEBUFFER",1,muted);text(335,66,usb_label,1,(!strcmp(usb_label,"USB: CONNECTED")||!strcmp(usb_label,"USB: SD RO + DEBUG")||!strcmp(usb_label,"USB: SD RW + DEBUG"))?mint:muted);text(630,66,sd_label,1,muted);battery_badge(0);
 text(40,108,stamp,9,white);text(46,275,date,2,white);
 panel(588,108,390,182,rgb(13,28,44),212);rect(610,130,4,36,mint);text(628,128,"Calendar",2,white);{char label[55];snprintf(label,sizeof label,"%.54s",net_url);text(610,176,label,1,white);snprintf(label,sizeof label,"%.54s",net_pin);text(610,199,label,1,mint);snprintf(label,sizeof label,"%.54s",net_agenda);text(610,228,label,1,muted);snprintf(label,sizeof label,"%.54s",net_weather);text(610,254,label,1,muted);}
 panel(42,331,448,180,rgb(11,26,40),220);rect(64,352,4,36,amber);text(82,350,"Local audio",2,white);{char display_audio[42];snprintf(display_audio,sizeof(display_audio),"%.40s",audio_label);text(64,397,display_audio,1,muted);}wifi_button(64,445,180,48,"PLAY / STOP",0,1);wifi_button(260,445,180,48,"NEXT MP3",0,1);
 panel(510,331,468,180,rgb(11,26,40),220);rect(532,352,4,36,mint);text(550,350,"Photos",2,white);{char s[42];snprintf(s,sizeof(s),"%.40s",photo_label);text(532,397,s,1,muted);}wifi_button(532,445,196,48,"SHOW PHOTO",0,1);wifi_button(746,445,210,48,"NEXT PHOTO",0,1);
 rect(0,552,W,48,rgb(9,24,36));
 text(40,568,preview?"HOST PREVIEW / CPU":(caps&PD10_G2D_BLEND)?"G2D BLEND VERIFIED":(caps&PD10_G2D_COPY)?"G2D COPY VERIFIED / CPU UI":"CPU RENDERER",1,mint);
 wifi_button(354,558,212,36,"TOUCH CAL",0,1);
 photo_mode_button(600,558,350,36);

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
  photo_choose_mode();if(photo_display_mode!=PHOTO_DAY||photo_night(night))return 5;
  photo_choose_mode();if(photo_display_mode!=PHOTO_NIGHT||!photo_night(day))return 6;
  have_photo=1;photo_show();if(!photo_mode||photo_night(night)||photo_display_mode!=PHOTO_DAY)return 7;
  photo_choose_mode();photo_choose_mode();if(photo_display_mode!=PHOTO_AUTO||!photo_night(night))return 8;
  puts("PASS: AUTO / DAY / NIGHT, estimated clock, touch wake and explicit photo preview");return 0;
 }
 if(argc==4&&!strcmp(argv[1],"--photo-display-test")){
  have_photo=1;photo_display_mode=PHOTO_NIGHT;clock_estimated=0;force_day=0;
  if(!strcmp(argv[3],"show"))photo_show();
  else if(!strcmp(argv[3],"empty"))have_photo=0;
  else if(!strcmp(argv[3],"settings"))wifi_screen=1;
  else if(strcmp(argv[3],"night"))return 2;
  photo_display_state(argv[2],1797202800);return 0;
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
 int tty=open("/dev/tty0",O_RDWR|O_CLOEXEC);int graphics=tty>=0&&ioctl(tty,KDSETMODE,KD_GRAPHICS)==0;
 signal(SIGINT,sig);signal(SIGTERM,sig);getcaps();refresh_photo();refresh_clock_source();touch_fd=open_touch();int cal_started=touch_fd>=0;if(cal_started)cal_open();
 fprintf(stderr,"HOME G2D capabilities copy=%s blend=%s\n",caps&PD10_G2D_COPY?"PASS":"NO",caps&PD10_G2D_BLEND?"PASS":"NO");
 int ready=0;
 struct timespec mono;time_t last=(time_t)-1,reopen=0,day_until=0,sd_next=0,wifi_next=0;int dirty=1;
 while(!stop){time_t now=time(NULL);clock_gettime(CLOCK_MONOTONIC,&mono);
  if(mono.tv_sec>=sd_next){sd_next=mono.tv_sec+1;if(refresh_sd())dirty=1;if(refresh_audio())dirty=1;if(refresh_usb())dirty=1;if(refresh_battery())dirty=1;if(refresh_photo())dirty=1;if(refresh_photo_status())dirty=1;if(refresh_net())dirty=1;}
  if(touch_fd<0&&mono.tv_sec>=reopen){reopen=mono.tv_sec+5;touch_fd=open_touch();if(touch_fd>=0){dirty=1;if(!cal_started){cal_open();cal_started=1;}}}
  if(cal_screen&&mono.tv_sec>=cal_deadline){cal_screen=0;dirty=1;}
  if(wifi_poll()){if(wifi_page*5>=wifi_data.count)wifi_page=0;dirty=1;}
  if(mono.tv_sec>=wifi_next&&wifi_pid<0){wifi_next=mono.tv_sec+(wifi_screen?5:30);wifi_start(W_STATUS,NULL);}
  int night_visible=photo_night(now);
  int photo_visible=photo_mode&&have_photo&&!night_visible;
  int action=touch_action();if(action){
   if(cal_screen)cal_touch(last_x,last_y,action);
   else {
    cal_map(&last_x,&last_y);
    if(!strncmp(net_alarm,"ALARM RINGING",13)&&action==1&&last_y<70){audio_request("/run/pd10/alarm-dismiss");dirty=1;}
    else if(action==2&&!wifi_screen){cal_open();}
    else if(action==1){
     if(clock_screen)clock_touch(last_x,last_y);
     else if(wifi_screen)wifi_touch(last_x,last_y);
     else if(hit(last_x,last_y,500,18,222,46)){wifi_screen=1;wifi_page=0;wifi_hint[0]=0;wifi_start(W_SCAN,NULL);}
     else if((night_visible&&hit(last_x,last_y,714,493,264,48))||(photo_visible&&hit(last_x,last_y,600,532,350,48))||(!night_visible&&!photo_visible&&hit(last_x,last_y,600,558,350,36)))photo_choose_mode();
     else if((night_visible&&hit(last_x,last_y,42,493,240,48))||(!night_visible&&!photo_visible&&hit(last_x,last_y,532,445,196,48)))photo_show();
     else if(photo_visible&&hit(last_x,last_y,42,532,220,48))photo_mode=0;
     else if((photo_visible&&hit(last_x,last_y,288,532,270,48))||(!photo_visible&&!night_visible&&hit(last_x,last_y,746,445,210,48)))request_next_photo();
     else if(hit(last_x,last_y,354,558,212,36)&&!photo_visible&&!night_visible)cal_open();
     else if((photo_visible&&hit(last_x,last_y,22,20,190,52))||
      (!photo_visible&&!night_visible&&hit(last_x,last_y,20,100,552,210))||
      (night_visible&&(hit(last_x,last_y,240,178,560,245)||hit(last_x,last_y,310,493,360,48))))clock_open(now);
     else if(!photo_visible&&!night_visible&&hit(last_x,last_y,64,445,180,48))audio_request("/run/pd10/audio-toggle");
     else if(!photo_visible&&!night_visible&&hit(last_x,last_y,260,445,180,48))audio_request("/run/pd10/audio-next");
     else if(last_x<W/2)photo_mode=!photo_mode;
     else request_next_photo();
    }
   }
   force_day=1;day_until=mono.tv_sec+300;dirty=1;
  }
  if(force_day&&mono.tv_sec>=day_until){force_day=0;dirty=1;}
  now=time(NULL);if(dirty||now/60!=last){last=now/60;dirty=0;render(now,0);render_alarm();photo_display_state("/run/pd10/photo-display.txt",now);for(int y=0;y<H;y++)memcpy((char*)fb+y*f.line_length,pixels+y*W,W*2);if(!ready){int r=open("/run/pd10/home-ready",O_WRONLY|O_CREAT|O_CLOEXEC,0600);if(r>=0){close(r);ready=1;}}}
  struct pollfd waits[2];nfds_t nw=0;
  if(touch_fd>=0)waits[nw++]=(struct pollfd){.fd=touch_fd,.events=POLLIN};
  if(wifi_pipe>=0)waits[nw++]=(struct pollfd){.fd=wifi_pipe,.events=POLLIN};
  (void)poll(waits,nw,1000);
 }
 wifi_stop();wifi_forget_form();
 if(touch_fd>=0)close(touch_fd);
 if(graphics)ioctl(tty,KDSETMODE,KD_TEXT);
 if(tty>=0)close(tty);
 if(gpu>=0)close(gpu);
 munmap(fb,bytes);close(fd);return 0;
}
