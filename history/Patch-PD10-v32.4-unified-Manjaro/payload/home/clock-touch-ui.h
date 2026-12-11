/* SPDX-License-Identifier: GPL-2.0-only */
/* Explicit user clock setting also updates the native RTC when available. */
#include <linux/rtc.h>
#ifndef NANO_BUILD_EPOCH
#define NANO_BUILD_EPOCH 0
#endif
static int clock_screen,cal_screen,cal_step,cal_active,clock_estimated;
static time_t cal_deadline;
static int cal_rx[5],cal_ry[5];
static const int cal_tx[]={100,923,100,923,512},cal_ty[]={95,95,505,505,300};
static double cal_a[6]={1,0,0,0,1,0};
static char cal_hint[64],clock_hint[80],clock_source[80]="Clock not synchronized",rtc_raw_label[90];
static int clock_fields[5];
static int month_days(int year,int month){static const int d[]={31,28,31,30,31,30,31,31,30,31,30,31};return month>=1&&month<=12?d[month-1]+(month==2&&year%4==0&&(year%100!=0||year%400==0)):0;}
static int date_valid(int y,int m,int d,int h,int mi,int s){return y>=2020&&y<=2095&&m>=1&&m<=12&&d>=1&&d<=month_days(y,m)&&h>=0&&h<24&&mi>=0&&mi<60&&s>=0&&s<60;}
static int parse_rtc(const char *line,time_t *result){
 int y,m,d,h,mi,s,n=0;
 if(sscanf(line,"%d-%d-%d %d:%d:%d%n",&y,&m,&d,&h,&mi,&s,&n)!=6||strspn(line+n,"\r\n ")!=strlen(line+n)||!date_valid(y,m,d,h,mi,s))return 0;
 int64_t days=0;for(int yr=1970;yr<y;yr++)days+=365+(month_days(yr,2)==29);for(int mo=1;mo<m;mo++)days+=month_days(y,mo);days+=d-1;
 int64_t epoch=days*86400+h*3600+mi*60+s;*result=(time_t)epoch;return (int64_t)*result==epoch;
}
static int read_rtc_file(const char *path,time_t *epoch,char *line,size_t size){
 FILE *f=fopen(path,"r");if(!f){snprintf(line,size,"RTC read: %s",strerror(errno));return 0;}
 errno=0;int ok=fgets(line,size,f)!=NULL,err=errno;fclose(f);if(!ok){snprintf(line,size,"RTC read: %s",err?strerror(err):"empty");return 0;}
 line[strcspn(line,"\r\n")]=0;return parse_rtc(line,epoch);
}
static int sync_rtc(const char *path){
 char line[128];time_t epoch;
 if(!read_rtc_file(path,&epoch,line,sizeof(line))){printf("RTC INVALID: %s\n",line);return 1;}
 struct timespec ts={epoch,0};if(clock_settime(CLOCK_REALTIME,&ts)){printf("RTC SET FAILED: %s\n",strerror(errno));return 1;}
 printf("RTC OK (UTC): %s\n",line);return 0;
}
static int seed_clock(void){
 time_t now=time(NULL);if(now>=1577836800){puts("ESTIMATE / SYSTEM TIME - SET CLOCK");return 0;}
 if(NANO_BUILD_EPOCH<1577836800)return 1;
 struct timespec ts={(time_t)NANO_BUILD_EPOCH,0};if(clock_settime(CLOCK_REALTIME,&ts))return 1;
 puts("ESTIMATE / BUILD TIME - SET CLOCK");return 0;
}
static void refresh_clock_source(void){
 char s[80];FILE *f=fopen("/run/pd10/rtc.txt","r");if(f){if(fgets(s,sizeof(s),f)){s[strcspn(s,"\r\n")]=0;snprintf(clock_source,sizeof(clock_source),"%s",s);clock_estimated=!strncmp(s,"ESTIMATE",8);}fclose(f);}
 f=fopen("/run/pd10/rtc-raw.txt","r");if(f){if(fgets(rtc_raw_label,sizeof(rtc_raw_label),f))rtc_raw_label[strcspn(rtc_raw_label,"\r\n")]=0;fclose(f);}
}
static int clock_valid(time_t now){struct tm t;return localtime_r(&now,&t)&&t.tm_year>=120&&t.tm_year<=195;}
static void clock_open(time_t now){
 struct tm t;if(!clock_valid(now))now=(time_t)NANO_BUILD_EPOCH;
 if(!clock_valid(now)||!localtime_r(&now,&t)){clock_fields[0]=2026;clock_fields[1]=1;clock_fields[2]=1;clock_fields[3]=12;clock_fields[4]=0;}
 else {clock_fields[0]=t.tm_year+1900;clock_fields[1]=t.tm_mon+1;clock_fields[2]=t.tm_mday;clock_fields[3]=t.tm_hour;clock_fields[4]=t.tm_min;}
 clock_hint[0]=0;clock_screen=1;
}
static void clock_adjust(int field,int d){
 int lo[]={2020,1,1,0,0},hi[]={2095,12,month_days(clock_fields[0],clock_fields[1]),23,59};
 int v=clock_fields[field]+d;if(v<lo[field])v=hi[field];if(v>hi[field])v=lo[field];clock_fields[field]=v;
 int days=month_days(clock_fields[0],clock_fields[1]);if(clock_fields[2]>days)clock_fields[2]=days;
}
static int clock_local_epoch(const int *f,time_t *epoch){
 if(!date_valid(f[0],f[1],f[2],f[3],f[4],0))return 0;
 struct tm t={.tm_year=f[0]-1900,.tm_mon=f[1]-1,.tm_mday=f[2],.tm_hour=f[3],.tm_min=f[4],.tm_isdst=-1},r;
 *epoch=mktime(&t);return *epoch!=(time_t)-1&&localtime_r(epoch,&r)&&r.tm_year==f[0]-1900&&r.tm_mon==f[1]-1&&r.tm_mday==f[2]&&r.tm_hour==f[3]&&r.tm_min==f[4];
}
static void clock_save(void){
 time_t epoch;if(!clock_local_epoch(clock_fields,&epoch)){snprintf(clock_hint,sizeof(clock_hint),"Invalid local time (check date / DST)");return;}
 struct timespec ts={epoch,0};if(clock_settime(CLOCK_REALTIME,&ts)){snprintf(clock_hint,sizeof(clock_hint),"Cannot set time: %.45s",strerror(errno));return;}
 clock_estimated=0;
 struct tm utc;int saved=0,fd=open("/dev/rtc0",O_RDWR|O_CLOEXEC);
 if(fd>=0){if(gmtime_r(&epoch,&utc)){struct rtc_time rt={.tm_sec=utc.tm_sec,.tm_min=utc.tm_min,.tm_hour=utc.tm_hour,.tm_mday=utc.tm_mday,.tm_mon=utc.tm_mon,.tm_year=utc.tm_year};saved=ioctl(fd,RTC_SET_TIME,&rt)==0;}close(fd);}
 snprintf(clock_source,sizeof(clock_source),"%s",saved?"MANUAL / RTC SAVED":"MANUAL / THIS BOOT (RTC unavailable)");
 FILE *f=fopen("/run/pd10/rtc.txt","w");if(f){fprintf(f,"%s\n",clock_source);fclose(f);}clock_screen=0;
}
static void clock_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(118,228,190);
 rect(0,0,W,H,rgb(13,25,38));text(32,26,"Date and time",2,white);wifi_button(850,18,142,48,"BACK",0,2);
 text(32,88,"Local time / Europe-Warsaw. SET CLOCK also saves to RTC if available.",1,muted);
 text(32,118,clock_source,1,mint);
 if(rtc_raw_label[0])text(32,143,rtc_raw_label,1,muted);
 const char *names[]={"YEAR","MONTH","DAY","HOUR","MINUTE"};
 for(int i=0;i<5;i++){int x=32+i*195;char s[16];snprintf(s,sizeof(s),i==0?"%04d":"%02d",clock_fields[i]);
  text(x+10,170,names[i],1,muted);wifi_button(x,206,180,60,"+",0,2);rect(x,278,180,72,rgb(29,48,64));text(x+(180-(int)strlen(s)*20)/2,296,s,2,white);wifi_button(x,362,180,60,"-",0,2);}
 wifi_button(32,456,450,66,"SET CLOCK",1,2);wifi_button(500,456,492,66,"CALIBRATE TOUCH",0,2);
 text(32,554,clock_hint[0]?clock_hint:"RTC save is attempted only when you set the clock.",1,muted);
}
static void cal_open(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);cal_deadline=t.tv_sec+60;cal_screen=1;cal_step=0;cal_hint[0]=0;}
static void clock_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){clock_screen=0;return;}
 for(int i=0;i<5;i++){int bx=32+i*195;if(hit(x,y,bx,206,180,60)){clock_adjust(i,1);return;}if(hit(x,y,bx,362,180,60)){clock_adjust(i,-1);return;}}
 if(hit(x,y,32,456,450,66))clock_save();else if(hit(x,y,500,456,492,66))cal_open();
}
static double ab(double a){return a<0?-a:a;}
static int cal_fit(const int *x,const int *y,double *a){
 double ux=x[1]-x[0],uy=y[1]-y[0],vx=x[2]-x[0],vy=y[2]-y[0],det=ux*vy-uy*vx;
 if(ab(det)<60000)return 0;
 double b[6]={823*vy/det,-823*vx/det,0,-410*uy/det,410*ux/det,0};
 b[2]=100-b[0]*x[0]-b[1]*y[0];b[5]=95-b[3]*x[0]-b[4]*y[0];
 if(ab(b[0])>4||ab(b[1])>4||ab(b[3])>4||ab(b[4])>4)return 0;
 for(int i=3;i<5;i++)if(ab(b[0]*x[i]+b[1]*y[i]+b[2]-cal_tx[i])>70||ab(b[3]*x[i]+b[4]*y[i]+b[5]-cal_ty[i])>65)return 0;
 memcpy(a,b,sizeof(b));return 1;
}
static void cal_map(int *x,int *y){/* Stock transform only as a fallback; never applied to calibration points. */
 int a,b;if(!cal_active){a=(4190208-6995* *x)>>12;b=(2398* *y)>>12;}else {a=(int)(cal_a[0]* *x+cal_a[1]* *y+cal_a[2]+0.5);b=(int)(cal_a[3]* *x+cal_a[4]* *y+cal_a[5]+0.5);}*x=a<0?0:a>=W?W-1:a;*y=b<0?0:b>=H?H-1:b;}
