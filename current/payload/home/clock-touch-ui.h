/* SPDX-License-Identifier: GPL-2.0-only */
/* Explicit user clock setting also updates the native RTC when available. */
#include <limits.h>
#include <linux/rtc.h>
#ifndef NANO_BUILD_EPOCH
#define NANO_BUILD_EPOCH 0
#endif
static int clock_screen,cal_screen,cal_step,cal_active,cal_manual,cal_boot_state,clock_estimated;
static time_t cal_deadline,cal_boot_deadline;
static int cal_rx[5],cal_ry[5];
static const int cal_tx[]={100,923,100,923,512},cal_ty[]={95,95,505,505,300};
/* Measured PD10 GT827 swapped-axis fallback (raw X vertical 0..1024, Y horizontal 0..600). */
static const double cal_default[6]={0.01220,1.72486,-22.66723,0.57974,-0.02431,5.10212};
static double cal_a[6]={0.01220,1.72486,-22.66723,0.57974,-0.02431,5.10212};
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
 bento_sub_bg();text(32,26,"Date and time",2,white);wifi_button(850,18,142,48,"BACK",0,2);
 text(32,88,"Local time / Europe-Warsaw. SET CLOCK also saves to RTC if available.",1,muted);
 text(32,118,clock_source,1,mint);
 if(rtc_raw_label[0])text(32,143,rtc_raw_label,1,muted);
 const char *names[]={"YEAR","MONTH","DAY","HOUR","MINUTE"};
 for(int i=0;i<5;i++){int x=32+i*195;char s[16];snprintf(s,sizeof(s),i==0?"%04d":"%02d",clock_fields[i]);
  text(x+10,170,names[i],1,muted);wifi_button(x,206,180,60,"+",0,2);rect(x,278,180,72,rgb(29,48,64));text(x+(180-(int)strlen(s)*20)/2,296,s,2,white);wifi_button(x,362,180,60,"-",0,2);}
 wifi_button(32,456,450,66,"SET CLOCK",1,2);wifi_button(500,456,492,66,"CALIBRATE TOUCH",0,2);
 text(32,554,clock_hint[0]?clock_hint:"RTC save is attempted only when you set the clock.",1,muted);
}
static void cal_open_mode(int manual){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);cal_deadline=t.tv_sec+60;cal_screen=1;cal_step=0;cal_manual=manual;cal_hint[0]=0;}
static void cal_open(void){cal_open_mode(1);}
static void clock_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){clock_screen=0;return;}
 for(int i=0;i<5;i++){int bx=32+i*195;if(hit(x,y,bx,206,180,60)){clock_adjust(i,1);return;}if(hit(x,y,bx,362,180,60)){clock_adjust(i,-1);return;}}
 if(hit(x,y,32,456,450,66))clock_save();else if(hit(x,y,500,456,492,66))cal_open();
}
static double ab(double a){return a<0?-a:a;}
static int cal_finite_bound(double v,double lim){return v==v&&ab(v)<=lim;}
static int cal_matrix_valid(const double *a){
 for(int i=0;i<6;i++)if(!cal_finite_bound(a[i],(i==2||i==5)?4096.0:4.0))return 0;
 return ab(a[0]*a[4]-a[1]*a[3])>=0.05;
}
static const char *cal_path_env(const char *env,const char *def){const char *v=getenv(env);return (v&&v[0])?v:def;}
static const char *cal_sd_cache_path(void){return cal_path_env("PD10_TOUCH_CAL_FILE","/run/pd10/sd-touch-cal.conf");}
static const char *cal_sd_missing_path(void){return cal_path_env("PD10_TOUCH_CAL_MISSING_FILE","/run/pd10/sd-touch-cal.missing");}
static const char *cal_sd_save_path(void){return cal_path_env("PD10_TOUCH_CAL_SAVE_REQ","/run/pd10/touch-cal-save-request");}
static const char *cal_log_path(void){return cal_path_env("PD10_TOUCH_CAL_LOG","/run/pd10/touch-cal.txt");}
static int cal_parse_line(const char *line,double *out){
 double b[6];int n=0;
 if(strncmp(line,"PD10CAL 1 ",10)!=0)return 0;
 if(sscanf(line,"PD10CAL 1 %lf %lf %lf %lf %lf %lf%n",&b[0],&b[1],&b[2],&b[3],&b[4],&b[5],&n)!=6)return 0;
 if(strspn(line+n,"\r\n ")!=strlen(line+n)||!cal_matrix_valid(b))return 0;
 memcpy(out,b,sizeof b);return 1;
}
static int cal_write_atomic(const char *path,const char *data,size_t len){
 char tmp[PATH_MAX];int n=snprintf(tmp,sizeof tmp,"%s.XXXXXX",path);
 if(n<=0||(size_t)n>=sizeof tmp)return 0;
 int fd=mkstemp(tmp);if(fd<0)return 0;
 int ok=!fchmod(fd,0600);
 size_t off=0;
 while(ok&&off<len){ssize_t z=write(fd,data+off,len-off);if(z<0&&errno==EINTR)continue;if(z<=0)ok=0;else off+=(size_t)z;}
 if(ok&&fsync(fd))ok=0;
 if(close(fd))ok=0;
 if(!ok||rename(tmp,path)!=0){(void)unlink(tmp);return 0;}
 return 1;
}
static const char *cal_local_path(void){
 const char *mode=getenv("PD10_EMMC_STATE");
 return mode&&!strcmp(mode,"rw")?cal_path_env("PD10_TOUCH_CAL_LOCAL","/etc/pd10-touch-cal.conf"):NULL;
}
static int cal_read_matrix(const char *path,double *b,int *corrupt){
 if(corrupt)*corrupt=0;
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0){if(errno==ELOOP&&corrupt)*corrupt=1;return 0;}
 struct stat st;char buf[257];ssize_t nr=-1;
 if(fstat(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=256){
  nr=read(fd,buf,sizeof buf-1);
 }
 close(fd);
 if(nr<=0||nr!=st.st_size||memchr(buf,0,(size_t)nr)){if(corrupt)*corrupt=1;return 0;}
 buf[nr]=0;
 if(!cal_parse_line(buf,b)){if(corrupt)*corrupt=1;return 0;}
 return 1;
}
static int cal_save_local(const char *path,const char *line,size_t len){
 double verify[6],expected[6];
 if(!cal_parse_line(line,expected)||!cal_write_atomic(path,line,len))return 0;
 char dir[PATH_MAX];
 if(strlen(path)>=sizeof dir)return 0;
 strcpy(dir,path);
 char *slash=strrchr(dir,'/');
 if(!slash)return 0;
 *slash=0;
 int fd=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
 if(fd<0)return 0;
 int synced=fsync(fd)==0;
 close(fd);
 if(!synced||!cal_read_matrix(path,verify,NULL))return 0;
 for(int i=0;i<6;i++)if(verify[i]!=expected[i])return 0;
 return 1;
}
static int cal_load_best(int *corrupt){
 double b[6];
 const char *path=cal_local_path();
 int local=path&&cal_read_matrix(path,b,NULL);
 const char *source=local?"EMMC":"SD";
 if(!local){
  if(!cal_read_matrix(cal_sd_cache_path(),b,corrupt))return 0;
  struct stat st;
  if(path&&lstat(path,&st)<0&&errno==ENOENT){
   char line[256];
   int n=snprintf(line,sizeof line,"PD10CAL 1 %.17g %.17g %.17g %.17g %.17g %.17g\n",b[0],b[1],b[2],b[3],b[4],b[5]);
   source=n>0&&(size_t)n<sizeof line&&cal_save_local(path,line,(size_t)n)?"SD_MIGRATED":"SD_MIGRATION_FAILED";
  }
 }
 memcpy(cal_a,b,sizeof cal_a);cal_active=1;
 FILE *f=fopen(cal_log_path(),"w");
 if(f){fprintf(f,"CAL LOADED %s %.6f %.6f %.6f %.6f %.6f %.6f\n",source,cal_a[0],cal_a[1],cal_a[2],cal_a[3],cal_a[4],cal_a[5]);fclose(f);}
 return 1;
}
static int cal_queue_sd_save(const double *a){
 if(!cal_matrix_valid(a))return 0;
 char line[160];int n=snprintf(line,sizeof line,"PD10CAL 1 %.6f %.6f %.6f %.6f %.6f %.6f\n",a[0],a[1],a[2],a[3],a[4],a[5]);
 if(n<=0||(size_t)n>=sizeof line)return 0;
 const char *path=cal_local_path();
 if(path){
  int saved=cal_save_local(path,line,(size_t)n);
  FILE *log=fopen(cal_log_path(),"a");
  if(log){fprintf(log,"CAL EMMC %s\n",saved?"VERIFIED":"FAILED");fclose(log);}
 }
 (void)cal_write_atomic(cal_sd_cache_path(),line,(size_t)n);
 (void)unlink(cal_sd_missing_path());
 return cal_write_atomic(cal_sd_save_path(),line,(size_t)n);
}
static int cal_boot_init(time_t now_mono){
 int corrupt=0;
 if(cal_load_best(&corrupt)){cal_boot_state=2;return 1;}
 if(corrupt||access(cal_sd_missing_path(),F_OK)==0){cal_boot_state=2;cal_open_mode(0);return 1;}
 cal_boot_state=1;cal_boot_deadline=now_mono+8;
 return 0;
}
static int cal_boot_poll(time_t now_mono,int ui_busy){
 if(cal_boot_state==0)return 0;
 if(!cal_active&&!cal_manual&&cal_step==0){
  int corrupt=0;
  if(cal_load_best(&corrupt)){
   cal_boot_state=2;
   if(cal_screen){cal_screen=0;return 1;}
   return 1;
  }
  if(cal_boot_state==1&&(corrupt||access(cal_sd_missing_path(),F_OK)==0||now_mono>=cal_boot_deadline)){
   cal_boot_state=2;
   if(!ui_busy&&!cal_screen){cal_open_mode(0);return 1;}
  }
 }
 return 0;
}
static int cal_fit(const int *x,const int *y,double *a){
 double ux=x[1]-x[0],uy=y[1]-y[0],vx=x[2]-x[0],vy=y[2]-y[0],det=ux*vy-uy*vx;
 if(ab(det)<60000)return 0;
 double b[6]={823*vy/det,-823*vx/det,0,-410*uy/det,410*ux/det,0};
 b[2]=100-b[0]*x[0]-b[1]*y[0];b[5]=95-b[3]*x[0]-b[4]*y[0];
 if(!cal_matrix_valid(b))return 0;
 for(int i=3;i<5;i++)if(ab(b[0]*x[i]+b[1]*y[i]+b[2]-cal_tx[i])>70||ab(b[3]*x[i]+b[4]*y[i]+b[5]-cal_ty[i])>65)return 0;
 memcpy(a,b,sizeof(b));return 1;
}
static int cal_round(double v){return v>=0?(int)(v+0.5):(int)(v-0.5);}
static void cal_map(int *x,int *y){/* Measured PD10 fallback until SD/manual calibration is active. */
 const double *m=cal_active?cal_a:cal_default;
 int a=cal_round(m[0]* *x+m[1]* *y+m[2]);
 int b=cal_round(m[3]* *x+m[4]* *y+m[5]);
 *x=a<0?0:a>=W?W-1:a;*y=b<0?0:b>=H?H-1:b;}