static void cal_render(void){
 uint16_t white=rgb(235,246,251),mint=rgb(118,228,190),muted=rgb(157,181,198);
 rect(0,0,W,H,rgb(13,25,38));text(32,20,"Touch calibration",2,white);
 char msg[72];snprintf(msg,sizeof(msg),"Tap target %d / 5 and lift finger",cal_step+1);text(180,cal_step==4?195:265,msg,2,white);
 text(170,cal_step==4?390:335,cal_hint[0]?cal_hint:"Hold anywhere for 2 seconds to cancel.",1,muted);
 int x=cal_tx[cal_step],y=cal_ty[cal_step];rect(x-25,y-2,51,5,mint);rect(x-2,y-25,5,51,mint);rect(x-6,y-6,13,13,white);
 text(32,570,"RAM only / hold to skip / auto skip after 60s idle.",1,muted);
}
static void cal_touch(int x,int y,int action){
 if(action==2){cal_screen=0;return;}
 struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);cal_deadline=t.tv_sec+60;
 FILE *f=fopen("/run/pd10/touch-cal.txt",cal_step?"a":"w");if(f){fprintf(f,"Point %d raw=%d,%d target=%d,%d\n",cal_step+1,x,y,cal_tx[cal_step],cal_ty[cal_step]);fclose(f);}
 cal_rx[cal_step]=x;cal_ry[cal_step]=y;
 if(++cal_step==5){if(cal_fit(cal_rx,cal_ry,cal_a)){cal_active=1;cal_screen=0;FILE *f=fopen("/run/pd10/touch-cal.txt","a");if(f){fprintf(f,"CAL PASS %.5f %.5f %.5f %.5f %.5f %.5f\n",cal_a[0],cal_a[1],cal_a[2],cal_a[3],cal_a[4],cal_a[5]);fclose(f);}}else{FILE *f=fopen("/run/pd10/touch-cal.txt","a");if(f){fputs("CAL FAIL inconsistent points\n",f);fclose(f);}cal_step=0;snprintf(cal_hint,sizeof(cal_hint),"Points inconsistent - retry slowly.");}}
}
#ifdef NANO_HOST_TEST
static int clock_cal_test(void){
 time_t e;if(!parse_rtc("2026-12-09 11:08:14",&e)||e!=1796814494)return 1;
 if(parse_rtc("2026-02-29 12:00:00",&e)||parse_rtc("2010-01-01 00:00:00",&e)||parse_rtc("2026-01-01 12:00:00 xyz",&e))return 2;
 if(!parse_rtc("2028-02-29 23:59:59",&e))return 3;
 clock_fields[0]=2028;clock_fields[1]=1;clock_fields[2]=31;clock_adjust(1,1);if(clock_fields[2]!=29)return 4;
 int f[]={2026,12,9,12,8};setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);tzset();if(!clock_local_epoch(f,&e)||e!=1796814480)return 5;
 int rx[5],ry[5];double a[6];for(int i=0;i<5;i++){rx[i]=cal_tx[i]*2;ry[i]=cal_ty[i]*2;}if(!cal_fit(rx,ry,a)||ab(a[0]-0.5)>0.01)return 9;for(int i=0;i<5;i++){rx[i]=1023-cal_tx[i];ry[i]=cal_ty[i];}if(!cal_fit(rx,ry,a)||ab(a[0]+1)>0.01)return 6;
 for(int i=0;i<5;i++){rx[i]=cal_ty[i];ry[i]=cal_tx[i]*599/1023;}if(!cal_fit(rx,ry,a))return 7;
 rx[4]+=100;if(cal_fit(rx,ry,a))return 8;
 return 0;
}
#endif