static void cal_render(void){
 uint16_t white=rgb(235,246,251),mint=rgb(118,228,190),muted=rgb(157,181,198);
 bento_sub_bg();text(32,20,"Touch calibration",2,white);
 char msg[72];snprintf(msg,sizeof(msg),"Tap target %d / 5 and lift finger",cal_step+1);text(180,cal_step==4?195:265,msg,2,white);
 text(170,cal_step==4?390:335,cal_hint[0]?cal_hint:"Hold anywhere for 2 seconds to cancel.",1,muted);
 int x=cal_tx[cal_step],y=cal_ty[cal_step];rect(x-25,y-2,51,5,mint);rect(x-2,y-25,5,51,mint);rect(x-6,y-6,13,13,white);
 text(32,570,cal_local_path()?"Saves to eMMC + SD backup / hold 2s to skip / 60s timeout.":"Saves to SD / hold 2s to skip / 60s timeout.",1,muted);
}
static void cal_touch(int x,int y,int action){
 if(action==2){cal_screen=0;cal_manual=0;return;}
 struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);cal_deadline=t.tv_sec+60;
 FILE *f=fopen(cal_log_path(),cal_step?"a":"w");if(f){fprintf(f,"Point %d raw=%d,%d target=%d,%d\n",cal_step+1,x,y,cal_tx[cal_step],cal_ty[cal_step]);fclose(f);}
 cal_rx[cal_step]=x;cal_ry[cal_step]=y;
 if(++cal_step==5){if(cal_fit(cal_rx,cal_ry,cal_a)){cal_active=1;cal_screen=0;cal_manual=0;cal_boot_state=2;int queued=cal_queue_sd_save(cal_a);FILE *f=fopen(cal_log_path(),"a");if(f){fprintf(f,"CAL PASS %.5f %.5f %.5f %.5f %.5f %.5f%s\n",cal_a[0],cal_a[1],cal_a[2],cal_a[3],cal_a[4],cal_a[5],queued?" SD_QUEUED":" SD_QUEUE_FAIL");fclose(f);}}else{FILE *f=fopen(cal_log_path(),"a");if(f){fputs("CAL FAIL inconsistent points\n",f);fclose(f);}cal_step=0;snprintf(cal_hint,sizeof(cal_hint),"Points inconsistent - retry slowly.");}}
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
 /* Fallback must map PD10 right-side raw points accurately without clipping. */
 cal_active=0;int px=178,py=547;cal_map(&px,&py);if(px<900||px>950||py<80||py>110)return 10;
 px=833;py=540;cal_map(&px,&py);if(px<890||px>950||py<450||py>520)return 11;
 double parsed[6];
 if(!cal_parse_line("PD10CAL 1 0.012200 1.724860 -22.667230 0.579740 -0.024310 5.102120\n",parsed))return 12;
 if(cal_parse_line("PD10CAL 1 0 0 0 0 0 0\n",parsed)||cal_parse_line("PD10CAL 2 1 0 0 0 1 0\n",parsed)||cal_parse_line("PD10CAL 1 1 0 0 0 1 0 junk\n",parsed))return 13;
 return 0;
}
#endif
