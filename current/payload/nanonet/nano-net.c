/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
/* Reproduce the CI libc checks in host tests, without overriding stronger
 * fortification already selected by the compiler or build environment. */
#if defined(NANO_HOST_TEST) && !defined(_FORTIFY_SOURCE)
#define _FORTIFY_SOURCE 2
#endif
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <net/if.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <linux/reboot.h>
#include <linux/fs.h>
#include "rtc-sync.h"
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "tls.h"
#include "radio-m3u.h"
#include "smb-upload.h"
#include "ota-github.h"
#include "ha-client.h"
#include "yt-client.h"
#include "media-hub.h"
#ifdef NANO_MBEDTLS
#include <mbedtls/version.h>
#include <mbedtls/sha256.h>
#else
#include <openssl/sha.h>
#endif
#define RUN "/run/pd10"
#define CACHE "/run/pd10-net"
#define PORT 8080
#define MAXICS (512U*1024U)
#define MAXMP3 (16U*1024U*1024U)
#define MAXMSG 32768
#define TZ_WARSAW "CET-1CEST,M3.5.0,M10.5.0/3"
static char myip[INET_ADDRSTRLEN],pin[9],secret[33],auth[64],session_token[49];
static char cache_dir[PATH_MAX]=CACHE,run_dir[PATH_MAX]=RUN,settings[PATH_MAX]="/etc/nano-home.conf";
static char spotify_token_file[PATH_MAX]="/etc/nano-home.spotify-token";
static char smb_secret_file[PATH_MAX]="/etc/pd10-smb-secret";
static char smb_photo_secret_file[PATH_MAX]="/etc/pd10-smb-photo-secret";
static char ha_token_file[PATH_MAX]="/etc/pd10-ha-token";
static char web_pass_file[PATH_MAX]="/etc/pd10-web-pass";
static char yt_oauth_file[PATH_MAX]="/etc/pd10-yt-oauth";
static unsigned short webport=PORT;
static uint32_t mask=0xffffff00U;
static int test_mode=0;
static volatile sig_atomic_t dying;
static void stop(int s){(void)s;dying=1;}
static int equal(const char*a,const char*b);
static int url_decode(char*s);
static void music_native_clear(void);
static int music_spotify_state(void);
static int path(char*out,size_t n,const char*dir,const char*name){size_t dl=strlen(dir),nl=strlen(name);if(dl+1+nl>=n)return 0;memcpy(out,dir,dl);out[dl]='/';memcpy(out+dl+1,name,nl+1);return 1;}
static int read_bounded(const char*dir,const char*name,char*out,size_t cap){
 char p[PATH_MAX];if(cap<2||!path(p,sizeof p,dir,name))return -1;int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return -1;
 struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uintmax_t)st.st_size>=cap){close(fd);return -1;}
 size_t want=(size_t)st.st_size,used=0;while(used<want){ssize_t n=read(fd,out+used,want-used);if(n<=0){close(fd);return -1;}used+=(size_t)n;}
 char extra;ssize_t n=read(fd,&extra,1);close(fd);if(n!=0)return -1;out[used]=0;return (int)used;
}
static int clear_google_cache(void){
 DIR*d=opendir(cache_dir);if(!d)return errno==ENOENT?0:-1;int dirfd_value=dirfd(d),rc=0;struct dirent*e;
 while((e=readdir(d))){if(strcmp(e->d_name,"google.ics")&&strncmp(e->d_name,"google.ics.",11))continue;struct stat st;
  if(fstatat(dirfd_value,e->d_name,&st,AT_SYMLINK_NOFOLLOW)){if(errno!=ENOENT)rc=-1;continue;}
  if(S_ISREG(st.st_mode)&&unlinkat(dirfd_value,e->d_name,0)&&errno!=ENOENT)rc=-1;
 }
 closedir(d);return rc;
}
static char runtime_version[32]="unknown";
static void load_runtime_version(void){
 char p[PATH_MAX],linebuf[64];const char*file="/etc/pd10-runtime-version";
 if(test_mode&&path(p,sizeof p,run_dir,"runtime-version"))file=p;
 FILE*f=fopen(file,"r");if(!f)return;if(!fgets(linebuf,sizeof linebuf,f)){fclose(f);return;}fclose(f);linebuf[strcspn(linebuf,"\r\n")]=0;
 size_t n=strlen(linebuf);int valid=linebuf[0]=='v'&&n<sizeof runtime_version;for(size_t i=1;valid&&linebuf[i];i++)if(!isdigit((unsigned char)linebuf[i])&&linebuf[i]!='.')valid=0;
 if(valid)memcpy(runtime_version,linebuf,n+1);
}
static int atomic(const char*dir,const char*name,const char*data){char p[PATH_MAX],tmp[PATH_MAX];if(!path(p,sizeof p,dir,name)||snprintf(tmp,sizeof tmp,"%s.XXXXXX",p)>=(int)sizeof tmp)return -1;int f=mkstemp(tmp);if(f<0)return -1;FILE*w=fdopen(f,"w");if(!w){close(f);unlink(tmp);return -1;}int ok=fputs(data,w)>=0;if(fclose(w))ok=0;if(!ok||rename(tmp,p)){unlink(tmp);return -1;}return 0;}
static int line(const char*dir,const char*name,char*b,size_t n){char p[PATH_MAX];if(!path(p,sizeof p,dir,name))return 0;int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return 0;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)){close(fd);return 0;}FILE*f=fdopen(fd,"r");if(!f){close(fd);return 0;}int ok=fgets(b,(int)n,f)!=NULL;fclose(f);if(ok)b[strcspn(b,"\r\n")]=0;return ok;}
static void status(const char*s){(void)atomic(run_dir,"net-status.txt",s);}
static int random_bytes(void*p,size_t n){int f=open("/dev/urandom",O_RDONLY|O_CLOEXEC);if(f<0)return -1;size_t off=0;while(off<n){ssize_t r=read(f,(char*)p+off,n-off);if(r<=0){close(f);return -1;}off+=(size_t)r;}close(f);return 0;}
/* Read-only storage measurement. No fallback to page cache or write tests. */
static int bench_read(const char*dev,const char*kind){
 int f=open(dev,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_DIRECT|O_CLOEXEC);struct stat st;uint64_t size=0;
 if(f<0||fstat(f,&st)||!S_ISBLK(st.st_mode)||ioctl(f,BLKGETSIZE64,&size)||size<4U*1024U*1024U){if(f>=0)close(f);printf("%s benchmark unavailable (direct read)\n",kind);return 1;}
 void*b=NULL;if(posix_memalign(&b,4096,65536)){close(f);return 1;}struct timespec a,z;clock_gettime(CLOCK_MONOTONIC,&a);size_t done=0;
 while(done<4U*1024U*1024U){ssize_t n=read(f,b,65536);if(n!=65536)break;done+=(size_t)n;}clock_gettime(CLOCK_MONOTONIC,&z);close(f);free(b);
 long long ms=(z.tv_sec-a.tv_sec)*1000LL+(z.tv_nsec-a.tv_nsec)/1000000;if(ms<1)ms=1;
 if(done!=4U*1024U*1024U){printf("%s benchmark incomplete bytes=%zu\n",kind,done);return 1;}
 printf("%s DIRECT_READ bytes=%zu ms=%lld KiB/s=%lld\n",kind,done,ms,(long long)done*1000/(1024*ms));return 0;
}
static int ipv4(const char*s){struct in_addr a;return inet_pton(AF_INET,s,&a)==1;}
static int local_ip(const char*s){struct in_addr a,b;if(inet_pton(AF_INET,s,&a)!=1||inet_pton(AF_INET,myip,&b)!=1)return 0;uint32_t x=ntohl(a.s_addr),y=ntohl(b.s_addr);return x!=0&&x!=0xffffffffU&&(x>>28)<14&&(test_mode||(x>>24)!=127)&&(x&mask)==(y&mask);}
static int safe_value(const char*s,size_t n){if(strlen(s)>=n)return 0;for(;*s;s++)if((unsigned char)*s<32||(unsigned char)*s==127)return 0;return 1;}
static void read_build_tag(char*out,size_t cap){
 char linebuf[64]="";
 if(line(run_dir,"build-tag.txt",linebuf,sizeof linebuf)&&linebuf[0]&&safe_value(linebuf,cap)){
  size_t len=strlen(linebuf);memcpy(out,linebuf,len+1);return;
 }
 if(!test_mode){
  int fd=open("/etc/pd10-build-tag",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat st;
   if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<64){
    FILE*f=fdopen(fd,"r");
    if(f){
     if(fgets(linebuf,sizeof linebuf,f)){
      linebuf[strcspn(linebuf,"\r\n")]=0;
      if(linebuf[0]&&safe_value(linebuf,cap)){size_t len=strlen(linebuf);fclose(f);memcpy(out,linebuf,len+1);return;}
     }
     fclose(f);
    }else close(fd);
   }else close(fd);
  }
 }
 if(cap>=6)memcpy(out,"local",6);
 else if(cap)out[0]=0;
}
static int url_ok(const char*s){if(strncmp(s,"http://",7)&&strncmp(s,"https://",8))return 0;for(;*s;s++)if((unsigned char)*s<=32||(unsigned char)*s>=127||strchr("\"\\<>#",*s))return 0;return 1;}
static int google_url(const char*s){return !strncmp(s,"https://calendar.google.com/calendar/ical/",strlen("https://calendar.google.com/calendar/ical/"))&&url_ok(s);}
static int number(const char*s,int lo,int hi,int*out){char*e;errno=0;long v=strtol(s,&e,10);if(!*s||*e||errno||v<lo||v>hi)return 0;*out=(int)v;return 1;}
static int coord(const char*s,double lo,double hi){char*e;double x=strtod(s,&e);return *s&&!*e&&x>=lo&&x<=hi&&strlen(s)<16;}
struct config{char cast[16],ics[1024],radio[768],lat[16],lon[16],spotify_client[129],spotify_redirect[192],spotify_device[129],spotify_uri[256],spotify_query[256],smb_share[256],smb_ota_share[256],smb_user[65],smb_photo_share[256],smb_photo_user[65],ha_host[96];int hour,minute,days,volume,alarm,source,track,cast_music_volume,local_volume,smb_enabled,smb_photo_enabled,ha_port;};
#define SPOTIFY_DEFAULT_REDIRECT "http://127.0.0.1:8888/callback"
static struct config cfg={.spotify_redirect=SPOTIFY_DEFAULT_REDIRECT,.smb_share=SMB_DEFAULT_SHARE,.smb_ota_share=SMB_DEFAULT_OTA_SHARE,.ha_host="pliki",.hour=6,.minute=30,.days=62,.volume=25,.source=2,.track=1,.cast_music_volume=25,.local_volume=60,.smb_enabled=1,.smb_photo_enabled=0,.ha_port=8123};
static void local_volume_publish(void){
 int v=cfg.local_volume;if(v<0)v=0;if(v>100)v=100;
 char b[16];snprintf(b,sizeof b,"%d\n",v);
 (void)atomic(run_dir,"local-volume.txt",b);
}
static uint64_t alarm_config_generation=1;
static uint64_t smb_config_generation=1;
static int smb_pass_ok(const char*s){
 size_t n=strlen(s);if(n>128)return 0;
 for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)s[i];if(c<32||c>126)return 0;}
 return 1;
}
static int spotify_redirect_ok(const char*s){if(strncmp(s,"http://127.0.0.1:",17)||strchr(s,'?')||strchr(s,'#')||strchr(s,'@')||!url_ok(s))return 0;const char*p=s+17;char port[8];size_t n=0;while(isdigit((unsigned char)*p)&&n<sizeof port-1)port[n++]=*p++;if(!n||*p!='/')return 0;port[n]=0;int value;if(!number(port,1024,65535,&value))return 0;for(;*p;p++)if((unsigned char)*p<33||strchr(" \"<>\\",*p))return 0;return 1;}
static int spotify_id_ok(const char*s,size_t max){size_t n=strlen(s);if(n>max)return 0;for(;*s;s++)if(!isalnum((unsigned char)*s)&&!strchr("-_.:",*s))return 0;return 1;}
static int spotify_uri_ok(const char*s){const char*p=NULL;if(!strncmp(s,"spotify:track:",14))p=s+14;else if(!strncmp(s,"spotify:playlist:",17))p=s+17;else if(!strncmp(s,"spotify:album:",14))p=s+14;else if(!strncmp(s,"spotify:artist:",15))p=s+15;return p&&*p&&spotify_id_ok(p,128);}
static int config_value(struct config*c,const char*k,const char*v){int n;if(!strcmp(k,"cast")){if(*v&&!ipv4(v))return 0;snprintf(c->cast,sizeof c->cast,"%s",v);return 1;}if(!strcmp(k,"ics")){if(*v&&(!google_url(v)||!safe_value(v,sizeof c->ics)))return 0;snprintf(c->ics,sizeof c->ics,"%s",v);return 1;}if(!strcmp(k,"radio")){if(*v&&(!url_ok(v)||!safe_value(v,sizeof c->radio)))return 0;snprintf(c->radio,sizeof c->radio,"%s",v);return 1;}if(!strcmp(k,"lat")||!strcmp(k,"lon")){int lat=!strcmp(k,"lat");if(*v&&!coord(v,lat?-90:-180,lat?90:180))return 0;snprintf(lat?c->lat:c->lon,16,"%s",v);return 1;}if(!strcmp(k,"spotify_client")){if(*v&&!spotify_id_ok(v,128))return 0;snprintf(c->spotify_client,sizeof c->spotify_client,"%s",v);return 1;}if(!strcmp(k,"spotify_redirect")){if(!*v)v=SPOTIFY_DEFAULT_REDIRECT;if(!safe_value(v,sizeof c->spotify_redirect)||!spotify_redirect_ok(v))return 0;snprintf(c->spotify_redirect,sizeof c->spotify_redirect,"%s",v);return 1;}if(!strcmp(k,"spotify_device")){if(*v&&!spotify_id_ok(v,128))return 0;snprintf(c->spotify_device,sizeof c->spotify_device,"%s",v);return 1;}if(!strcmp(k,"spotify_uri")){if(*v&&!spotify_uri_ok(v))return 0;snprintf(c->spotify_uri,sizeof c->spotify_uri,"%s",v);return 1;}if(!strcmp(k,"spotify_query")){if(!safe_value(v,sizeof c->spotify_query)||strlen(v)>=sizeof c->spotify_query)return 0;snprintf(c->spotify_query,sizeof c->spotify_query,"%s",v);return 1;}if(!strcmp(k,"smb_share")){if(!*v){c->smb_share[0]=0;return 1;}struct smb_target t;if(!smb_parse_unc(v,&t))return 0;snprintf(c->smb_share,sizeof c->smb_share,"%s",t.canonical);return 1;}if(!strcmp(k,"smb_ota_share")){if(!*v){c->smb_ota_share[0]=0;return 1;}struct smb_target t;if(!smb_parse_unc(v,&t))return 0;snprintf(c->smb_ota_share,sizeof c->smb_ota_share,"%s",t.canonical);return 1;}if(!strcmp(k,"smb_user")){if(!smb_user_ok(v))return 0;size_t ulen=strlen(v);memcpy(c->smb_user,v,ulen+1);return 1;}if(!strcmp(k,"smb_photo_share")){if(!*v){c->smb_photo_share[0]=0;return 1;}struct smb_target t;if(!smb_parse_unc(v,&t))return 0;snprintf(c->smb_photo_share,sizeof c->smb_photo_share,"%s",t.canonical);return 1;}if(!strcmp(k,"smb_photo_user")){if(!smb_user_ok(v))return 0;size_t ulen=strlen(v);memcpy(c->smb_photo_user,v,ulen+1);return 1;}if(!strcmp(k,"ha_host")){if(!*v){snprintf(c->ha_host,sizeof c->ha_host,"pliki");return 1;}if(!ha_host_ok(v))return 0;snprintf(c->ha_host,sizeof c->ha_host,"%.95s",v);return 1;}if(!strcmp(k,"ha_port")&&number(v,1,65535,&n)){c->ha_port=n;return 1;}if(!strcmp(k,"smb_enabled")&&number(v,0,1,&n))c->smb_enabled=n;else if(!strcmp(k,"smb_photo_enabled")&&number(v,0,1,&n))c->smb_photo_enabled=n;else if(!strcmp(k,"hour")&&number(v,0,23,&n))c->hour=n;else if(!strcmp(k,"minute")&&number(v,0,59,&n))c->minute=n;else if(!strcmp(k,"days")&&number(v,1,127,&n))c->days=n;else if(!strcmp(k,"volume")&&number(v,1,70,&n))c->volume=n;else if(!strcmp(k,"alarm")&&number(v,0,1,&n))c->alarm=n;else if(!strcmp(k,"source")&&number(v,0,3,&n))c->source=n;else if(!strcmp(k,"track")&&number(v,1,128,&n))c->track=n;else if(!strcmp(k,"cast_music_volume")&&number(v,0,70,&n))c->cast_music_volume=n;else if(!strcmp(k,"local_volume")&&number(v,0,100,&n))c->local_volume=n;else return 0;return 1;}
static void config_load(void){int fd=open(settings,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>8192){close(fd);return;}FILE*f=fdopen(fd,"r");if(!f){close(fd);return;}struct config n=cfg;char b[2048];int good=1;while(fgets(b,sizeof b,f)){if(!strchr(b,'\n')&&!feof(f)){good=0;break;}b[strcspn(b,"\r\n")]=0;char*eq=strchr(b,'=');if(!eq){good=0;break;}*eq++=0;if(!config_value(&n,b,eq)){good=0;break;}}fclose(f);if(good)cfg=n;}

/* Only settings need durability; frequent /run status updates stay cheap. */
static int settings_atomic(const char*dir,const char*name,const char*data){
 char p[PATH_MAX],tmp[PATH_MAX];if(!path(p,sizeof p,dir,name)||snprintf(tmp,sizeof tmp,"%s.XXXXXX",p)>=(int)sizeof tmp)return -1;
 int f=mkstemp(tmp);if(f<0)return -1;
 if(fchmod(f,0600)){close(f);unlink(tmp);return -1;}
 FILE*w=fdopen(f,"w");if(!w){close(f);unlink(tmp);return -1;}
 int ok=fputs(data,w)>=0&&!fflush(w)&&!fsync(fileno(w));if(fclose(w))ok=0;
 if(!ok||rename(tmp,p)){unlink(tmp);return -1;}
 /* Directory sync may fail after rename: report uncertain durability. */
 int d=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d<0)return -2;
 int rc=fsync(d);close(d);return rc?-2:0;
}
/* The manifest is an index, never an input for paths or credentials.
 * Regenerate it from local files after the existing validated SD import. */
static const char *vault_status="Oczekiwanie na odczyt ustawień";
static int vault_refresh(const char *dir,const char *state){
 static const char *const files[]={
  "nano-home.conf","pd10-smb-secret","pd10-smb-photo-secret","pd10-ha-token",
  "nano-home.spotify-token","pd10-web-pass","pd10-yt-oauth","pd10-wpa.conf",
  "pd10-touch-cal.conf"
 };
 if(!state||strcmp(state,"rw")){
  vault_status="RAM — ustawienia mogą zniknąć po restarcie";
  return 0;
 }
 vault_status="eMMC — błąd aktualizacji indeksu";
 char p[PATH_MAX],buf[512]="PD10_VAULT=1\nFILES=",old[512];
 struct stat st;
 size_t used=strlen(buf);
 int first=1;
 for(size_t i=0;i<sizeof files/sizeof files[0];i++){
  if(!path(p,sizeof p,dir,files[i]))return -1;
  if(lstat(p,&st)){if(errno==ENOENT)continue;return -1;}
  if(!S_ISREG(st.st_mode)||st.st_size<=0)continue;
  int n=snprintf(buf+used,sizeof buf-used,"%s%s",first?"":" ",files[i]);
  if(n<0||(size_t)n>=sizeof buf-used-1)return -1;
  used+=(size_t)n;first=0;
 }
 buf[used++]='\n';buf[used]=0;
 if(!path(p,sizeof p,dir,"pd10-vault.db"))return -1;
 if(!lstat(p,&st)){
  if(!S_ISREG(st.st_mode)||st.st_nlink!=1)return -1;
  if(st.st_size==(off_t)used&&(st.st_mode&0777)==0600){
   int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
   if(fd<0)return -1;
   ssize_t got=read(fd,old,sizeof old);close(fd);
   if(got<0)return -1;
   if(got==(ssize_t)used&&!memcmp(buf,old,used)){
    vault_status="eMMC — indeks aktualny";
    return 0;
   }
  }
 }else if(errno!=ENOENT)return -1;
 if(settings_atomic(dir,"pd10-vault.db",buf))return -1;
 vault_status="eMMC — indeks zapisany";
 return 1;
}
static int config_save(void){char text[8192],parent[PATH_MAX];snprintf(text,sizeof text,"cast=%s\nics=%s\nradio=%s\nlat=%s\nlon=%s\nspotify_client=%s\nspotify_redirect=%s\nspotify_device=%s\nspotify_uri=%s\nspotify_query=%s\nsmb_enabled=%d\nsmb_share=%s\nsmb_ota_share=%s\nsmb_user=%s\nsmb_photo_enabled=%d\nsmb_photo_share=%s\nsmb_photo_user=%s\nha_host=%s\nha_port=%d\nhour=%d\nminute=%d\ndays=%d\nvolume=%d\nalarm=%d\nsource=%d\ntrack=%d\ncast_music_volume=%d\nlocal_volume=%d\n",cfg.cast,cfg.ics,cfg.radio,cfg.lat,cfg.lon,cfg.spotify_client,cfg.spotify_redirect,cfg.spotify_device,cfg.spotify_uri,cfg.spotify_query,cfg.smb_enabled,cfg.smb_share,cfg.smb_ota_share,cfg.smb_user,cfg.smb_photo_enabled,cfg.smb_photo_share,cfg.smb_photo_user,cfg.ha_host,cfg.ha_port,cfg.hour,cfg.minute,cfg.days,cfg.volume,cfg.alarm,cfg.source,cfg.track,cfg.cast_music_volume,cfg.local_volume);snprintf(parent,sizeof parent,"%s",settings);char*q=strrchr(parent,'/');if(!q)return -1;*q++=0;int written=settings_atomic(parent,q,text);if(written)return written;char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);(void)atomic(run_dir,"cast-track",track);local_volume_publish();char hah[128];snprintf(hah,sizeof hah,"%.95s:%d\n",cfg.ha_host[0]?cfg.ha_host:"pliki",cfg.ha_port>0?cfg.ha_port:8123);(void)atomic(run_dir,"ha-host.txt",hah);char spm[PATH_MAX];if(cfg.smb_photo_enabled&&cfg.smb_photo_share[0])(void)atomic(run_dir,"smb-photo-active","1\n");else if(path(spm,sizeof spm,run_dir,"smb-photo-active"))(void)unlink(spm);return 0;}
static int smb_pass_save_to(const char*fpath,const char*pass){
 if(!pass||!*pass){
  char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",fpath);
  char*q=strrchr(parent,'/');if(!q)return -1;*q=0;
  if(unlink(fpath)){if(errno==ENOENT)return 0;return -1;}
  int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -2;
  int rc=fsync(fd);close(fd);return rc?-2:0;
 }
 if(!smb_pass_ok(pass)||(!test_mode&&geteuid()!=0))return -1;
 char b[160],parent[PATH_MAX];
 int n=snprintf(b,sizeof b,"pass=%s\n",pass);
 if(n<0||(size_t)n>=sizeof b){smb_zero(b,sizeof b);return -1;}
 snprintf(parent,sizeof parent,"%s",fpath);
 char*q=strrchr(parent,'/');if(!q){smb_zero(b,sizeof b);return -1;}*q=0;
 int rc=settings_atomic(parent,strrchr(fpath,'/')+1,b);
 smb_zero(b,sizeof b);
 if(rc==-1)return -1;
 struct stat st;
 if(lstat(fpath,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid()))return -1;
 return rc;
}
static int smb_pass_load_from(const char*fpath,char*out,size_t cap){
 out[0]=0;
 int fd=open(fpath,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return 0;
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||st.st_size<=0||st.st_size>256||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid())){close(fd);return 0;}
 FILE*f=fdopen(fd,"r");if(!f){close(fd);return 0;}
 char b[256]="";int ok=fgets(b,sizeof b,f)!=NULL&&!ferror(f);fclose(f);
 if(ok){
  b[strcspn(b,"\r\n")]=0;
  if(!strncmp(b,"pass=",5)&&smb_pass_ok(b+5)&&b[5]){size_t plen=strlen(b+5);if(plen<cap)memcpy(out,b+5,plen+1);else ok=0;}
  else ok=0;
 }
 smb_zero(b,sizeof b);return ok&&out[0]?1:0;
}
static int smb_pass_load(char*out,size_t cap){return smb_pass_load_from(smb_secret_file,out,cap);}
static int smb_pass_has(void){char tmp[129];int ok=smb_pass_load(tmp,sizeof tmp);smb_zero(tmp,sizeof tmp);return ok;}
static int smb_pass_remove(void){return smb_pass_save_to(smb_secret_file,"");}
static int smb_pass_save(const char*pass){return smb_pass_save_to(smb_secret_file,pass);}
static int smb_photo_pass_load(char*out,size_t cap){return smb_pass_load_from(smb_photo_secret_file,out,cap);}
static int smb_photo_pass_has(void){char tmp[129];int ok=smb_photo_pass_load(tmp,sizeof tmp);smb_zero(tmp,sizeof tmp);return ok;}
static int smb_photo_pass_remove(void){return smb_pass_save_to(smb_photo_secret_file,"");}
static int smb_photo_pass_save(const char*pass){return smb_pass_save_to(smb_photo_secret_file,pass);}
static int smb_settings_publish(void){
 char body[512];
 snprintf(body,sizeof body,"PD10SMB 2 %llu %d %d\n%.255s\n%.64s\n",
  (unsigned long long)smb_config_generation,cfg.smb_enabled,smb_pass_has(),cfg.smb_share,cfg.smb_user);
 return atomic(run_dir,"smb-settings.txt",body);
}
static void smb_settings_advance(void){
 if(++smb_config_generation==0)smb_config_generation=1;
 (void)smb_settings_publish();
}
static int ha_token_load(char*out,size_t cap){
 out[0]=0;
 int fd=open(ha_token_file,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return 0;
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||st.st_size<=0||st.st_size>320||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid())){close(fd);return 0;}
 FILE*f=fdopen(fd,"r");if(!f){close(fd);return 0;}
 char b[320]="";int ok=fgets(b,sizeof b,f)!=NULL&&!ferror(f);fclose(f);
 if(ok){
  b[strcspn(b,"\r\n")]=0;
  const char*tok=!strncmp(b,"token=",6)?b+6:b;
  if(ha_token_ok(tok)){size_t tlen=strlen(tok);if(tlen<cap)memcpy(out,tok,tlen+1);else ok=0;}
  else ok=0;
 }
 smb_zero(b,sizeof b);return ok&&out[0]?1:0;
}
static int ha_token_has(void){
 char tmp[256];int ok=ha_token_load(tmp,sizeof tmp);smb_zero(tmp,sizeof tmp);return ok;
}
static int ha_token_remove(void){
 char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",ha_token_file);
 char*q=strrchr(parent,'/');if(!q)return -1;*q=0;
 if(unlink(ha_token_file)){if(errno==ENOENT)return 0;return -1;}
 int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -2;
 int rc=fsync(fd);close(fd);return rc?-2:0;
}
static int ha_token_save(const char*tok){
 if(!tok||!*tok)return ha_token_remove();
 if(!ha_token_ok(tok)||(!test_mode&&geteuid()!=0))return -1;
 char b[288],parent[PATH_MAX];
 int n=snprintf(b,sizeof b,"token=%.255s\n",tok);
 if(n<0||(size_t)n>=sizeof b){smb_zero(b,sizeof b);return -1;}
 snprintf(parent,sizeof parent,"%s",ha_token_file);
 char*q=strrchr(parent,'/');if(!q){smb_zero(b,sizeof b);return -1;}*q=0;
 int rc=settings_atomic(parent,strrchr(ha_token_file,'/')+1,b);
 smb_zero(b,sizeof b);
 if(rc==-1)return -1;
 struct stat st;
 if(lstat(ha_token_file,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid()))return -1;
 return rc;
}
static void ha_host_publish(void){
 char b[128];snprintf(b,sizeof b,"%.95s:%d\n",cfg.ha_host[0]?cfg.ha_host:"pliki",cfg.ha_port>0?cfg.ha_port:8123);
 (void)atomic(run_dir,"ha-host.txt",b);
 char spm[PATH_MAX];
 if(cfg.smb_photo_enabled&&cfg.smb_photo_share[0])(void)atomic(run_dir,"smb-photo-active","1\n");
 else if(path(spm,sizeof spm,run_dir,"smb-photo-active"))(void)unlink(spm);
}
static int alarm_config_publish(void){
 char body[160];snprintf(body,sizeof body,"PD10ALARM 1 %llu %d %d %d %d %d %d\n",
  (unsigned long long)alarm_config_generation,cfg.alarm,cfg.hour,cfg.minute,cfg.days,cfg.source,cfg.volume);
 return atomic(run_dir,"alarm-settings.txt",body);
}
static void alarm_config_advance(void){
 if(++alarm_config_generation==0)alarm_config_generation=1;
 (void)alarm_config_publish();
}
static int alarm_action_token(const char*s){
 size_t n=strlen(s);if(!n||n>=40)return 0;
 for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i])&&s[i]!='_')return 0;
 return 1;
}
static int alarm_action_claim(char*body,size_t cap){
 char src[PATH_MAX],claimed[PATH_MAX];struct stat st;
 if(!path(src,sizeof src,run_dir,"alarm-settings-action")||
    !path(claimed,sizeof claimed,run_dir,"alarm-settings-reading"))return 0;
 if(lstat(src,&st))return errno==ENOENT?0:-1;
 if(lstat(claimed,&st)==0||errno!=ENOENT||rename(src,claimed))return -1;
 int fd=open(claimed,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
 if(fd<0){unlink(claimed);return -1;}
 int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
  (st.st_mode&07777)==0600&&st.st_size>0&&(uintmax_t)st.st_size<cap;
 size_t used=0;
 while(ok&&used<(size_t)st.st_size){ssize_t n=read(fd,body+used,(size_t)st.st_size-used);
  if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}used+=(size_t)n;}
 char extra;ssize_t n=-1;if(ok){do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);ok=n==0;}
 close(fd);unlink(claimed);if(!ok)return -1;body[used]=0;
 return memchr(body,0,used)?-1:1;
}
static void alarm_config_response(const char*id,const char*result){
 char body[112];if(alarm_action_token(id)){
  snprintf(body,sizeof body,"PD10ALARM 1 %s %s\n",id,result);
  (void)atomic(run_dir,"alarm-settings-response.txt",body);
 }
}
static int sock_timeout(int fd,int sec){struct timeval t={sec,0};return setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t)||setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t);}
static int connect_host(const char*host,const char*port){struct addrinfo h={.ai_family=AF_INET,.ai_socktype=SOCK_STREAM},*r=NULL;if(getaddrinfo(host,port,&h,&r))return -1;int fd=-1;for(struct addrinfo*a=r;a;a=a->ai_next){fd=socket(a->ai_family,a->ai_socktype|SOCK_CLOEXEC,a->ai_protocol);if(fd<0)continue;int flags=fcntl(fd,F_GETFL);fcntl(fd,F_SETFL,flags|O_NONBLOCK);int x=connect(fd,a->ai_addr,a->ai_addrlen);if(x&&errno==EINPROGRESS){struct pollfd p={fd,POLLOUT,0};int error=1;socklen_t z=sizeof error;if(poll(&p,1,4000)>0&&!getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&z)&&!error)x=0;}if(!x){fcntl(fd,F_SETFL,flags);sock_timeout(fd,5);break;}close(fd);fd=-1;}freeaddrinfo(r);return fd;}
static int tls_all(TLS*t,const void*v,size_t n,int wr){size_t off=0;while(off<n){int r=wr?tls_write(t,(const char*)v+off,n-off):tls_read(t,(char*)v+off,n-off);if(r<=0)return -1;off+=(size_t)r;}return 0;}
static size_t var_put(unsigned char*p,uint32_t v){size_t n=0;while(v>=128){p[n++]=(unsigned char)(v|128);v>>=7;}p[n++]=(unsigned char)v;return n;}
static int var_get(const unsigned char*p,size_t n,size_t*at,uint32_t*v){*v=0;for(unsigned i=0;i<5;i++){if(*at>=n)return 0;unsigned b=p[(*at)++];if(i==4&&(b&0xf0))return 0;*v|=(uint32_t)(b&127)<<(7*i);if(!(b&128))return 1;}return 0;}
static size_t field(unsigned char*p,unsigned tag,const char*s){size_t l=strlen(s);p[0]=(unsigned char)(tag*8+2);size_t n=1+var_put(p+1,(uint32_t)l);memcpy(p+n,s,l);return n+l;}
static const char*nsconn="urn:x-cast:com.google.cast.tp.connection",*nsheart="urn:x-cast:com.google.cast.tp.heartbeat",*nsrecv="urn:x-cast:com.google.cast.receiver",*nsmedia="urn:x-cast:com.google.cast.media";
static int cast_send(TLS*t,const char*dest,const char*ns,const char*j){unsigned char b[5120];if(strlen(j)>4500||strlen(dest)>128||strlen(ns)>128)return -1;size_t n=4;b[n++]=8;b[n++]=0;n+=field(b+n,2,"sender-0");n+=field(b+n,3,dest);n+=field(b+n,4,ns);b[n++]=40;b[n++]=0;n+=field(b+n,6,j);uint32_t z=htonl((uint32_t)(n-4));memcpy(b,&z,4);return tls_all(t,b,n,1);}
static int cast_recv(TLS*t,char*j,size_t cap,char*ns,size_t nslen){unsigned char b[MAXMSG];uint32_t z=0;if(tls_all(t,&z,4,0))return -1;size_t n=ntohl(z),a=0;if(!n||n>sizeof b||tls_all(t,b,n,0))return -1;j[0]=ns[0]=0;while(a<n){uint32_t k,v;if(!var_get(b,n,&a,&k))return -1;if((k&7)==0){if(!var_get(b,n,&a,&v))return -1;continue;}if((k&7)!=2||!var_get(b,n,&a,&v)||v>n-a)return -1;if((k>>3)==6||(k>>3)==4){char*d=(k>>3)==6?j:ns;size_t c=(k>>3)==6?cap:nslen;if(v>=c||memchr(b+a,0,v))return -1;memcpy(d,b+a,v);d[v]=0;}a+=v;}return *j&&*ns?0:-1;}
/* Bounded JSON scanner: skip complete strings, then accept exact field names. */
static const char*json_key(const char*j,const char*k){size_t len=strlen(k);while(*j){if(*j++!='"')continue;const char*s=j;while(*j&&*j!='"'){if(*j=='\\'&&j[1])j++;j++;}if(!*j)return NULL;const char*e=j++;while(isspace((unsigned char)*j))j++;if(*j==':'&&(size_t)(e-s)==len&&!memcmp(s,k,len)){j++;while(isspace((unsigned char)*j))j++;return j;}}return NULL;}
static int json_str(const char*j,const char*k,char*out,size_t n){const char*p=json_key(j,k);if(!p||*p++!='"')return 0;size_t a=0;while(*p&&*p!='"'){if(*p=='\\'||a+1>=n||(unsigned char)*p<32)return 0;out[a++]=*p++;}if(*p!='"')return 0;out[a]=0;return 1;}
static int json_int(const char*j,const char*k,int*out){const char*p=json_key(j,k);if(!p||!isdigit((unsigned char)*p))return 0;char*end;long v=strtol(p,&end,10);if(v>INT_MAX||(*end&&*end!=','&&*end!='}'&&*end!=']'&&!isspace((unsigned char)*end)))return 0;*out=(int)v;return 1;}
static int id_ok(const char*s){if(!*s||strlen(s)>80)return 0;for(;*s;s++)if(!isalnum((unsigned char)*s)&&!strchr("-_.:",*s))return 0;return 1;}
static char cast_last_err[128]="";
static int cast_wait(TLS*t,int req,const char*want,char*out,size_t cap){char ns[128],type[80];for(int i=0;i<24;i++){int id;if(cast_recv(t,out,cap,ns,sizeof ns)){snprintf(cast_last_err,sizeof cast_last_err,"timeout %.64s",want);return -1;}if(!json_str(out,"type",type,sizeof type))continue;if(!strcmp(ns,nsheart)&&!strcmp(type,"PING")){if(cast_send(t,"receiver-0",nsheart,"{\"type\":\"PONG\"}"))return -1;continue;}if(!json_int(out,"requestId",&id)||id!=req)continue;if(!strcmp(type,want)&&!strcmp(ns,!strcmp(want,"RECEIVER_STATUS")?nsrecv:nsmedia))return 0;char rsn[64]="";(void)json_str(out,"reason",rsn,sizeof rsn);snprintf(cast_last_err,sizeof cast_last_err,"%.48s%s%.64s",type,rsn[0]?"/":"",rsn);return -1;}snprintf(cast_last_err,sizeof cast_last_err,"no %.64s reply",want);return -1;}
static int cast_volume(TLS*t,int req,int v,char*reply){char b[160];if(v<0)v=0;if(v>100)v=100;if(v==100)snprintf(b,sizeof b,"{\"type\":\"SET_VOLUME\",\"requestId\":%d,\"volume\":{\"level\":1.0}}",req);else snprintf(b,sizeof b,"{\"type\":\"SET_VOLUME\",\"requestId\":%d,\"volume\":{\"level\":0.%02d}}",req,v);return cast_send(t,"receiver-0",nsrecv,b)||cast_wait(t,req,"RECEIVER_STATUS",reply,MAXMSG);}
static const char *cast_content_type(const char *media,int live){
 if(live)return radio_content_type(media);
 if(media&&(strstr(media,".m3u8")||strstr(media,"hls_playlist")))return "application/x-mpegURL";
 if(media&&(strstr(media,"mime=audio%2Fmp4")||strstr(media,"mime=audio/mp4")))return "audio/mp4";
 if(media&&(strstr(media,"mime=audio%2Fwebm")||strstr(media,"mime=audio/webm")))return "audio/webm";
 if(media&&(strstr(media,"googlevideo.com")||strstr(media,".mp4")||strstr(media,"mime=video")))return "video/mp4";
 return "audio/mpeg";
}
static int cast_cmd_meta(const char*action,const char*media,int volume,int ramp,int live,const char*title,const char*subtitle,const char*image_url){cast_last_err[0]=0;if(!local_ip(cfg.cast)||!cfg.cast[0]){snprintf(cast_last_err,sizeof cast_last_err,"brak IP Cast");return -1;}int fd=connect_host(cfg.cast,"8009");if(fd<0){snprintf(cast_last_err,sizeof cast_last_err,"TCP 8009 fail");return -1;}sock_timeout(fd,12);TLS t;if(tls_start(&t,fd,cfg.cast,0)){snprintf(cast_last_err,sizeof cast_last_err,"TLS fail");close(fd);return -1;}char *r=malloc(MAXMSG);char transport[96],app[96],b[4608];int rc=-1,req=1;if(!r)goto done;
 if(cast_send(&t,"receiver-0",nsconn,"{\"type\":\"CONNECT\"}")||cast_send(&t,"receiver-0",nsrecv,"{\"type\":\"GET_STATUS\",\"requestId\":1}")||cast_wait(&t,1,"RECEIVER_STATUS",r,MAXMSG)){if(!cast_last_err[0])snprintf(cast_last_err,sizeof cast_last_err,"GET_STATUS fail");goto done;}
 if(!strcmp(action,"volume")){rc=cast_volume(&t,++req,volume,r);goto done;}
 int playing=!strcmp(action,"load");if(!json_str(r,"appId",app,sizeof app)||strcmp(app,"CC1AD845")){if(!playing){snprintf(cast_last_err,sizeof cast_last_err,"brak aktywnego Cast");goto done;}snprintf(b,sizeof b,"{\"type\":\"LAUNCH\",\"appId\":\"CC1AD845\",\"requestId\":%d}",++req);if(cast_send(&t,"receiver-0",nsrecv,b)||cast_wait(&t,req,"RECEIVER_STATUS",r,MAXMSG)){if(!cast_last_err[0])snprintf(cast_last_err,sizeof cast_last_err,"LAUNCH fail");goto done;}}
 if(!json_str(r,"appId",app,sizeof app)||strcmp(app,"CC1AD845")||!json_str(r,"transportId",transport,sizeof transport)||!id_ok(transport)||cast_send(&t,transport,nsconn,"{\"type\":\"CONNECT\"}")){snprintf(cast_last_err,sizeof cast_last_err,"transport connect fail");goto done;}
 if(playing){if(!url_ok(media)||strlen(media)>2500){snprintf(cast_last_err,sizeof cast_last_err,"URL invalid/len=%zu",strlen(media));goto done;}int start=ramp&&volume>10?10:volume;if(cast_volume(&t,++req,start,r)){if(!cast_last_err[0])snprintf(cast_last_err,sizeof cast_last_err,"volume fail");goto done;}
  char emedia[2800],etitle[256],esub[256],eimg[600],meta[1400]="";
  radio_json_escape(emedia,sizeof emedia,media);
  const char *ctype=cast_content_type(media,live);
  if(title&&*title){
   radio_json_escape(etitle,sizeof etitle,title);
   radio_json_escape(esub,sizeof esub,subtitle&&*subtitle?subtitle:(live?"PD10 Radio":"PD10 Music"));
   if(image_url&&*image_url&&radio_url_ok(image_url)){
    radio_json_escape(eimg,sizeof eimg,image_url);
    snprintf(meta,sizeof meta,",\"metadata\":{\"metadataType\":0,\"title\":\"%.255s\",\"subtitle\":\"%.255s\",\"images\":[{\"url\":\"%.599s\"}]}",etitle,esub,eimg);
   }else{
    snprintf(meta,sizeof meta,",\"metadata\":{\"metadataType\":0,\"title\":\"%.255s\",\"subtitle\":\"%.255s\"}",etitle,esub);
   }
  }
  snprintf(b,sizeof b,"{\"type\":\"LOAD\",\"requestId\":%d,\"autoplay\":true,\"media\":{\"contentId\":\"%.2799s\",\"contentType\":\"%.48s\",\"streamType\":\"%s\"%.1399s}}",++req,emedia,ctype,live?"LIVE":"BUFFERED",meta);
  if(cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG)){if(!cast_last_err[0])snprintf(cast_last_err,sizeof cast_last_err,"LOAD send/wait fail");goto done;}
  int sid;char state[32];if(!json_int(r,"mediaSessionId",&sid)||!json_str(r,"playerState",state,sizeof state)||(!strcmp(state,"IDLE"))){char ir[48]="";(void)json_str(r,"idleReason",ir,sizeof ir);snprintf(cast_last_err,sizeof cast_last_err,"IDLE%s%.48s",ir[0]?"/":"",ir);goto done;}
  rc=0;if(ramp&&volume>start){for(int i=1;i<=12;i++){sleep(5);if(cast_volume(&t,++req,start+(volume-start)*i/12,r)){rc=-1;break;}}}}
 else {snprintf(b,sizeof b,"{\"type\":\"GET_STATUS\",\"requestId\":%d}",++req);if(cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG))goto done;int sid;if(!json_int(r,"mediaSessionId",&sid))goto done;snprintf(b,sizeof b,"{\"type\":\"%s\",\"requestId\":%d,\"mediaSessionId\":%d}",!strcmp(action,"pause")?"PAUSE":!strcmp(action,"play")?"PLAY":"STOP",++req,sid);rc=cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG);}
 done:free(r);tls_end(&t);close(fd);return rc;}
static int cast_cmd(const char*action,const char*media,int volume,int ramp,int live){return cast_cmd_meta(action,media,volume,ramp,live,live?"PD10 Radio":"PD10 Music","Nano Home",NULL);}
/* DNS-SD discovery: query the standard Cast service; accept only A records
 * referenced by an SRV for that service. Manual IPv4 remains available. */
static unsigned be16(const unsigned char*p){return (unsigned)p[0]*256+p[1];}
static int dns_name(const unsigned char*b,size_t n,size_t*at,char*out,size_t cap){size_t a=*at,used=0,end=0;unsigned steps=0;while(a<n&&steps++<128){unsigned l=b[a++];if(!l){*at=end?end:a;if(used)used--;out[used]=0;return 1;}if((l&192)==192){if(a>=n)return 0;size_t off=((l&63U)<<8)|b[a++];if(off>=n)return 0;if(!end)end=a;a=off;continue;}if(l>63||l>n-a||used+l+1>=cap)return 0;for(unsigned i=0;i<l;i++){unsigned x=b[a++];if(x<32||x>126)return 0;out[used++]=(char)x;}out[used++]='.';}return 0;}
static int ends(const char*a,const char*b){size_t n=strlen(a),m=strlen(b);return n>=m&&!strcasecmp(a+n-m,b);}
struct srv{char name[256],host[256];};struct addr{char name[256],ip[16];};struct txt_fn{char name[256],fn[128];};
static int dns_txt_fn(const unsigned char*p,size_t len,char*out,size_t cap){
 size_t at=0;
 while(at<len){
  unsigned l=p[at++];
  if(l>len-at)break;
  if(l>3&&!memcmp(p+at,"fn=",3)){
   size_t w=0;
   for(unsigned i=3;i<l&&w+1<cap;i++){
    unsigned char c=p[at+i];
    if(c>=32&&c!=127)out[w++]=(char)c;
   }
   out[w]=0;
   return w>0;
  }
  at+=l;
 }
 return 0;
}
static int dns_records(const unsigned char*b,size_t n,struct srv*s,unsigned*ns,struct addr*a,unsigned*na,struct txt_fn*tf,unsigned*ntf){if(n<12||!(b[2]&128))return 0;unsigned q=be16(b+4),count=be16(b+6)+be16(b+8)+be16(b+10);size_t pos=12;char name[256];if(q>16||count>256)return 0;for(unsigned i=0;i<q;i++){if(!dns_name(b,n,&pos,name,sizeof name)||n-pos<4)return 0;pos+=4;}for(unsigned i=0;i<count;i++){if(!dns_name(b,n,&pos,name,sizeof name)||n-pos<10)return 0;unsigned type=be16(b+pos),len=be16(b+pos+8);pos+=10;if(len>n-pos)return 0;if(type==33&&len>6&&be16(b+pos+4)==8009&&ends(name,"._googlecast._tcp.local")&&*ns<24){size_t p=pos+6;char host[256];if(dns_name(b,n,&p,host,sizeof host)&&p<=pos+len){snprintf(s[*ns].name,256,"%s",name);snprintf(s[*ns].host,256,"%s",host);(*ns)++;}}else if(type==16&&len>0&&ends(name,"._googlecast._tcp.local")&&*ntf<24){char fn[128];if(dns_txt_fn(b+pos,len,fn,sizeof fn)){snprintf(tf[*ntf].name,256,"%s",name);snprintf(tf[*ntf].fn,128,"%s",fn);(*ntf)++;}}else if(type==1&&len==4&&*na<48){snprintf(a[*na].name,256,"%s",name);inet_ntop(AF_INET,b+pos,a[*na].ip,16);(*na)++;}pos+=len;}return 1;}
static int discover_to(const char*result_file){int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(fd<0)return -1;struct sockaddr_in me={.sin_family=AF_INET},dst={.sin_family=AF_INET,.sin_port=htons(5353)};inet_pton(AF_INET,myip,&me.sin_addr);inet_pton(AF_INET,"224.0.0.251",&dst.sin_addr);if(bind(fd,(void*)&me,sizeof me)||setsockopt(fd,IPPROTO_IP,IP_MULTICAST_IF,&me.sin_addr,sizeof me.sin_addr)){close(fd);return -1;}unsigned char q[]={0,0,0,0,0,1,0,0,0,0,0,0,11,'_','g','o','o','g','l','e','c','a','s','t',4,'_','t','c','p',5,'l','o','c','a','l',0,0,12,128,1};struct srv s[24];struct addr a[48];struct txt_fn tf[24];unsigned ns=0,na=0,ntf=0;char out[4096]="";if(sendto(fd,q,sizeof q,0,(void*)&dst,sizeof dst)!=(ssize_t)sizeof q){close(fd);return -1;}for(int i=0;i<16;i++){struct pollfd p={fd,POLLIN,0};if(poll(&p,1,200)<=0)continue;unsigned char b[4096];ssize_t n=recv(fd,b,sizeof b,0);if(n>0)dns_records(b,(size_t)n,s,&ns,a,&na,tf,&ntf);}close(fd);size_t used=0;for(unsigned i=0;i<ns;i++)for(unsigned j=0;j<na;j++)if(!strcasecmp(s[i].host,a[j].name)&&local_ip(a[j].ip)){const char*label=s[i].name;for(unsigned k=0;k<ntf;k++)if(!strcasecmp(s[i].name,tf[k].name)&&tf[k].fn[0]){label=tf[k].fn;break;}int len=snprintf(out+used,sizeof out-used,"%s %s\n",a[j].ip,label);if(len<0||(size_t)len>=sizeof out-used)goto finish;used+=(size_t)len;break;}finish:return atomic(run_dir,result_file,out);}
static int discover(void){return discover_to("cast-devices.txt");}
static int ntp_packet(const unsigned char*b,size_t n,const unsigned char nonce[8],time_t*out){if(n<48||(b[0]>>6)==3||(b[0]&7)!=4||((b[0]>>3)&7)<3||b[1]<1||b[1]>15||memcmp(b+24,nonce,8))return 0;uint32_t t;memcpy(&t,b+40,4);uint64_t seconds=ntohl(t);if(seconds<2208988800ULL)seconds+=4294967296ULL;seconds-=2208988800ULL;if(seconds<1577836800ULL||seconds>2145916799ULL)return 0;*out=(time_t)seconds;return 1;}
static int rtc_transfer(void*context,unsigned long request,struct rtc_time*value){return ioctl(*(int*)context,request,value);}
static int ntp_save_rtc(time_t epoch){
 if(test_mode)return 0;
 int fd=open("/dev/rtc0",O_RDWR|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return 0;
 int ok=pd10_rtc_store_utc(epoch,rtc_transfer,&fd)!=PD10_RTC_SYNC_FAILED;
 close(fd);return ok;
}
static int ntp_sync(void){struct addrinfo h={.ai_family=AF_INET,.ai_socktype=SOCK_DGRAM},*a=NULL;int ok=0;if(getaddrinfo("pool.ntp.org","123",&h,&a))return 0;for(struct addrinfo*p=a;p&&!ok;p=p->ai_next){int fd=socket(p->ai_family,p->ai_socktype|SOCK_CLOEXEC,p->ai_protocol);if(fd<0)continue;sock_timeout(fd,3);unsigned char b[48]={0},nonce[8],reply[512];b[0]=0x23;if(random_bytes(nonce,8)){close(fd);break;}memcpy(b+40,nonce,8);if(!connect(fd,p->ai_addr,p->ai_addrlen)&&send(fd,b,sizeof b,0)==sizeof b){ssize_t n=recv(fd,reply,sizeof reply,0);time_t epoch;if(n>0&&ntp_packet(reply,(size_t)n,nonce,&epoch)){struct timespec t={epoch,0};if(!clock_settime(CLOCK_REALTIME,&t)){atomic(run_dir,"rtc.txt",ntp_save_rtc(epoch)?"NTP OK / RTC verified / Europe-Warsaw\n":"NTP OK / RTC not saved / Europe-Warsaw\n");ok=1;}}}close(fd);}freeaddrinfo(a);return ok;}
/* Minimal bounded HTTPS GET for two known public services. Never disables
 * certificate/hostname checks and never logs the secret calendar path. */
static int http_decode(char*b,size_t n,char*out,size_t cap,int*status_code){char*head=strstr(b,"\r\n\r\n");if(!head||strncmp(b,"HTTP/1.",7)||strlen(b)<12||b[8]!=' '||!isdigit((unsigned char)b[9])||!isdigit((unsigned char)b[10])||!isdigit((unsigned char)b[11]))return -1;int code=(b[9]-'0')*100+(b[10]-'0')*10+b[11]-'0';if(status_code)*status_code=code;if(code<200||code>=300)return -1;size_t hdr=(size_t)(head-b)+4,remain=n-hdr;*head=0;char*p=head+4;size_t used=0;char*te=strcasestr(b,"\r\nTransfer-Encoding:");char*cl=strcasestr(b,"\r\nContent-Length:");char*ce=strcasestr(b,"\r\nContent-Encoding:");if(te&&cl)return -1;if(ce){ce+=strlen("\r\nContent-Encoding:");while(*ce==' ')ce++;if(strncasecmp(ce,"identity",8))return -1;}
 if(te){te+=strlen("\r\nTransfer-Encoding:");while(*te==' ')te++;if(strncasecmp(te,"chunked",7))return -1;while(remain){char*e=memmem(p,remain,"\r\n",2);if(!e||e-p>12)return -1;char len[16];memcpy(len,p,(size_t)(e-p));len[e-p]=0;char*end;errno=0;unsigned long k=strtoul(len,&end,16);if(errno||end==len||(*end&&*end!=';'))return -1;size_t skip=(size_t)(e-p)+2;p+=skip;remain-=skip;if(!k){out[used]=0;return (int)used;}if(k>remain||remain-k<2||p[k]!='\r'||p[k+1]!='\n'||k>=cap-used)return -1;memcpy(out+used,p,k);used+=k;p+=k+2;remain-=k+2;}return -1;}
 if(cl){cl+=strlen("\r\nContent-Length:");while(*cl==' ')cl++;char*e;errno=0;unsigned long z=strtoul(cl,&e,10);if(errno||e==cl||z!=remain)return -1;}if(remain>=cap)return -1;memcpy(out,p,remain);out[remain]=0;return (int)remain;}
static int spotify_retry_after=30;
static int https_request(const char*host,const char*method,const char*uri,const char*authorization,const char*content_type,const char*body,char*out,size_t cap,int*status_code){
 if(!uri||*uri!='/'||strlen(uri)>1500||strlen(method)>8||!body||strlen(body)>16384)return -1;
 int fd=connect_host(host,"443");if(fd<0)return -1;TLS t;if(tls_start(&t,fd,host,1)){close(fd);return -1;}
 char req[32768];size_t bodylen=strlen(body);int n=snprintf(req,sizeof req,"%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: NanoHome-PD10/%s\r\nAccept: application/json\r\nAccept-Encoding: identity\r\n%s%s%sContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",method,uri,host,runtime_version,authorization&&*authorization?"Authorization: Bearer ":"",authorization&&*authorization?authorization:"",authorization&&*authorization?"\r\n":"",content_type,bodylen,body);
 int ret=-1;size_t max=cap+65536,used=0;char*b=malloc(max+1);if(!b||n<0||(size_t)n>=sizeof req||tls_all(&t,req,(size_t)n,1))goto done;
 while(used<max){int r=tls_read(&t,b+used,max-used);if(r==0)break;if(r<0){if(!used)goto done;b[used]=0;char*h=strstr(b,"\r\n\r\n");if(!h)goto done;char c=*h;*h=0;int framed=strcasestr(b,"\r\nContent-Length:")||strcasestr(b,"\r\nTransfer-Encoding:");*h=c;if(!framed)goto done;break;}used+=(size_t)r;}
 if(used==max)goto done;b[used]=0;
 if(!strcmp(host,"api.spotify.com")){
  char *end=strstr(b,"\r\n\r\n"),*retry=strcasestr(b,"\r\nRetry-After:");
  if(end&&retry&&retry<end){retry+=strlen("\r\nRetry-After:");while(*retry==' '||*retry=='\t')retry++;
   char *tail;errno=0;long delay=strtol(retry,&tail,10);while(*tail==' '||*tail=='\t')tail++;
   if(!errno&&tail>retry&&tail<=end&&!strncmp(tail,"\r\n",2)&&delay>=0)spotify_retry_after=delay>86400?86400:(int)delay;
  }
 }
 ret=http_decode(b,used,out,cap,status_code);
 done:memset(req,0,sizeof req);if(b){memset(b,0,max+1);free(b);}tls_end(&t);close(fd);return ret;
}
static int https_get(const char*host,const char*uri,char*out,size_t cap){int code=0;int n=https_request(host,"GET",uri,NULL,"application/json","",out,cap,&code);return n>=0&&code==200?n:-1;}
struct spotify_tokens{char access[2048],refresh[2048],client[129];time_t expires;};
static char spotify_state[64],spotify_verifier[64],spotify_auth_url[2048];static time_t spotify_pending_until;
static const char spotify_scopes[]="user-library-read playlist-read-private playlist-read-collaborative user-read-playback-state user-modify-playback-state";
static int spotify_token_ok(const char*s,size_t n){size_t z=strlen(s);if(!z||z>=n)return 0;for(;*s;s++)if((unsigned char)*s<33||(unsigned char)*s>126)return 0;return 1;}
static int spotify_token_load(struct spotify_tokens*t){
 char b[8192];int fd=open(spotify_token_file,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return 0;struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||st.st_size<=0||(uintmax_t)st.st_size>=sizeof b||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid())){close(fd);return 0;}
 FILE*f=fdopen(fd,"r");if(!f){close(fd);return 0;}memset(t,0,sizeof *t);int got=0;char linebuf[4096];
 while(fgets(linebuf,sizeof linebuf,f)){linebuf[strcspn(linebuf,"\r\n")]=0;char*eq=strchr(linebuf,'=');if(!eq){got=0;break;}*eq++=0;
  if(!strcmp(linebuf,"access")){if(!spotify_token_ok(eq,sizeof t->access)){got=0;break;}snprintf(t->access,sizeof t->access,"%s",eq);got|=1;}
  else if(!strcmp(linebuf,"refresh")){if(!spotify_token_ok(eq,sizeof t->refresh)){got=0;break;}snprintf(t->refresh,sizeof t->refresh,"%s",eq);got|=2;}
  else if(!strcmp(linebuf,"client")){if(!spotify_id_ok(eq,128)){got=0;break;}snprintf(t->client,sizeof t->client,"%s",eq);got|=4;}
  else if(!strcmp(linebuf,"expires")){int v;if(!number(eq,1,INT_MAX,&v)){got=0;break;}t->expires=(time_t)v;got|=8;}
  else {got=0;break;}
 }
 int valid=!ferror(f)&&got==15&&t->client[0]&&t->access[0]&&t->refresh[0];fclose(f);memset(linebuf,0,sizeof linebuf);if(!valid)memset(t,0,sizeof *t);return valid;
}
static int spotify_token_save(const struct spotify_tokens*t){
 if(!test_mode&&geteuid()!=0)return -1;char b[6144],parent[PATH_MAX];int n=snprintf(b,sizeof b,"access=%s\nrefresh=%s\nclient=%s\nexpires=%lld\n",t->access,t->refresh,t->client,(long long)t->expires);
 if(n<0||(size_t)n>=sizeof b||!spotify_token_ok(t->access,sizeof t->access)||!spotify_token_ok(t->refresh,sizeof t->refresh)||!spotify_id_ok(t->client,128)){memset(b,0,sizeof b);return -1;}
 snprintf(parent,sizeof parent,"%s",spotify_token_file);char*q=strrchr(parent,'/');if(!q){memset(b,0,sizeof b);return -1;}*q=0;int rc=settings_atomic(parent,strrchr(spotify_token_file,'/')+1,b);memset(b,0,sizeof b);if(rc)return -1;
 struct stat st;if(lstat(spotify_token_file,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid()))return -1;return 0;
}
static int spotify_token_remove(void){char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",spotify_token_file);char*q=strrchr(parent,'/');if(!q)return -1;*q=0;if(unlink(spotify_token_file)){if(errno==ENOENT)return 0;return -1;}int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -1;int rc=fsync(fd);close(fd);return rc?-1:0;}
static void spotify_b64url(char*out,const unsigned char*p,size_t n){static const char d[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";size_t i=0,o=0;while(i+3<=n){uint32_t x=(uint32_t)p[i]<<16|(uint32_t)p[i+1]<<8|p[i+2];out[o++]=d[x>>18];out[o++]=d[(x>>12)&63];out[o++]=d[(x>>6)&63];out[o++]=d[x&63];i+=3;}if(n-i==1){uint32_t x=(uint32_t)p[i]<<16;out[o++]=d[x>>18];out[o++]=d[(x>>12)&63];}else if(n-i==2){uint32_t x=(uint32_t)p[i]<<16|(uint32_t)p[i+1]<<8;out[o++]=d[x>>18];out[o++]=d[(x>>12)&63];out[o++]=d[(x>>6)&63];}out[o]=0;}
static int spotify_sha256(const unsigned char*in,size_t n,unsigned char out[32]){
#ifdef NANO_MBEDTLS
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
 return mbedtls_sha256(in,n,out,0);
#else
 return mbedtls_sha256_ret(in,n,out,0);
#endif
#else
 return SHA256(in,n,out)?0:-1;
#endif
}
static int spotify_encode(char*out,size_t cap,const char*s){static const char h[]="0123456789ABCDEF";size_t n=0;for(;*s;s++){unsigned char c=(unsigned char)*s;if(isalnum(c)||strchr("-_.~",c)){if(n+1>=cap)return 0;out[n++]=(char)c;}else{if(n+3>=cap)return 0;out[n++]='%';out[n++]=h[c>>4];out[n++]=h[c&15];}}out[n]=0;return 1;}
static time_t mono_time(void);
static int spotify_begin(void){
 spotify_state[0]=spotify_verifier[0]=spotify_auth_url[0]=0;spotify_pending_until=0;if(!cfg.spotify_client[0]||!spotify_redirect_ok(cfg.spotify_redirect))return -1;unsigned char random[32],digest[32];char client[400],redirect[600],scope[400],state[64],verifier[64],challenge[64],url[2048];
 if(random_bytes(random,sizeof random))return -1;spotify_b64url(state,random,sizeof random);if(random_bytes(random,sizeof random))return -1;spotify_b64url(verifier,random,sizeof random);if(spotify_sha256((const unsigned char*)verifier,strlen(verifier),digest))return -1;spotify_b64url(challenge,digest,sizeof digest);
 if(!spotify_encode(client,sizeof client,cfg.spotify_client)||!spotify_encode(redirect,sizeof redirect,cfg.spotify_redirect)||!spotify_encode(scope,sizeof scope,spotify_scopes))return -1;
 int n=snprintf(url,sizeof url,"https://accounts.spotify.com/authorize?response_type=code&client_id=%s&redirect_uri=%s&scope=%s&state=%s&code_challenge_method=S256&code_challenge=%s",client,redirect,scope,state,challenge);if(n<0||(size_t)n>=sizeof url)return -1;
 snprintf(spotify_state,sizeof spotify_state,"%s",state);snprintf(spotify_verifier,sizeof spotify_verifier,"%s",verifier);spotify_pending_until=mono_time()+600;snprintf(spotify_auth_url,sizeof spotify_auth_url,"%s",url);memset(random,0,sizeof random);memset(digest,0,sizeof digest);memset(verifier,0,sizeof verifier);memset(url,0,sizeof url);return 0;
}
static int spotify_mock_request(const char*host,const char*method,const char*uri,const char*body,char*out,size_t cap,int*code){
 /* Record only the method and query-free route, never credentials. The
  * host fixture must fail if its request journal cannot be written. */
 char route[256],seen[320],file[PATH_MAX];
 size_t route_len=strcspn(uri,"?");
 if(route_len>=sizeof route)return -1;
 memcpy(route,uri,route_len);route[route_len]=0;
 int len=snprintf(seen,sizeof seen,"%s %s\n",method,route);
 if(len<0||(size_t)len>=sizeof seen||!path(file,sizeof file,run_dir,"spotify-mock-requests.txt"))return -1;
 int fd=open(file,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC,0600);
 if(fd<0)return -1;
 ssize_t written;
 do {written=write(fd,seen,(size_t)len);} while(written<0&&errno==EINTR);
 int closed=close(fd);
 /* One complete O_APPEND record or an explicit failure; no silent truncation. */
 if(written!=(ssize_t)len||closed)return -1;
 if(atomic(run_dir,"spotify-mock-last.txt",seen))return -1;
 if(!strcmp(host,"accounts.spotify.com")){char status[16];int http;if(line(run_dir,"spotify-mock-token-status",status,sizeof status)&&number(status,400,599,&http)){*code=http;return -1;}int n=read_bounded(run_dir,"spotify-token-response.json",out,cap);if(n<0)return -1;*code=200;return n;}
 /* Host-only fixtures record API arguments, never OAuth token request bodies. */
 char detail[8192];int detail_n=snprintf(detail,sizeof detail,"%s\n%s\n%s\n",method,uri,body);
 if(detail_n<0||(size_t)detail_n>=sizeof detail||atomic(run_dir,"spotify-mock-api-detail.txt",detail))return -1;
 if(strcmp(method,"GET")&&atomic(run_dir,"spotify-mock-command-detail.txt",detail))return -1;
 char once[16];int once_code;if(line(run_dir,"spotify-api-once-status",once,sizeof once)&&number(once,400,599,&once_code)){
  char once_path[PATH_MAX];if(!path(once_path,sizeof once_path,run_dir,"spotify-api-once-status")||unlink(once_path))return -1;
  *code=once_code;out[0]=0;return -1;
 }
 char status_text[16];int mock_status;if(line(run_dir,"spotify-api-status",status_text,sizeof status_text)&&number(status_text,400,599,&mock_status)){*code=mock_status;snprintf(out,cap,"{\"error\":{\"status\":%d}}",mock_status);return (int)strlen(out);}
 int fixture=read_bounded(run_dir,"spotify-api-response.json",out,cap);if(fixture>=0){*code=200;return fixture;}
 if(!strcmp(method,"GET")&&(!strcmp(route,"/v1/me/player/devices"))){int size=read_bounded(run_dir,"spotify-fixture-devices.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"devices\":[{\"id\":\"device-1\",\"name\":\"Mock speaker\",\"type\":\"Speaker\",\"is_active\":true,\"is_restricted\":false,\"volume_percent\":37,\"supports_volume\":true}]}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strcmp(route,"/v1/me/player"))){int size=read_bounded(run_dir,"spotify-fixture-state.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"is_playing\":true,\"device\":{\"id\":\"device-1\",\"name\":\"Mock speaker\",\"volume_percent\":37,\"supports_volume\":true},\"context\":{\"type\":\"playlist\"},\"item\":{\"name\":\"Mock track\",\"uri\":\"spotify:track:track-1\",\"type\":\"track\",\"artists\":[{\"name\":\"Mock artist\"}]}}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strcmp(route,"/v1/me/playlists"))){int size=read_bounded(run_dir,"spotify-fixture-playlists.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"items\":[{\"id\":\"item-1\",\"name\":\"Mock playlist\",\"uri\":\"spotify:playlist:item-1\",\"type\":\"playlist\"}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strcmp(route,"/v1/me/tracks"))){int size=read_bounded(run_dir,"spotify-fixture-saved.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"items\":[{\"track\":{\"name\":\"Mock track\",\"uri\":\"spotify:track:track-1\",\"type\":\"track\",\"artists\":[{\"name\":\"Mock artist\"}]}}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strncmp(route,"/v1/playlists/",14)&&ends(route,"/items"))){int size=read_bounded(run_dir,"spotify-fixture-items.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"items\":[{\"item\":{\"album\":{\"name\":\"Mock album\",\"uri\":\"spotify:album:album-1\"},\"name\":\"Mock track\",\"uri\":\"spotify:track:track-1\",\"type\":\"track\",\"artists\":[{\"name\":\"Mock artist\",\"uri\":\"spotify:artist:artist-1\"}]}}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strncmp(route,"/v1/albums/",11)&&ends(route,"/tracks"))){int size=read_bounded(run_dir,"spotify-fixture-album.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"items\":[{\"album\":{\"name\":\"Mock album\",\"uri\":\"spotify:album:album-1\"},\"name\":\"Mock track\",\"uri\":\"spotify:track:track-1\",\"type\":\"track\",\"artists\":[{\"name\":\"Mock artist\",\"uri\":\"spotify:artist:artist-1\"}]}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strncmp(route,"/v1/artists/",12)&&ends(route,"/albums"))){int size=read_bounded(run_dir,"spotify-fixture-artist.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"items\":[{\"name\":\"Mock album\",\"uri\":\"spotify:album:album-1\",\"type\":\"album\",\"artists\":[{\"name\":\"Mock artist\"}]}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}");*code=200;return (int)strlen(out);}
 if(!strcmp(method,"GET")&&(!strcmp(route,"/v1/search"))){int size=read_bounded(run_dir,"spotify-fixture-search.json",out,cap);if(size>=0){*code=200;return size;}snprintf(out,cap,"{\"tracks\":{\"items\":[{\"name\":\"Mock track\",\"uri\":\"spotify:track:track-1\",\"type\":\"track\",\"artists\":[{\"name\":\"Mock artist\"}]}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null},\"playlists\":{\"items\":[{\"id\":\"item-1\",\"name\":\"Mock playlist\",\"uri\":\"spotify:playlist:item-1\",\"type\":\"playlist\"}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null},\"albums\":{\"items\":[{\"name\":\"Mock album\",\"uri\":\"spotify:album:album-1\",\"type\":\"album\",\"artists\":[{\"name\":\"Mock artist\"}]}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null},\"artists\":{\"items\":[{\"name\":\"Mock artist\",\"uri\":\"spotify:artist:artist-1\",\"type\":\"artist\"}],\"offset\":0,\"limit\":10,\"total\":1,\"next\":null}}");*code=200;return (int)strlen(out);}
 *code=204;out[0]=0;return 0;
}
static int spotify_request(const char*host,const char*method,const char*uri,const char*auth,const char*type,const char*body,char*out,size_t cap,int*code){
 spotify_retry_after=test_mode?0:30;
 if(test_mode){char retry[16];int seconds;if(line(run_dir,"spotify-mock-retry-after",retry,sizeof retry)&&number(retry,0,86400,&seconds))spotify_retry_after=seconds;char delay[16];if(line(run_dir,"spotify-mock-delay",delay,sizeof delay)&&number(delay,1,10,&seconds))sleep((unsigned)seconds);return spotify_mock_request(host,method,uri,body,out,cap,code);}
 return https_request(host,method,uri,auth,type,body,out,cap,code);
}
static void spotify_message(const char*s){(void)atomic(run_dir,"spotify-status.txt",s);}
/* Only controlled messages, never callback URLs, token strings or response bodies. */
static void spotify_auth_result(const char*s){spotify_message(s);(void)atomic(run_dir,"spotify-auth.log",s);}
static int spotify_token_response(const char*body,struct spotify_tokens*old,int is_refresh){
 char out[8192]={0},access[2048]={0},refresh[2048]={0},msg[160];int code=0,n=spotify_request("accounts.spotify.com","POST","/api/token",NULL,"application/x-www-form-urlencoded",body,out,sizeof out,&code),expires=0,rc=-1;
 const char*error="Spotify token response invalid or incomplete.";
 /* http_decode returns -1 for non-2xx but sets code. Check code first. */
 if(code&&code!=200){snprintf(msg,sizeof msg,"Spotify token endpoint HTTP %d. Generate a new authorization link.",code);error=msg;goto done;}
 if(n<0){error="Spotify token transport failed: check DNS, TLS, clock and network.";goto done;}
 if(code!=200||!json_str(out,"access_token",access,sizeof access)||!spotify_token_ok(access,sizeof access)||!json_int(out,"expires_in",&expires)||expires<60||expires>86400)goto done;
 if(json_str(out,"refresh_token",refresh,sizeof refresh)){if(!spotify_token_ok(refresh,sizeof refresh))goto done;}else if(is_refresh&&old&&old->refresh[0])snprintf(refresh,sizeof refresh,"%s",old->refresh);else goto done;
 struct spotify_tokens t={0};snprintf(t.access,sizeof t.access,"%s",access);snprintf(t.refresh,sizeof t.refresh,"%s",refresh);snprintf(t.client,sizeof t.client,"%s",cfg.spotify_client);time_t now=time(NULL);if(now<1||now>INT_MAX-expires){error="Spotify token clock invalid; synchronize RTC/NTP.";memset(&t,0,sizeof t);goto done;}t.expires=now+expires;
 if(spotify_token_save(&t)){error="Spotify token storage failed: check writable persistent /etc and permissions.";memset(&t,0,sizeof t);goto done;}*old=t;memset(&t,0,sizeof t);rc=0;
 done:if(rc)spotify_auth_result(error);else if(!is_refresh)spotify_auth_result("Spotify authorization completed. Token saved. Refresh the panel and list devices.");memset(out,0,sizeof out);memset(access,0,sizeof access);memset(refresh,0,sizeof refresh);return rc;
}
static int spotify_exchange_callback(const char*callback){
 char input[2048]={0},expected[64]={0},verifier[64]={0},ec[6144]={0},er[600]={0},ev[128]={0},body[8192]={0},*query,*save,*code=NULL,*state=NULL;int denied=0,rc=-1,exchanged=0;
 const char*error="Spotify callback rejected: malformed URL or redirect mismatch.";
 snprintf(expected,sizeof expected,"%s",spotify_state);snprintf(verifier,sizeof verifier,"%s",spotify_verifier);spotify_state[0]=spotify_verifier[0]=spotify_auth_url[0]=0;time_t until=spotify_pending_until;spotify_pending_until=0;
 if(!callback||strlen(callback)>=sizeof input)goto done;snprintf(input,sizeof input,"%s",callback);if(strncmp(input,cfg.spotify_redirect,strlen(cfg.spotify_redirect)))goto done;query=input+strlen(cfg.spotify_redirect);if(*query!='?')goto done;query++;
 if(strchr(query,'#'))goto done;
 for(char*t=strtok_r(query,"&",&save);t;t=strtok_r(NULL,"&",&save)){char*eq=strchr(t,'=');if(!eq)goto done;*eq++=0;if(!url_decode(t)||!url_decode(eq))goto done;if(!strcmp(t,"code")){if(code)goto done;code=eq;}else if(!strcmp(t,"state")){if(state)goto done;state=eq;}else if(!strcmp(t,"error")){if(denied)goto done;denied=1;} /* Ignore unrelated extensions. */}
 if(!until||mono_time()>until||!verifier[0]){error="Spotify callback rejected: authorization session missing or expired; create a new link.";goto done;}
 if(!state||!equal(state,expected)){error="Spotify callback rejected: state mismatch; use the latest authorization link.";goto done;}
 if(denied){error="Spotify callback rejected: authorization denied or cancelled.";goto done;}
 error="Spotify callback rejected: code missing or too long.";
 if(!code||!*code||!spotify_encode(ec,sizeof ec,code)||!spotify_encode(er,sizeof er,cfg.spotify_redirect)||!spotify_encode(ev,sizeof ev,verifier))goto done;
 int n=snprintf(body,sizeof body,"grant_type=authorization_code&code=%s&redirect_uri=%s&client_id=%s&code_verifier=%s",ec,er,cfg.spotify_client,ev);if(n<0||(size_t)n>=sizeof body)goto done;
 struct spotify_tokens t={0};exchanged=1;rc=spotify_token_response(body,&t,0);memset(&t,0,sizeof t);
 done:if(!exchanged)spotify_auth_result(error);memset(input,0,sizeof input);memset(expected,0,sizeof expected);memset(verifier,0,sizeof verifier);memset(ec,0,sizeof ec);memset(er,0,sizeof er);memset(ev,0,sizeof ev);memset(body,0,sizeof body);return rc;
}
static int spotify_refresh(struct spotify_tokens*t){
 char er[6200]={0},ec[400]={0},body[8192]={0};if(!spotify_encode(er,sizeof er,t->refresh)||!spotify_encode(ec,sizeof ec,cfg.spotify_client)){memset(er,0,sizeof er);memset(ec,0,sizeof ec);memset(body,0,sizeof body);return -1;}int n=snprintf(body,sizeof body,"grant_type=refresh_token&refresh_token=%s&client_id=%s",er,ec);int rc=n<0||(size_t)n>=sizeof body?-1:spotify_token_response(body,t,1);memset(er,0,sizeof er);memset(ec,0,sizeof ec);memset(body,0,sizeof body);return rc;
}
static int spotify_get_token(struct spotify_tokens*t){
 if(!spotify_token_load(t)||strcmp(t->client,cfg.spotify_client)||!cfg.spotify_client[0]){memset(t,0,sizeof *t);return -1;}
 if(t->expires<=time(NULL)+60&&spotify_refresh(t)){memset(t,0,sizeof *t);return -2;}return 0;
}
static int spotify_api(const char*method,const char*uri,const char*body,char*out,size_t cap,int*code){
 struct spotify_tokens t;int token_rc=spotify_get_token(&t);if(token_rc){if(token_rc==-1)spotify_message("Spotify authorization required; authorize or reconnect.");return -1;}char auth[2100];snprintf(auth,sizeof auth,"%s",t.access);
 int n=spotify_request("api.spotify.com",method,uri,auth,"application/json",body,out,cap,code);if(*code==401&&spotify_refresh(&t)==0){snprintf(auth,sizeof auth,"%s",t.access);n=spotify_request("api.spotify.com",method,uri,auth,"application/json",body,out,cap,code);}
 memset(auth,0,sizeof auth);memset(t.access,0,sizeof t.access);memset(t.refresh,0,sizeof t.refresh);if(n<0||*code<200||*code>=300){if(*code==429&&spotify_retry_after>0){char retry[48];snprintf(retry,sizeof retry,"%lld\n",(long long)mono_time()+spotify_retry_after);(void)atomic(run_dir,"spotify-retry-after.txt",retry);}if(*code==429)spotify_message("Spotify rate limit reached; wait before retrying.");else if(*code==401)spotify_message("Spotify authorization expired or revoked; reconnect.");else if(*code==403)spotify_message("Spotify access denied (403): check Premium, app access and granted permissions.");else if(*code==404)spotify_message("Spotify item or active playback device unavailable (404); refresh the device/list selection.");else{char smsg[160];if(*code>0)snprintf(smsg,sizeof smsg,"Spotify request failed (HTTP %d): retry after checking account/device.",*code);else snprintf(smsg,sizeof smsg,"Spotify request failed (TLS=%d/net): check Wi-Fi, clock and TLS.",tls_last_err);spotify_message(smsg);}return -1;}return n;
}
static int json_text(const char*j,const char*k,char*out,size_t cap){
 const char*p=json_key(j,k);if(!p||*p++!='"')return 0;size_t n=0;while(*p&&*p!='"'){unsigned char c=(unsigned char)*p++;if(c=='\\'){c=(unsigned char)*p++;if(!c)return 0;if(c=='u'){for(int i=0;i<4;i++){if(!isxdigit((unsigned char)p[i]))return 0;}p+=4;c='?';}else if(c=='n'||c=='r'||c=='t')c=' ';else if(c!='"'&&c!='\\'&&c!='/')return 0;}if(c<32||n+1>=cap)return 0;out[n++]=(char)c;}if(*p!='"')return 0;out[n]=0;return 1;
}
static const char*json_array(const char*j,const char*k){const char*p=json_key(j,k);return p&&*p=='['?p+1:NULL;}
static int json_next_object(const char**at,char*out,size_t cap){
 const char*p=*at;while(*p&&isspace((unsigned char)*p))p++;if(*p==']'||!*p)return 0;if(*p!=','){if(*p!='{')return 0;}else{p++;while(isspace((unsigned char)*p))p++;if(*p==']')return 0;if(*p!='{')return 0;}
 const char*start=p;int depth=0,in=0,esc=0;for(;*p;p++){if(in){if(esc)esc=0;else if(*p=='\\')esc=1;else if(*p=='"')in=0;continue;}if(*p=='"'){in=1;continue;}if(*p=='{')depth++;else if(*p=='}'&&!--depth)break;}size_t len=(size_t)(p-start);if(!*p||len+1>=cap)return 0;memcpy(out,start,len+1);out[len+1]=0;*at=p+1;return 1;
}
static int spotify_format_array(const char*p,char*raw,size_t cap,size_t*used,int*count){
 char obj[4096],name[512],resource[256],id[256],kind[128];if(!p)return 0;while(*count<20&&json_next_object(&p,obj,sizeof obj)){if(!json_text(obj,"name",name,sizeof name))continue;resource[0]=id[0]=kind[0]=0;(void)json_text(obj,"uri",resource,sizeof resource);(void)json_text(obj,"id",id,sizeof id);if(!resource[0])snprintf(resource,sizeof resource,"%s",id);(void)json_text(obj,"type",kind,sizeof kind);const char*artists=json_array(obj,"artists");char artist[256]="",artist_obj[512];if(artists&&json_next_object(&artists,artist_obj,sizeof artist_obj))(void)json_text(artist_obj,"name",artist,sizeof artist);int z=snprintf(raw+*used,cap-*used,"%s%s%s%s%s%s%s\n",name,artist[0]?" — ":"",artist,kind[0]?" — ":"",kind,resource[0]?" — ":"",resource);if(z<0||(size_t)z>=cap-*used)break;*used+=(size_t)z;(*count)++;}return *count;
}
static int spotify_save_list(const char*raw,const char*kind,const char*filename){char text[8192];if(!raw[0])snprintf(text,sizeof text,"No %s returned.\n",kind);else snprintf(text,sizeof text,"%s",raw);return atomic(run_dir,filename,text);}
static int spotify_list(const char*uri,const char*array,const char*kind,const char*filename){
 char b[32768],raw[4096]="";int code=0,n=spotify_api("GET",uri,"",b,sizeof b,&code);if(n<0||code!=200)return -1;const char*p=json_array(b,array);if(!p){spotify_message("Spotify returned an unexpected list response.");return -1;}size_t used=0;int count=0;spotify_format_array(p,raw,sizeof raw,&used,&count);int rc=spotify_save_list(raw,kind,filename);if(!rc){char msg[96];snprintf(msg,sizeof msg,"Spotify %s listed.",kind);spotify_message(msg);}return rc;
}
static int spotify_search(void){
 char q[800],uri[1024],b[32768],raw[4096]="";if(!cfg.spotify_query[0]||!spotify_encode(q,sizeof q,cfg.spotify_query))return -1;snprintf(uri,sizeof uri,"/v1/search?type=track%%2Cplaylist&limit=10&q=%s",q);int code=0,n=spotify_api("GET",uri,"",b,sizeof b,&code);if(n<0||code!=200)return -1;
 size_t used=0;int count=0;const char*tracks=json_key(b,"tracks"),*playlists=json_key(b,"playlists");if(tracks)spotify_format_array(json_array(tracks,"items"),raw,sizeof raw,&used,&count);if(playlists)spotify_format_array(json_array(playlists,"items"),raw,sizeof raw,&used,&count);int rc=spotify_save_list(raw,"search results","spotify-search.txt");if(!rc)spotify_message("Spotify search completed.");return rc;
}
static int spotify_playback_state(void){return music_spotify_state();}
static int spotify_action(const char*action){
 char b[32768],uri[1024],body[1024];int code=0,n=0;spotify_message("Spotify request failed; check settings and authorization.");
 if(!strcmp(action,"spotify_auth")){if(spotify_begin()){spotify_message("Set the Spotify Client ID from Dashboard and register the displayed redirect URI in that same app.");return -1;}spotify_message("Authorization URL ready. If Spotify reports redirect_uri: no matching configuration, register the displayed URI under Settings / Redirect URIs for this Client ID. After approval, copy the full loopback URL from the browser even if the page cannot load.");return 0;}
 if(!strcmp(action,"spotify_callback"))return -2;
 if(!strcmp(action,"spotify_disconnect")){spotify_state[0]=spotify_verifier[0]=spotify_auth_url[0]=0;spotify_pending_until=0;if(spotify_token_remove()){spotify_auth_result("Spotify token removal failed: check persistent storage.");return -1;}music_native_clear();spotify_auth_result("Spotify token removed.");return 0;}
 if(!strcmp(action,"spotify_devices"))return spotify_list("/v1/me/player/devices","devices","devices","spotify-devices.txt");
 if(!strcmp(action,"spotify_playlists"))return spotify_list("/v1/me/playlists?limit=20","items","playlists","spotify-playlists.txt");
 if(!strcmp(action,"spotify_saved"))return spotify_list("/v1/me/tracks?limit=20","items","saved tracks","spotify-saved.txt");
 if(!strcmp(action,"spotify_search"))return spotify_search();
 if(!strcmp(action,"spotify_state"))return spotify_playback_state();
 if(!strcmp(action,"spotify_select")){if(!cfg.spotify_device[0])return -1;snprintf(body,sizeof body,"{\"device_ids\":[\"%s\"],\"play\":false}",cfg.spotify_device);n=spotify_api("PUT","/v1/me/player",body,b,sizeof b,&code);}
 else if(!strcmp(action,"spotify_transfer")){if(!cfg.spotify_device[0])return -1;snprintf(body,sizeof body,"{\"device_ids\":[\"%s\"],\"play\":true}",cfg.spotify_device);n=spotify_api("PUT","/v1/me/player",body,b,sizeof b,&code);}
 else if(!strcmp(action,"spotify_play")){if(!cfg.spotify_uri[0]||!cfg.spotify_device[0])return -1;char device[400];if(!spotify_encode(device,sizeof device,cfg.spotify_device))return -1;snprintf(uri,sizeof uri,"/v1/me/player/play?device_id=%s",device);if(!strncmp(cfg.spotify_uri,"spotify:playlist:",17)||!strncmp(cfg.spotify_uri,"spotify:album:",14)||!strncmp(cfg.spotify_uri,"spotify:artist:",15))snprintf(body,sizeof body,"{\"context_uri\":\"%s\"}",cfg.spotify_uri);else if(!strncmp(cfg.spotify_uri,"spotify:track:",14))snprintf(body,sizeof body,"{\"uris\":[\"%s\"]}",cfg.spotify_uri);else return -1;n=spotify_api("PUT",uri,body,b,sizeof b,&code);}
 else if(!strcmp(action,"spotify_pause"))n=spotify_api("PUT","/v1/me/player/pause","",b,sizeof b,&code);
 else if(!strcmp(action,"spotify_next"))n=spotify_api("POST","/v1/me/player/next","",b,sizeof b,&code);
 else if(!strcmp(action,"spotify_previous"))n=spotify_api("POST","/v1/me/player/previous","",b,sizeof b,&code);
 else return -1;
 if(n<0){spotify_message(code==429?"Spotify rate limit reached; wait before retrying.":"Spotify Connect command failed; check Premium, device, and account state.");return -1;}spotify_message("Spotify Connect command acknowledged.");return spotify_playback_state();
}
static int calendar_sync(void){
 if(!google_url(cfg.ics))return 0;char*b=malloc(MAXICS+1);if(!b)return 0;
 const char*uri=cfg.ics+strlen("https://calendar.google.com");int n=test_mode?read_bounded(run_dir,"google-response.ics",b,MAXICS+1):https_get("calendar.google.com",uri,b,MAXICS+1);
 int ok=n>0&&!memchr(b,0,(size_t)n)&&!strncmp(b,"BEGIN:VCALENDAR",15)&&strstr(b,"END:VCALENDAR");if(ok)ok=!atomic(cache_dir,"google.ics",b);free(b);return ok;
}
static const char*weather_sync(void){
 char out[256],b[8192];
 if(!coord(cfg.lat,-90,90)||!coord(cfg.lon,-180,180)){
  if(atomic(run_dir,"net-weather.txt","STATE=NO_LOCATION\n"))return "write failed";
  return "not configured";
 }
 char uri[256];snprintf(uri,sizeof uri,"/v1/forecast?latitude=%s&longitude=%s&current=temperature_2m,weather_code&temperature_unit=celsius",cfg.lat,cfg.lon);
 int n=test_mode?read_bounded(run_dir,"weather-response.json",b,sizeof b):https_get("api.open-meteo.com",uri,b,sizeof b);
 const char*cur=n>0&&!memchr(b,0,(size_t)n)?json_key(b,"current"):NULL;const char*p=cur?json_key(cur,"temperature_2m"):NULL;char*e=NULL;errno=0;double x=p?strtod(p,&e):0;int code=-1;
 int good=p&&e!=p&&!errno&&(!*e||*e==','||*e=='}'||isspace((unsigned char)*e))&&x>=-90&&x<=65&&json_int(cur,"weather_code",&code)&&code>=0&&code<=99;
 if(good){snprintf(out,sizeof out,"STATE=OK TEMP=%.1f CODE=%d UPDATED=%lld LAT=%s LON=%s\n",x,code,(long long)time(NULL),cfg.lat,cfg.lon);return atomic(run_dir,"net-weather.txt",out)?"write failed":"OK";}
 char old[256],state[20],lat[16],lon[16];double old_temp;int old_code;long long updated;
 if(read_bounded(run_dir,"net-weather.txt",old,sizeof old)>0&&
    sscanf(old,"STATE=%19s TEMP=%lf CODE=%d UPDATED=%lld LAT=%15s LON=%15s",state,&old_temp,&old_code,&updated,lat,lon)==6&&
    old_temp>=-90&&old_temp<=65&&old_code>=0&&old_code<=99&&updated>0&&!strcmp(lat,cfg.lat)&&!strcmp(lon,cfg.lon))
  snprintf(out,sizeof out,"STATE=STALE TEMP=%.1f CODE=%d UPDATED=%lld LAT=%s LON=%s\n",old_temp,old_code,updated,lat,lon);
 else snprintf(out,sizeof out,"STATE=OFFLINE\n");
 return atomic(run_dir,"net-weather.txt",out)?"write failed":"offline";
}
static int reset_weather_state(void){
 const char*state=coord(cfg.lat,-90,90)&&coord(cfg.lon,-180,180)?"STATE=OFFLINE\n":"STATE=NO_LOCATION\n";
 return atomic(run_dir,"net-weather.txt",state);
}
/* Parse unfolded RFC5545 lines. Supported recurrence subset is explicitly
 * daily/weekly with INTERVAL/COUNT/UNTIL/BYDAY; unsupported rules or overrides
 * are counted and skipped, never presented as a fabricated occurrence. */
static int digits(const char*s,unsigned n){for(unsigned i=0;i<n;i++)if(!isdigit((unsigned char)s[i]))return 0;return 1;}
static int ical_date(const char*v,int utc,time_t*out){size_t n=strlen(v);if(n!=8&&n!=15&&n!=16)return 0;if(!digits(v,8)||(n>8&&(v[8]!='T'||!digits(v+9,6)))||(n==16&&v[15]!='Z'))return 0;struct tm t={0};char x[5]={0};memcpy(x,v,4);t.tm_year=atoi(x)-1900;char y[3]={0};memcpy(y,v+4,2);t.tm_mon=atoi(y)-1;memcpy(y,v+6,2);t.tm_mday=atoi(y);if(n>8){memcpy(y,v+9,2);t.tm_hour=atoi(y);memcpy(y,v+11,2);t.tm_min=atoi(y);memcpy(y,v+13,2);t.tm_sec=atoi(y);}if(t.tm_year<100||t.tm_year>195)return 0;struct tm old=t;t.tm_isdst=-1;*out=(utc||n==16)?timegm(&t):mktime(&t);return *out!=(time_t)-1&&t.tm_year==old.tm_year&&t.tm_mon==old.tm_mon&&t.tm_mday==old.tm_mday&&t.tm_hour==old.tm_hour&&t.tm_min==old.tm_min&&t.tm_sec==old.tm_sec;}
#define MAX_AGENDA_ITEMS 64
struct event{time_t start;int have,utc,skip,all_day;char summary[192],rrule[256];};
struct agenda_item{time_t when;int all_day;char text[96];};
struct agenda{time_t now,when;char text[192];int all_day,events,skipped;struct agenda_item items[MAX_AGENDA_ITEMS];int item_count;};
static size_t utf8_span(const unsigned char*s){
 unsigned c=s[0],n;uint32_t value,min;if(c<0x80)return c?1:0;
 if((c&0xe0)==0xc0){n=2;value=c&0x1f;min=0x80;}else if((c&0xf0)==0xe0){n=3;value=c&0x0f;min=0x800;}else if((c&0xf8)==0xf0){n=4;value=c&7;min=0x10000;}else return 0;
 for(unsigned i=1;i<n;i++){if(!s[i]||(s[i]&0xc0)!=0x80)return 0;value=(value<<6)|(s[i]&0x3f);}
 return value>=min&&value<=0x10ffff&&!(value>=0xd800&&value<=0xdfff)?n:0;
}
static void clean_summary(char*out,size_t cap,const char*s){
 size_t n=0;while(*s&&n+1<cap){unsigned char c=(unsigned char)*s;
  if(c=='\\'&&s[1]){s++;c=(unsigned char)*s++;if(c=='n'||c=='N')c=' ';}
  else if(c>=0x80){size_t span=utf8_span((const unsigned char*)s);if(!span){out[n++]='?';s++;continue;}if(n+span>=cap)break;memcpy(out+n,s,span);n+=span;s+=span;continue;}
  else{s++;}
  if(c>=32&&c!=127)out[n++]=(char)c;
 }
 out[n]=0;
}
static int daybit(const char*s){static const char*d[]={"SU","MO","TU","WE","TH","FR","SA"};for(int i=0;i<7;i++)if(!strcmp(d[i],s))return 1<<i;return 0;}
static int recurrence(struct event*e,time_t now,time_t*next){if(!e->rrule[0]){*next=e->start;return 1;}char b[256];snprintf(b,sizeof b,"%s",e->rrule);int freq=0,interval=1,days=0,count=0,seen=0;time_t until=0;char*save;for(char*t=strtok_r(b,";",&save);t;t=strtok_r(NULL,";",&save)){char*v=strchr(t,'=');if(!v)return 0;*v++=0;if(!strcmp(t,"FREQ")){if(!strcmp(v,"DAILY"))freq=1;else if(!strcmp(v,"WEEKLY"))freq=2;else return 0;}else if(!strcmp(t,"INTERVAL")){if(!number(v,1,365,&interval))return 0;}else if(!strcmp(t,"COUNT")){if(!number(v,1,100000,&count))return 0;}else if(!strcmp(t,"UNTIL")){if(!ical_date(v,e->utc,&until))return 0;}else if(!strcmp(t,"BYDAY")){char*s2;for(char*d=strtok_r(v,",",&s2);d;d=strtok_r(NULL,",",&s2)){int x=daybit(d);if(!x)return 0;days|=x;}}else if(!strcmp(t,"WKST")&&!strcmp(v,"MO")){}else return 0;}if(!freq||(until&&count))return 0;struct tm first;if(e->utc)gmtime_r(&e->start,&first);else localtime_r(&e->start,&first);if(!days&&freq==2)days=1<<first.tm_wday;int offset=(first.tm_wday+6)%7;for(int d=0;d<15000;d++){struct tm t=first;t.tm_mday+=d;t.tm_isdst=-1;time_t dt=e->utc?timegm(&t):mktime(&t);if(dt==(time_t)-1||dt>now+86400*32LL||(until&&dt>until))break;if((freq==1&&d%interval)||(freq==2&&((d+offset)/7)%interval)||(days&&!(days&(1<<t.tm_wday))))continue;if(count&&++seen>count)break;if(dt>=now){*next=dt;return 1;}}*next=0;return 1;}
static void agenda_add_item(struct agenda*a,time_t when,int all_day,const char*summary){
 if(when<=0)return;
 int pos=a->item_count;
 if(pos>=MAX_AGENDA_ITEMS){if(when>=a->items[MAX_AGENDA_ITEMS-1].when)return;pos=MAX_AGENDA_ITEMS-1;}
 else a->item_count++;
 while(pos>0&&when<a->items[pos-1].when){a->items[pos]=a->items[pos-1];pos--;}
 a->items[pos].when=when;a->items[pos].all_day=all_day;
 snprintf(a->items[pos].text,sizeof a->items[pos].text,"%.95s",summary&&summary[0]?summary:"Event");
}
static void event_finish(struct event*e,struct agenda*a){if(!e->have||e->skip){a->skipped++;return;}time_t when=0;if(!recurrence(e,a->now,&when)){a->skipped++;return;}a->events++;if(when>=a->now&&(!a->when||when<a->when)){a->when=when;a->all_day=e->all_day;snprintf(a->text,sizeof a->text,"%s",e->summary[0]?e->summary:"Event");}if(when>=a->now)agenda_add_item(a,when,e->all_day,e->summary);else if(!e->rrule[0]&&e->start>=a->now-86400LL*31)agenda_add_item(a,e->start,e->all_day,e->summary);}
static void ical_line(char*b,struct event*e,int*inside,struct agenda*a){if(!strcmp(b,"BEGIN:VEVENT")){memset(e,0,sizeof *e);*inside=1;return;}if(!strcmp(b,"END:VEVENT")){if(*inside)event_finish(e,a);*inside=0;return;}if(!*inside)return;char*v=strchr(b,':');if(!v)return;*v++=0;if(!strncmp(b,"DTSTART",7)&&(b[7]==0||b[7]==';')){if(strstr(b,"TZID=")&&!strstr(b,"TZID=Europe/Warsaw")&&!strstr(b,"TZID=UTC")){e->skip=1;return;}e->utc=ends(v,"Z")||strstr(b,"TZID=UTC")!=NULL;e->all_day=strlen(v)==8;e->have=ical_date(v,e->utc,&e->start);}else if(!strncmp(b,"SUMMARY",7)&&(b[7]==0||b[7]==';'))clean_summary(e->summary,sizeof e->summary,v);else if(!strcmp(b,"RRULE")){if(strlen(v)>=sizeof e->rrule)e->skip=1;else strcpy(e->rrule,v);}else if(!strncmp(b,"EXDATE",6)||!strncmp(b,"RDATE",5)||!strncmp(b,"RECURRENCE-ID",13)||(!strcmp(b,"STATUS")&&!strcmp(v,"CANCELLED")))e->skip=1;}
static void calendar_file(const char*name,struct agenda*a){char p[PATH_MAX];if(!path(p,sizeof p,cache_dir,name))return;int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>MAXICS){close(fd);return;}FILE*f=fdopen(fd,"r");if(!f){close(fd);return;}char raw[2048],logical[4096]="";int inside=0;struct event e={0};while(fgets(raw,sizeof raw,f)){size_t len=strlen(raw);if(!len||(!strchr(raw,'\n')&&!feof(f))){inside=0;break;}raw[strcspn(raw,"\r\n")]=0;if(raw[0]==' '||raw[0]=='\t'){size_t at=strlen(logical);if(strlen(raw+1)>=sizeof logical-at){inside=0;break;}strcat(logical,raw+1);}else{ical_line(logical,&e,&inside,a);snprintf(logical,sizeof logical,"%s",raw);}}ical_line(logical,&e,&inside,a);fclose(f);}
static void agenda_refresh(void){struct agenda a={.now=time(NULL)-60};calendar_file("calendar.ics",&a);calendar_file("google.ics",&a);char b[320];if(a.when){struct tm t;localtime_r(&a.when,&t);char when[32];strftime(when,sizeof when,a.all_day?"%d.%m ALL DAY":"%d.%m %H:%M",&t);snprintf(b,sizeof b,"%s %s\nEvents=%d unsupported=%d\n",when,a.text,a.events,a.skipped);}else snprintf(b,sizeof b,"No upcoming supported events\nEvents=%d unsupported=%d\n",a.events,a.skipped);atomic(run_dir,"net-calendar.txt",b);char all[8192];size_t off=0;all[0]=0;for(int i=0;i<a.item_count&&off+160<sizeof all;i++){struct tm t;localtime_r(&a.items[i].when,&t);char dstr[16],tstr[12];strftime(dstr,sizeof dstr,"%Y-%m-%d",&t);strftime(tstr,sizeof tstr,a.items[i].all_day?"ALL DAY":"%H:%M",&t);int n=snprintf(all+off,sizeof all-off,"%s|%s|%.95s\n",dstr,tstr,a.items[i].text);if(n>0&&(size_t)n<sizeof all-off)off+=(size_t)n;}atomic(run_dir,"net-calendar-all.txt",all);}
static char media_token[33];static int served_track=0;
static void hex(char*out,const unsigned char*p,size_t n){static const char*d="0123456789abcdef";for(size_t i=0;i<n;i++){out[2*i]=d[p[i]>>4];out[2*i+1]=d[p[i]&15];}out[2*n]=0;}
static void b64(char*out,const unsigned char*p,size_t n){static const char*d="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";size_t a=0;for(size_t i=0;i<n;i+=3){uint32_t x=(uint32_t)p[i]<<16;if(i+1<n)x|=(uint32_t)p[i+1]<<8;if(i+2<n)x|=p[i+2];out[a++]=d[x>>18];out[a++]=d[(x>>12)&63];out[a++]=i+1<n?d[(x>>6)&63]:'=';out[a++]=i+2<n?d[x&63]:'=';}out[a]=0;}
static int create_auth(void){unsigned char r[60];if(random_bytes(r,sizeof r))return 0;uint32_t x;memcpy(&x,r,4);snprintf(pin,sizeof pin,"%08u",x%100000000U);hex(secret,r+4,16);hex(media_token,r+20,16);hex(session_token,r+36,24);char login[20];snprintf(login,sizeof login,"nano:%s",pin);b64(auth,(const unsigned char*)login,strlen(login));return 1;}
static int equal(const char*a,const char*b){size_t n=strlen(a),m=strlen(b);if(n!=m)return 0;unsigned v=0;for(size_t i=0;i<n;i++)v|=(unsigned char)a[i]^(unsigned char)b[i];return !v;}
static int web_pass_ok(const char*s){
 size_t n=strlen(s);if(n<4||n>64)return 0;
 for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)s[i];if(c<32||c>126)return 0;}
 return 1;
}
static int web_pass_hash_str(const char*salt16,const char*pass,char out[65]){
 char buf[128];unsigned char dig[32];
 int n=snprintf(buf,sizeof buf,"%.16s:%s",salt16,pass);
 if(n<=0||(size_t)n>=sizeof buf)return -1;
 int rc=spotify_sha256((const unsigned char*)buf,(size_t)n,dig);
 smb_zero(buf,sizeof buf);
 if(rc)return -1;
 hex(out,dig,32);
 smb_zero(dig,sizeof dig);
 return 0;
}
static int web_pass_load_record(char salt[17],char digest[65]){
 salt[0]=0;digest[0]=0;
 int fd=open(web_pass_file,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);if(fd<0)return 0;
 struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||st.st_size<=0||st.st_size>160||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid())){close(fd);return 0;}
 FILE*f=fdopen(fd,"r");if(!f){close(fd);return 0;}
 char b[160]="";int ok=fgets(b,sizeof b,f)!=NULL&&!ferror(f);fclose(f);
 if(ok){
  b[strcspn(b,"\r\n")]=0;
  if(!strncmp(b,"sha256$",7)&&strlen(b)==7+16+1+64&&b[23]=='$'){
   memcpy(salt,b+7,16);salt[16]=0;
   memcpy(digest,b+24,64);digest[64]=0;
   for(int i=0;i<16;i++)if(!isxdigit((unsigned char)salt[i]))ok=0;
   for(int i=0;i<64;i++)if(!isxdigit((unsigned char)digest[i]))ok=0;
  }else ok=0;
 }
 smb_zero(b,sizeof b);
 return ok?1:0;
}
static int web_pass_has(void){char s[17],d[65];int ok=web_pass_load_record(s,d);smb_zero(s,sizeof s);smb_zero(d,sizeof d);return ok;}
static int web_pass_verify(const char*candidate){
 if(!candidate||!*candidate)return 0;
 if(equal(candidate,pin))return 1;
 char salt[17],want[65],got[65];
 if(!web_pass_load_record(salt,want))return 0;
 int ok=(web_pass_hash_str(salt,candidate,got)==0)&&equal(got,want);
 smb_zero(salt,sizeof salt);smb_zero(want,sizeof want);smb_zero(got,sizeof got);
 return ok;
}
static int web_pass_remove(void){
 char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",web_pass_file);
 char*q=strrchr(parent,'/');if(!q)return -1;*q=0;
 if(unlink(web_pass_file)){if(errno==ENOENT)return 0;return -1;}
 int fd=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -2;
 int rc=fsync(fd);close(fd);return rc?-2:0;
}
static int web_pass_save_raw(const char*rec){
 if(!test_mode&&geteuid()!=0)return -1;
 char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",web_pass_file);
 char*q=strrchr(parent,'/');if(!q)return -1;*q=0;
 int rc=settings_atomic(parent,strrchr(web_pass_file,'/')+1,rec);
 if(rc==-1)return -1;
 struct stat st;
 if(lstat(web_pass_file,&st)||!S_ISREG(st.st_mode)||(st.st_mode&07777)!=0600||(!test_mode&&st.st_uid!=0)||(test_mode&&st.st_uid!=geteuid()))return -1;
 return rc;
}
static int web_pass_save(const char*pass){
 if(!pass||!*pass)return web_pass_remove();
 if(!web_pass_ok(pass))return -1;
 unsigned char r[8];char salt[17],dig[65],rec[128];
 if(random_bytes(r,sizeof r))return -1;
 hex(salt,r,sizeof r);
 if(web_pass_hash_str(salt,pass,dig)){smb_zero(salt,sizeof salt);return -1;}
 snprintf(rec,sizeof rec,"sha256$%s$%s\n",salt,dig);
 int rc=web_pass_save_raw(rec);
 smb_zero(salt,sizeof salt);smb_zero(dig,sizeof dig);smb_zero(rec,sizeof rec);
 return rc;
}
static int send_all(int fd,const void*buf,size_t n){size_t off=0;while(off<n){ssize_t r=send(fd,(const char*)buf+off,n-off,MSG_NOSIGNAL);if(r<=0)return -1;off+=(size_t)r;}return 0;}
static void reply(int fd,int code,const char*reason,const char*extra,const char*body){char h[1024];size_t n=strlen(body);int x=snprintf(h,sizeof h,"HTTP/1.1 %d %s\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %zu\r\n%s\r\n",code,reason,n,extra?extra:"");if(x>0&&(size_t)x<sizeof h){send_all(fd,h,(size_t)x);send_all(fd,body,n);}}
static int hdr(const char*b,const char*k,char*out,size_t cap){size_t len=strlen(k);const char*p=strstr(b,"\r\n");while(p){p+=2;if(!strncmp(p,"\r\n",2))return 0;const char*e=strstr(p,"\r\n");if(!e)return 0;if((size_t)(e-p)>len&&!strncasecmp(p,k,len)&&p[len]==':'){const char*v=p+len+1;while(v<e&&(*v==' '||*v=='\t'))v++;while(e>v&&(e[-1]==' '||e[-1]=='\t'))e--;if((size_t)(e-v)>=cap)return 0;memcpy(out,v,(size_t)(e-v));out[e-v]=0;return 1;}p=e;}return 0;}
static int cookie_session_ok(const char*req){
 char c[512];
 if(!hdr(req,"Cookie",c,sizeof c))return 0;
 const char *p=c;
 while((p=strstr(p,"pd10_session="))){
  if(p==c||p[-1]==';'||p[-1]==' '||p[-1]=='\t'){
   const char *v=p+13;
   const char *e=v;
   while(*e&&*e!=';'&&*e!=' '&&*e!='\t')e++;
   char tok[64];
   size_t len=(size_t)(e-v);
   if(len>0&&len<sizeof tok){
    memcpy(tok,v,len);tok[len]=0;
    if(equal(tok,session_token))return 1;
   }
  }
  p+=13;
 }
 return 0;
}
static int url_decode(char*s){char*w=s;for(char*p=s;*p;p++){unsigned char c=(unsigned char)*p;if(c=='+')c=' ';else if(c=='%'){if(!isxdigit((unsigned char)p[1])||!p[2]||!isxdigit((unsigned char)p[2]))return 0;char x[3]={p[1],p[2],0};c=(unsigned char)strtol(x,NULL,16);p+=2;}if(c<32||c==127)return 0;*w++=(char)c;}*w=0;return 1;}
static void escape_html(FILE*f,const char*s){for(;*s;s++){switch(*s){case '&':fputs("&amp;",f);break;case '<':fputs("&lt;",f);break;case '>':fputs("&gt;",f);break;case '"':fputs("&quot;",f);break;case '\'':fputs("&#39;",f);break;default:if((unsigned char)*s>=32||*s=='\n')fputc(*s,f);}}}
static void show_file(FILE*f,const char*dir,const char*name,int max){char p[PATH_MAX];if(!path(p,sizeof p,dir,name))return;int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)){close(fd);return;}char b[4097];if(max>4096)max=4096;ssize_t n=read(fd,b,(size_t)max);close(fd);if(n>0){b[n]=0;escape_html(f,b);}}
static void input(FILE*f,const char*label,const char*name,const char*val,int max){
 if(!strcmp(name,"ics"))label=cfg.ics[0]?"Prywatny Google ICS (zapisany; puste pole zachowuje adres)":"Prywatny Google ICS (opcjonalny)";
 fputs("<label>",f);escape_html(f,label);
 fprintf(f,"<input name=\"%s\" maxlength=\"%d\" value=\"",name,max);escape_html(f,val);fputs("\"></label>",f);
 if(!strcmp(name,"ics")){
  fputs("<p>W Google Calendar wybierz Integruj kalendarz &gt; Tajny adres w formacie iCal. Zwykły link do strony kalendarza nie zadziała; adres zaczyna się od https://calendar.google.com/calendar/ical/. Po błędzie walidacji wklej go ponownie; ze względów prywatności pole nie odtwarza wpisanego adresu.</p>",f);
  if(cfg.ics[0])fputs("<p>Adres jest zapisany i ukryty. Puste pole go zachowuje; przycisk Usuń adres ICS go kasuje.</p>",f);
 }else if(!strcmp(name,"lat")){
  fputs("<p>Stopnie dziesiętne. Kraków: szerokość 50.06143, długość 19.93658. Wielkie Drogi: 49.96017, 19.72063.</p>",f);
 }else if(!strcmp(name,"lon")){
  fputs("<p>Przeglądarka udostępnia bieżącą lokalizację tylko przez HTTPS lub localhost; panel działa po HTTP. Pogoda jest widoczna w Statusie i na karcie Kalendarz ekranu głównego.</p>",f);
 }
}
static void input_num(FILE*f,const char*label,const char*name,int v,int lo,int hi){fprintf(f,"<label>%s<input type=number name=\"%s\" value=\"%d\" min=\"%d\" max=\"%d\"></label>",label,name,v,lo,hi);}
static void button(FILE*f,const char*name,const char*title){fprintf(f,"<button name=action value=\"%s\">%s</button>",name,title);}
#include "web-ui.h"
static void panel_view(int fd,int code,const char*notice,const struct config*view){
 int x=dup(fd);if(x<0)return;FILE*f=fdopen(x,"w");if(!f){close(x);return;}
 struct spotify_tokens saved_token={0};
 int token_present=spotify_token_load(&saved_token);
 int linked=token_present&&!strcmp(saved_token.client,view->spotify_client);
 memset(&saved_token,0,sizeof saved_token);
 int smb_has_secret=smb_pass_has();
 int smb_photo_has_secret=smb_photo_pass_has();
 int ha_has_tok=ha_token_has();
 int web_has_pw=web_pass_has();
 char btag[48];read_build_tag(btag,sizeof btag);

 fprintf(f,"HTTP/1.1 %d %s\r\n",code,code==200?"OK":code==403?"Forbidden":code==422?"Unprocessable Content":"Internal Server Error");
 fputs("Connection: close\r\nCache-Control: no-store\r\nContent-Type: text/html; charset=utf-8\r\n"
       "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\n"
       "X-Content-Type-Options: nosniff\r\n\r\n"
       "<!doctype html><html lang=pl><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
       "<title>Nano Home PD10 — Panel</title><style>",f);
 fputs(web_bootstrap_css,f);
 fputs("</style><header class=navbar><div class=brand><span class=brand-dot></span><span>Nano Home ",f);
 escape_html(f,runtime_version);
 fputs("</span><span class='badge bg-primary'>",f);escape_html(f,btag);
 fputs("</span></div><div style='display:flex;flex-wrap:wrap;gap:8px;align-items:center'>",f);
 fprintf(f,"<span class='badge %s'>Hasło: %s</span>",web_has_pw?"bg-success":"bg-warning",web_has_pw?"Ustawione":"PIN");
 fprintf(f,"<span class='badge %s'>HA: %s</span>",ha_has_tok?"bg-success":"bg-secondary",ha_has_tok?"Token OK":"Brak");
 fprintf(f,"<span class='badge %s'>Spotify: %s</span>",linked?"bg-success":"bg-secondary",linked?"Połączono":"Brak");
 fputs("<form method=post action=/logout style='margin:0'><button type=submit class='btn btn-outline'>Wyloguj</button></form>"
       "</div></header><main class=container>",f);

 if(notice){
  fprintf(f,"<div class='alert %s' role=status>",code>=400?"alert-danger":"alert-info");
  escape_html(f,notice);
  fputs("</div>",f);
 }

 fputs("<div class=tabs-wrap>"
       "<input type=radio name=_tab id=t-dash checked>"
       "<input type=radio name=_tab id=t-media>"
       "<input type=radio name=_tab id=t-photo>"
       "<input type=radio name=_tab id=t-ha>"
       "<input type=radio name=_tab id=t-alarm>"
       "<input type=radio name=_tab id=t-sys>"
       "<input type=radio name=_tab id=t-all>"
       "<nav class=nav-pills>"
       "<label for=t-dash>Pulpit &amp; Status</label>"
       "<label for=t-media>Muzyka &amp; Cast</label>"
       "<label for=t-photo>Zdjęcia z sieci (SMB)</label>"
       "<label for=t-ha>Home Assistant</label>"
       "<label for=t-alarm>Budzik &amp; Kalendarz</label>"
       "<label for=t-sys>System, Baza SD &amp; Hasło</label>"
       "<label for=t-all>Wszystko</label>"
       "</nav><form method=post action=/action><input type=hidden name=csrf value=\"",f);fputs(secret,f);
 fputs("\"><div class=tab-content>",f);

 /* TAB 1: DASHBOARD & STATUS */
 fputs("<div class='tab-pane pane-dash'><div class=card><div class=card-header><h2>Status urządzenia i usług</h2>"
       "<span class='badge bg-primary'>LAN HTTP</span></div><div class=card-body>"
       "<p class=small>Panel administracyjny dostępny wyłącznie w zaufanej sieci lokalnej Wi-Fi.</p><pre>",f);
 show_file(f,run_dir,"net-status.txt",512);show_file(f,run_dir,"rtc.txt",128);show_file(f,run_dir,"net-calendar.txt",1024);show_file(f,run_dir,"net-weather.txt",128);show_file(f,run_dir,"cast-status.txt",256);show_file(f,run_dir,"alarm-status.txt",256);show_file(f,run_dir,"spotify-status.txt",512);show_file(f,run_dir,"spotify-worker.txt",64);show_file(f,run_dir,"spotify-playback.txt",2048);show_file(f,run_dir,"cast-cache.txt",256);show_file(f,run_dir,"smb-photo-status.txt",256);show_file(f,run_dir,"ha-status.txt",256);show_file(f,run_dir,"sd-audio-export.txt",512);show_file(f,run_dir,"sd-kernel-export.txt",256);show_file(f,run_dir,"sd-config-backup.txt",256);show_file(f,run_dir,"smb-log-status.txt",256);show_file(f,run_dir,"ota-status.txt",256);show_file(f,run_dir,"sd-benchmark.txt",128);show_file(f,run_dir,"emmc-benchmark.txt",128);show_file(f,run_dir,"boot-timing.txt",8192);
 fputs("</pre><div class=btn-row>",f);
 web_btn(f,"sync","Synchronizuj NTP/Kalendarz","btn");
 web_btn(f,"discover","Szukaj Chromecast","btn btn-outline");
 web_btn(f,"smb_photo_fetch","Pobierz zdjęcie SMB","btn btn-outline");
 web_btn(f,"sd_backup_config","Zapisz kopię na SD","btn btn-success");
 fputs("</div></div></div></div>",f);

 /* TAB 2: MEDIA, CAST & SPOTIFY */
 fputs("<div class='tab-pane pane-media'><div class=row>"
       "<div class=card><div class=card-header><h2>Chromecast i Radio</h2><span class='badge bg-primary'>Google Cast</span></div><div class=card-body>"
       "<p class=small>Wykryte odbiorniki w sieci LAN:</p><pre>",f);
 show_file(f,run_dir,"cast-devices.txt",4096);fputs("</pre>",f);
 input(f,"IP głośnika lub grupy (z listy)","cast",view->cast,15);
 input_num(f,"Numer MP3 z karty (1-128)","track",view->track,1,128);
 input_num(f,"Głośność % (maks. 70)","volume",view->volume,1,70);
 input(f,"Radio MP3, URL http/https","radio",view->radio,767);
 fputs("<div class=btn-row>",f);
 button(f,"discover","Szukaj Cast");button(f,"mp3","Odtwórz MP3");button(f,"radio","Radio");
 web_btn(f,"pause","Pauza","btn btn-outline");web_btn(f,"play","Wznów","btn btn-outline");
 web_btn(f,"stop","Stop","btn btn-danger");web_btn(f,"volume","Ustaw głośność","btn btn-outline");
 fputs("</div><p class=small>MP3 jest kopiowany do RAM przez właściciela SD (maks. 16 MiB/utwór). Google Cast i Spotify Connect to osobne systemy.</p></div></div>",f);

 fputs("<div class=card><div class=card-header><h2>Spotify Connect</h2>",f);
 fprintf(f,"<span class='badge %s'>%s</span></div><div class=card-body>",linked?"bg-success":"bg-warning",linked?"Połączono":"Brak tokenu");
 fputs("<p class=small>Steruje sesjami Spotify Connect (wymaga Premium). Nie przesyła Spotify bezpośrednio do PD10. Podaj Client ID, zarejestruj dokładnie Redirect URI w Spotify Developer Dashboard i zapisz callback. Token trafia do pliku 0600 i może trafić do kopii na SD.</p>",f);
 input(f,"Spotify Client ID","spotify_client",view->spotify_client,128);
 input(f,"Loopback redirect URI (puste = domyślny)","spotify_redirect",view->spotify_redirect,191);
 fputs("<p class=small><a rel=noreferrer target=_blank href=\"https://developer.spotify.com/dashboard\">Spotify Developer Dashboard</a> — zarejestruj dokładnie ten Redirect URI (jeśli pojawi się <code>redirect_uri: no Matching Configuration</code>, sprawdź adres):</p>"
       "<pre id=spotify-redirect-uri>",f);escape_html(f,view->spotify_redirect);fputs("</pre><div class=btn-row>",f);
 button(f,"spotify_auth","Utwórz link autoryzacji");fputs("</div>",f);
 if(spotify_auth_url[0]){fputs("<p class=small>Otwórz: <a rel=noreferrer href=\"",f);escape_html(f,spotify_auth_url);fputs("\">Spotify authorization</a></p>",f);}
 fputs("<p class=small><b>Status:</b> ",f);
 fputs(linked?"Token zapisany (konto skonfigurowane).":"Brak tokenu - wymagana autoryzacja.",f);
 fputs("</p><pre>",f);show_file(f,run_dir,"spotify-status.txt",512);show_file(f,run_dir,"spotify-worker.txt",64);
 fputs("</pre><p class=small><a href=/>Odśwież status</a></p>",f);
 input(f,"Wklej pełny URL callback","spotify_callback","",1900);
 fputs("<div class=btn-row>",f);
 web_btn(f,"spotify_callback","Zapisz autoryzację","btn btn-success");
 if(token_present)web_btn(f,"spotify_disconnect","Usuń zapisany token","btn btn-danger");
 else fputs("<button type=button disabled>Brak tokenu do usunięcia</button>",f);
 fputs("</div></div></div></div>",f);

 fputs("<div class=card><div class=card-header><h2>Sterowanie Spotify Connect</h2></div><div class=card-body>"
       "<div class=row><div><p class=small><b>Urządzenia</b></p><pre>",f);
 show_file(f,run_dir,"spotify-devices.txt",4096);
 fputs("</pre><p class=small><b>Playlisty</b></p><pre>",f);
 show_file(f,run_dir,"spotify-playlists.txt",4096);
 fputs("</pre></div><div><p class=small><b>Polubione utwory</b></p><pre>",f);
 show_file(f,run_dir,"spotify-saved.txt",4096);
 fputs("</pre><p class=small><b>Wyniki wyszukiwania</b></p><pre>",f);
 show_file(f,run_dir,"spotify-search.txt",4096);
 fputs("</pre></div></div>",f);
 input(f,"Szukaj utworów/playlist Spotify","spotify_query",view->spotify_query,255);
 input(f,"Spotify Connect device ID","spotify_device",view->spotify_device,128);
 input(f,"Spotify track, playlist, album lub artist URI","spotify_uri",view->spotify_uri,255);
 fputs("<div class=btn-row>",f);
 button(f,"spotify_search","Search");button(f,"spotify_devices","List devices");
 button(f,"spotify_select","Select device");button(f,"spotify_transfer","Transfer playback");
 button(f,"spotify_playlists","List playlists");button(f,"spotify_saved","List saved tracks");
 button(f,"spotify_play","Play selected URI");web_btn(f,"spotify_pause","Pause","btn btn-outline");
 web_btn(f,"spotify_previous","Previous","btn btn-outline");web_btn(f,"spotify_next","Next","btn btn-outline");
 web_btn(f,"spotify_state","Refresh playback","btn btn-outline");
 fputs("</div></div></div></div>",f);

 /* TAB 3: NETWORK PHOTOS (SMB) */
 fputs("<div class='tab-pane pane-photo'><div class=card><div class=card-header>"
       "<h2>Zdjęcia z dysku sieciowego (Samba / SMB)</h2>",f);
 fprintf(f,"<span class='badge %s'>%s</span></div><div class=card-body>",view->smb_photo_enabled?"bg-success":"bg-secondary",view->smb_photo_enabled?"Aktywne":"Wyłączone");
 fputs("<p class=small>Pobiera zdjęcia (JPG / PNG / PPM, maks. 4 MiB) bezpośrednio z folderu lub pliku na udziale SMB i wyświetla je w ramce zdjęć / tapecie Nano Home (automatyczna rotacja co 5 min).</p><pre>",f);
 show_file(f,run_dir,"smb-photo-status.txt",256);
 show_file(f,run_dir,"photo-status.txt",128);
 fputs("</pre>",f);
 input_num(f,"Włącz ramkę zdjęć z SMB (0 = wył., 1 = wł.)","smb_photo_enabled",view->smb_photo_enabled,0,1);
 input(f,"Ścieżka UNC do folderu lub pliku zdjęcia (np. \\\\pliki\\Dane\\Zdjecia)","smb_photo_share",view->smb_photo_share,255);
 input(f,"Użytkownik SMB (puste = Gość)","smb_photo_user",view->smb_photo_user,64);
 fputs("<label>",f);escape_html(f,smb_photo_has_secret?"Hasło SMB zdjęć (zapisane; puste = zachowaj)":"Hasło SMB zdjęć (opcjonalne)");
 fputs("<input type=password name=\"smb_photo_pass\" maxlength=\"128\" value=\"\"></label><div class=btn-row>",f);
 web_btn(f,"smb_photo_fetch","Pobierz następne zdjęcie teraz","btn btn-success");
 if(smb_photo_has_secret)web_btn(f,"smb_photo_clear_pass","Usuń hasło zdjęć SMB","btn btn-danger");
 else fputs("<button type=button disabled>Brak hasła zdjęć SMB</button>",f);
 fputs("</div><p class=small>Hasło jest zapisywane osobno w pliku 0600 (/etc/pd10-smb-photo-secret) i może trafić do kopii na SD; nigdy nie wraca do HTML.</p></div></div></div>",f);

 /* TAB 4: HOME ASSISTANT */
 fputs("<div class='tab-pane pane-ha'><div class=card><div class=card-header><h2>Home Assistant (REST API)</h2>",f);
 fprintf(f,"<span class='badge %s'>%s</span></div><div class=card-body>",ha_has_tok?"bg-success":"bg-warning",ha_has_tok?"Token zapisany":"Wymagany token");
 fputs("<p class=small>Natywny klient REST API na Pulpicie -1 (bez ciężkiej przeglądarki). Obsługuje podgląd kamer (camera.* przez camera_proxy) oraz sterowanie light/switch/climate/sensor/scene.</p><pre>",f);
 show_file(f,run_dir,"ha-status.txt",256);fputs("</pre>",f);
 input(f,"Host lub IP serwera Home Assistant (np. pliki lub 192.168.1.10)","ha_host",view->ha_host,95);
 input_num(f,"Port HTTP Home Assistant (domyślnie 8123)","ha_port",view->ha_port>0?view->ha_port:8123,1,65535);
 fputs("<label>",f);escape_html(f,ha_has_tok?"Token dostępu HA (zapisany; puste = zachowaj)":"Long-Lived Access Token HA (z profilu użytkownika HA)");
 fputs("<input type=password name=\"ha_token\" maxlength=\"255\" value=\"\"></label><div class=btn-row>",f);
 web_btn(f,"ha_refresh","Testuj / Odśwież encje HA","btn btn-success");
 if(ha_has_tok)web_btn(f,"ha_clear_token","Usuń token HA","btn btn-danger");
 else fputs("<button type=button disabled>Brak tokenu HA</button>",f);
 fputs("</div><p class=small>Token HA zapisywany jest w /etc/pd10-ha-token (0600) i może trafić do kopii na SD.</p></div></div></div>",f);

 /* TAB 5: ALARM, CALENDAR & WEATHER */
 fputs("<div class='tab-pane pane-alarm'><div class=row>"
       "<div class=card><div class=card-header><h2>Budzik (priorytet offline)</h2>",f);
 fprintf(f,"<span class='badge %s'>%s</span></div><div class=card-body>",view->alarm?"bg-success":"bg-secondary",view->alarm?"Włączony":"Wyłączony");
 input_num(f,"Aktywny (0/1)","alarm",view->alarm,0,1);
 input_num(f,"Godzina","hour",view->hour,0,23);
 input_num(f,"Minuta","minute",view->minute,0,59);
 input_num(f,"Maska dni (niedz=1..sob=64; robocze=62, codziennie=127)","days",view->days,1,127);
 input_num(f,"Źródło: Cast MP3=0, Cast radio=1, lokalny ton=2, lokalny MP3 z SD=3","source",view->source,0,3);
 fputs("<div class=btn-row>",f);
 web_btn(f,"snooze","Drzemka 5 min","btn btn-outline");
 web_btn(f,"stop","Wyłącz alarm / dźwięk","btn btn-danger");
 fputs("</div><p class=small>Alarm lokalny działa offline bez Wi-Fi i Internetu.</p></div></div>",f);

 fputs("<div class=card><div class=card-header><h2>Kalendarz i pogoda</h2></div><div class=card-body>",f);
 input(f,"Prywatny Google ICS","ics","",1023);
 input(f,"Szerokość geograficzna (lat)","lat",view->lat,15);
 input(f,"Długość geograficzna (lon)","lon",view->lon,15);
 fputs("<div class=btn-row>",f);
 web_btn(f,"sync","Synchronizuj teraz","btn btn-success");
 web_btn(f,"clearics","Usuń adres ICS","btn btn-danger");
 fputs("</div></div></div></div></div>",f);

 /* TAB 6: SYSTEM, SD VAULT DB, SMB LOGS, SECURITY & OTA */
 fputs("<div class='tab-pane pane-sys'><div class=row>"
       "<div class=card><div class=card-header><h2>Ustawienia lokalne i kopia SD</h2><span class='badge bg-primary'>pd10-vault.db</span></div><div class=card-body>"
       "<p class=small>Plik /etc/pd10-vault.db zawiera tylko nazwy plików ustawień. Kopia na SD może zawierać hasła i tokeny. Wymaga PD10-LOG.OK i odłączenia USB od komputera.</p>",f);
 fprintf(f,"<p><b>%s</b></p><div class=vault-grid>",vault_status);
 fprintf(f,"<div class=vault-item><b>Ustawienia główne</b><br><span class='badge bg-success'>nano-home.conf</span></div>");
 fprintf(f,"<div class=vault-item><b>Hasło panelu WWW</b><br><span class='badge %s'>%s</span></div>",web_has_pw?"bg-success":"bg-secondary",web_has_pw?"Zapisane (SHA-256)":"Domyślny PIN");
 fprintf(f,"<div class=vault-item><b>Spotify OAuth</b><br><span class='badge %s'>%s</span></div>",token_present?"bg-success":"bg-secondary",token_present?"Token w bazie":"Brak");
 fprintf(f,"<div class=vault-item><b>Home Assistant</b><br><span class='badge %s'>%s</span></div>",ha_has_tok?"bg-success":"bg-secondary",ha_has_tok?"Token w bazie":"Brak");
 fprintf(f,"<div class=vault-item><b>SMB Logi</b><br><span class='badge %s'>%s</span></div>",smb_has_secret?"bg-success":"bg-secondary",smb_has_secret?"Hasło zapisane":"Gość / brak");
 fprintf(f,"<div class=vault-item><b>SMB Zdjęcia</b><br><span class='badge %s'>%s</span></div>",smb_photo_has_secret?"bg-success":"bg-secondary",smb_photo_has_secret?"Hasło zapisane":"Gość / brak");
 fputs("</div><pre>",f);show_file(f,run_dir,"sd-config-backup.txt",256);fputs("</pre><div class=btn-row>",f);
 web_btn(f,"sd_backup_config","Zapisz kopię ustawień na SD","btn btn-success");
 fputs("</div></div></div>",f);

 fputs("<div class=card><div class=card-header><h2>Hasło logowania panelu WWW</h2>",f);
 fprintf(f,"<span class='badge %s'>%s</span></div><div class=card-body>",web_has_pw?"bg-success":"bg-warning",web_has_pw?"Własne hasło":"Tylko PIN");
 fputs("<p class=small>Ustaw własne stałe hasło logowania (4–64 znaki). Zapisywane jest wyłącznie jako solony skrót SHA-256 (0600, opcjonalna kopia SD). PIN z ekranu tabletu działa dodatkowo jako dostęp awaryjny.</p>"
       "<label>Nowe hasło panelu (puste = bez zmiany)<input type=password name=\"web_pass_new\" maxlength=\"64\" value=\"\" autocomplete=new-password></label><div class=btn-row>",f);
 web_btn(f,"save","Zapisz nowe hasło","btn");
 if(web_has_pw)web_btn(f,"web_clear_pass","Usuń własne hasło (powrót do PIN)","btn btn-danger");
 else fputs("<button type=button disabled>Brak własnego hasła</button>",f);
 fputs("</div></div></div></div>",f);

 fputs("<div class=row><div class=card><div class=card-header><h2>Logi sieciowe (Samba / SMB)</h2></div><div class=card-body><pre>",f);
 show_file(f,run_dir,"smb-log-status.txt",256);fputs("</pre>",f);
 input_num(f,"Automatyczna wysyłka po Wi-Fi (0/1)","smb_enabled",view->smb_enabled,0,1);
 input(f,"Udział SMB logów (np. \\\\pliki\\Dane\\PD10\\Logs)","smb_share",view->smb_share,255);
 input(f,"Udział SMB OTA (np. \\\\pliki\\Dane\\PD10\\OTA)","smb_ota_share",view->smb_ota_share,255);
 input(f,"Użytkownik SMB logów (puste = Gość)","smb_user",view->smb_user,64);
 fputs("<label>",f);escape_html(f,smb_has_secret?"Hasło SMB logów (zapisane; puste = zachowaj)":"Hasło SMB logów (opcjonalne)");
 fputs("<input type=password name=\"smb_pass\" maxlength=\"128\" value=\"\"></label><div class=btn-row>",f);
 button(f,"smb_upload","Wyślij logi teraz");
 if(smb_has_secret)web_btn(f,"smb_clear_pass","Usuń hasło SMB","btn btn-danger");
 else fputs("<button type=button disabled>Brak hasła SMB</button>",f);
 fputs("</div></div></div>",f);

 fputs("<div class=card><div class=card-header><h2>Aktualizacja OTA &amp; Diagnostyka</h2></div><div class=card-body>"
       "<p class=small>Zainstalowany build: <code>",f);escape_html(f,btag);
 fputs("</code> (<code>",f);escape_html(f,runtime_version);fputs("</code>)</p><pre>",f);
 show_file(f,run_dir,"ota-status.txt",256);fputs("</pre><div class=btn-row>",f);
 button(f,"ota_check","Sprawdź GitHub OTA");button(f,"ota_apply","Aktualizuj UI w RAM");
 web_btn(f,"ota_flash_recovery","Zainstaluj RECOVERY (eMMC)","btn btn-outline");
 button(f,"ota_smb_check","Sprawdź SMB OTA");button(f,"ota_smb_apply","Delta-OTA z SMB");
 web_btn(f,"ota_smb_flash_recovery","RECOVERY z SMB","btn btn-outline");
 web_btn(f,"bench","Benchmark SD/eMMC","btn btn-outline");
 web_btn(f,"ota_reboot","Restartuj","btn btn-danger");
 web_btn(f,"ota_reboot_recovery","Restart do RECOVERY","btn btn-danger");
 fputs("</div><p class=small style='margin-top:12px'><a href=/boot-log>Pobierz log startu</a> &bull; "
       "<a href=/config>Eksport ustawień (zawiera prywatny URL ICS!)</a></p></div></div></div></div>",f);

 fputs("</div><div class=savebar><span class=small style='margin:0'>Zmiany w dowolnej zakładce zapiszesz jednym kliknięciem.</span>"
       "<div class=btn-row style='margin:0'>",f);
 web_btn(f,"save","Zapisz wszystkie ustawienia","btn btn-success");
 web_btn(f,"sd_backup_config","Zapisz i wykonaj kopię na SD","btn");
 fputs("</div></div></form></div></main></html>",f);
 fclose(f);
}
static void panel(int fd){panel_view(fd,200,NULL,&cfg);}
static int current_track(void){char b[32];int n;return line(cache_dir,"track",b,sizeof b)&&number(b,1,128,&n)?n:0;}
static int media_url(char*b,size_t n,int radio){if(radio){if(!url_ok(cfg.radio))return 0;snprintf(b,n,"%s",cfg.radio);return 1;}if(current_track()!=cfg.track)return 0;char p[PATH_MAX];struct stat st;if(!path(p,sizeof p,cache_dir,"music.mp3")||lstat(p,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>MAXMP3)return 0;int x=snprintf(b,n,"http://%s:%u/media/%s",myip,webport,media_token);return x>0&&(size_t)x<n;}
static int range(const char*s,uint64_t size,uint64_t*start,uint64_t*end){if(!s[0]){*start=0;*end=size-1;return 0;}if(strncmp(s,"bytes=",6)||strchr(s,','))return -1;const char*p=s+6;char*e;errno=0;if(*p=='-'){uint64_t k=strtoull(p+1,&e,10);if(errno||e==p+1||*e||!k)return -1;if(k>size)k=size;*start=size-k;*end=size-1;return 1;}if(!isdigit((unsigned char)*p))return -1;uint64_t a=strtoull(p,&e,10);if(errno||*e!='-'||a>=size)return -1;p=e+1;uint64_t b=size-1;if(*p){if(!isdigit((unsigned char)*p))return -1;errno=0;b=strtoull(p,&e,10);if(errno||*e||b<a)return -1;if(b>=size)b=size-1;}*start=a;*end=b;return 1;}
static void serve_mp3(int fd,const char*request,int head){char p[PATH_MAX],r[128]="",h[512];if(!path(p,sizeof p,cache_dir,"music.mp3")){reply(fd,404,"Not Found",NULL,"No MP3");return;}int f=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);struct stat st;if(f<0||fstat(f,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>MAXMP3||current_track()!=served_track){if(f>=0)close(f);reply(fd,404,"Not Found",NULL,"MP3 not ready");return;}(void)hdr(request,"Range",r,sizeof r);uint64_t a,b,size=(uint64_t)st.st_size;int k=range(r,size,&a,&b);if(k<0){char ext[128];snprintf(ext,sizeof ext,"Content-Range: bytes */%llu\r\n",(unsigned long long)size);reply(fd,416,"Range Not Satisfiable",ext,"Invalid range");close(f);return;}uint64_t remain=b-a+1;char ext[128]="";if(k)snprintf(ext,sizeof ext,"Content-Range: bytes %llu-%llu/%llu\r\n",(unsigned long long)a,(unsigned long long)b,(unsigned long long)size);int n=snprintf(h,sizeof h,"HTTP/1.1 %s\r\nConnection: close\r\nContent-Type: audio/mpeg\r\nAccept-Ranges: bytes\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: %llu\r\n%s\r\n",k?"206 Partial Content":"200 OK",(unsigned long long)remain,ext);if(n<0||(size_t)n>=sizeof h||send_all(fd,h,(size_t)n)||head||lseek(f,(off_t)a,SEEK_SET)<0){close(f);return;}char buf[8192];while(remain){ssize_t z=read(f,buf,remain>sizeof buf?sizeof buf:(size_t)remain);if(z<=0||send_all(fd,buf,(size_t)z))break;remain-=(uint64_t)z;}close(f);}
static int active_client=-1;static pid_t cast_job=0,sync_job=0,agenda_job=0,alarm_tone_job=0,test_tone_job=0,spotify_job=0,alarm_config_job=0,smb_upload_job=0,smb_config_job=0,ota_job=0,radio_local_job=0,ha_job=0,yt_job=0,smb_photo_job=0;static int ota_job_apply=0;
static unsigned smb_photo_idx=0;static time_t next_smb_photo=0;static int want_smb_photo=0;
static int smb_start_photo(int listener,int manual){
 if(smb_photo_job>0)return -2;
 if(!cfg.smb_photo_share[0]){
  if(manual)atomic(run_dir,"smb-photo-status.txt","SMB PHOTO: wpisz ścieżkę UNC (np. \\\\pliki\\Dane\\Zdjecia)\n");
  return -1;
 }
 if(!myip[0]){
  if(manual)atomic(run_dir,"smb-photo-status.txt","SMB PHOTO IDLE: oczekiwanie na Wi-Fi\n");
  return -1;
 }
 char pass[129]="";
 (void)smb_photo_pass_load(pass,sizeof pass);
 unsigned idx=smb_photo_idx;
 atomic(run_dir,"smb-photo-status.txt","SMB PHOTO: pobieranie zdjęcia z udziału sieciowego...\n");
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  alarm(30);
  char rawp[PATH_MAX],slides_dir[PATH_MAX],pend[PATH_MAX],cur[PATH_MAX],chosen[128]="",stbuf[256]="";
  int total=0,rc=-1;
  if(path(rawp,sizeof rawp,run_dir,"smb-photo.raw")&&
     path(slides_dir,sizeof slides_dir,run_dir,"slides")&&
     path(pend,sizeof pend,slides_dir,"smb-pending.ppm")&&
     path(cur,sizeof cur,slides_dir,"current.ppm")){
   (void)mkdir(slides_dir,0700);
   rc=smb_fetch_photo(run_dir,myip,cfg.smb_photo_share,cfg.smb_photo_user,pass,idx,rawp,chosen,sizeof chosen,&total,stbuf,sizeof stbuf);
   smb_zero(pass,sizeof pass);
   if(rc==0){
    pid_t dec=fork();
    if(dec==0){alarm(15);execl("/bin/pd10-media","pd10-media","photo",rawp,pend,(char*)NULL);_exit(127);}
    int dst=0;
    if(dec>0){while(waitpid(dec,&dst,0)<0&&errno==EINTR){}}
    unlink(rawp);
    struct stat pst;
    if(dec>0&&WIFEXITED(dst)&&WEXITSTATUS(dst)==0&&lstat(pend,&pst)==0&&S_ISREG(pst.st_mode)&&pst.st_size==1843216&&rename(pend,cur)==0){
     atomic(run_dir,"smb-photo-status.txt",stbuf);
     char pmsg[128];snprintf(pmsg,sizeof pmsg,"SMB: %.80s\n",chosen[0]?chosen:"photo");
     atomic(run_dir,"photo-status.txt",pmsg);
     _exit(0);
    }
    unlink(pend);
    atomic(run_dir,"smb-photo-status.txt","SMB PHOTO ERROR: nie udało się zdekodować obrazu (JPG/PNG/PPM)\n");
    _exit(1);
   }
   unlink(rawp);
   atomic(run_dir,"smb-photo-status.txt",stbuf[0]?stbuf:"SMB PHOTO RETRY: błąd połączenia\n");
   _exit(rc>0?2:1);
  }
  smb_zero(pass,sizeof pass);
  _exit(1);
 }
 smb_zero(pass,sizeof pass);
 if(child<0)return -1;
 smb_photo_job=child;
 return 0;
}
static void radio_local_stop(void){
 if(radio_local_job>0){
  kill(radio_local_job,SIGTERM);
  int st=0;
  for(int i=0;i<15;i++){
   pid_t r=waitpid(radio_local_job,&st,WNOHANG);
   if(r==radio_local_job||r<0)break;
   usleep(20000);
  }
  if(waitpid(radio_local_job,&st,WNOHANG)==0){
   kill(radio_local_job,SIGKILL);
   while(waitpid(radio_local_job,&st,0)<0&&errno==EINTR){}
  }
  radio_local_job=0;
 }
 (void)atomic(run_dir,"radio-local-status.txt","Radio lokalne zatrzymane\n");
}
static int radio_parse_stream_url(const char *url,int *use_tls,char *host,size_t hcap,char *port,size_t pcap,char *uri,size_t ucap){
 if(!radio_url_ok(url))return 0;
 const char *p;
 if(!strncmp(url,"https://",8)){*use_tls=1;p=url+8;snprintf(port,pcap,"443");}
 else if(!strncmp(url,"http://",7)){*use_tls=0;p=url+7;snprintf(port,pcap,"80");}
 else return 0;
 const char *slash=strchr(p,'/');
 size_t auth_len=slash?(size_t)(slash-p):strlen(p);
 if(!auth_len||auth_len>=hcap)return 0;
 char auth[256];
 if(auth_len>=sizeof auth)return 0;
 memcpy(auth,p,auth_len);auth[auth_len]=0;
 char *colon=strrchr(auth,':');
 if(colon&&!strchr(colon,']')){
  *colon++=0;
  int pv=0;if(!number(colon,1,65535,&pv))return 0;
  snprintf(port,pcap,"%d",pv);
 }
 if(!auth[0]||strlen(auth)>=hcap)return 0;
 snprintf(host,hcap,"%s",auth);
 snprintf(uri,ucap,"%s",slash?slash:"/");
 return 1;
}
static int radio_stream_worker(const char *initial_url,int volume){
 char url[RADIO_M3U_URL_CAP];
 snprintf(url,sizeof url,"%.511s",initial_url);
 char program[PATH_MAX];
 if(test_mode){if(!path(program,sizeof program,run_dir,"pd10-media-mock"))return 1;}
 else snprintf(program,sizeof program,"/bin/pd10-media");
 int fd=-1,use_tls=0,tls_on=0,status=0;
 TLS t;
 memset(&t,0,sizeof t);
 char hdrbuf[4096],body0[4096];
 size_t hlen=0,blen=0;
 for(int hop=0;hop<4;hop++){
  char host[256],port[16],uri[RADIO_M3U_URL_CAP];
  if(!radio_parse_stream_url(url,&use_tls,host,sizeof host,port,sizeof port,uri,sizeof uri))return 1;
  fd=connect_host(host,port);
  if(fd<0)return 1;
  if(use_tls){
   if(tls_start(&t,fd,host,1)){close(fd);return 1;}
   tls_on=1;
  }
  char req[1200];
  int rn=snprintf(req,sizeof req,"GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: NanoHome-PD10\r\nIcy-MetaData: 0\r\nAccept: */*\r\nConnection: close\r\n\r\n",uri,host);
  if(rn<0||(size_t)rn>=sizeof req){if(tls_on)tls_end(&t);close(fd);return 1;}
  if(tls_on?tls_all(&t,req,(size_t)rn,1):send_all(fd,req,(size_t)rn)){
   if(tls_on)tls_end(&t);close(fd);return 1;
  }
  hlen=0;blen=0;char *end=NULL;
  while(hlen<sizeof hdrbuf-1){
   ssize_t n=tls_on?tls_read(&t,hdrbuf+hlen,sizeof hdrbuf-1-hlen):recv(fd,hdrbuf+hlen,sizeof hdrbuf-1-hlen,0);
   if(n<=0)break;
   hlen+=(size_t)n;hdrbuf[hlen]=0;
   end=strstr(hdrbuf,"\r\n\r\n");
   if(end)break;
  }
  if(!end||strncmp(hdrbuf,"HTTP/1.",7)||hlen<12||!isdigit((unsigned char)hdrbuf[9])||!isdigit((unsigned char)hdrbuf[10])||!isdigit((unsigned char)hdrbuf[11])){
   if(tls_on)tls_end(&t);close(fd);return 1;
  }
  status=(hdrbuf[9]-'0')*100+(hdrbuf[10]-'0')*10+(hdrbuf[11]-'0');
  size_t off=(size_t)(end-hdrbuf)+4;
  blen=hlen>off?hlen-off:0;
  if(blen>sizeof body0)blen=sizeof body0;
  if(blen)memcpy(body0,hdrbuf+off,blen);
  *end=0;
  if(status==301||status==302||status==303||status==307||status==308){
   char loc[RADIO_M3U_URL_CAP]="";
   if(hdr(hdrbuf,"Location",loc,sizeof loc)&&radio_url_ok(loc)){
    snprintf(url,sizeof url,"%s",loc);
    if(tls_on){tls_end(&t);tls_on=0;}
    close(fd);fd=-1;
    continue;
   }
   if(tls_on)tls_end(&t);close(fd);return 1;
  }
  break;
 }
 if(status<200||status>=300){
  char sb[128];snprintf(sb,sizeof sb,"HTTP=%d FAIL\n",status);
  (void)atomic(run_dir,"radio-local-status.txt",sb);
  if(tls_on)tls_end(&t);if(fd>=0)close(fd);return 1;
 }
 char ctype[64]="unknown";
 (void)hdr(hdrbuf,"Content-Type",ctype,sizeof ctype);
 for(char *q=ctype;*q;q++)if((unsigned char)*q<32||*q==';'){*q=0;break;}
 char rlog[PATH_MAX]="";
 (void)path(rlog,sizeof rlog,run_dir,"radio-local.log");
 int pfd[2];
 if(pipe(pfd)){if(tls_on)tls_end(&t);close(fd);return 1;}
 char volarg[8];snprintf(volarg,sizeof volarg,"%d",volume);
 pid_t media=fork();
 if(media<0){close(pfd[0]);close(pfd[1]);if(tls_on)tls_end(&t);close(fd);return 1;}
 if(!media){
  dup2(pfd[0],STDIN_FILENO);
  if(rlog[0]){
   int lf=open(rlog,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
   if(lf>=0){dup2(lf,STDOUT_FILENO);dup2(lf,STDERR_FILENO);close(lf);}
  }
  close(pfd[0]);close(pfd[1]);
  if(tls_on)tls_end(&t);
  close(fd);
  execl(program,program,"mp3-stream",volarg,(char*)NULL);
  _exit(127);
 }
 close(pfd[0]);
 {
  char sb[160];
  snprintf(sb,sizeof sb,"HTTP=%d CT=%.48s STREAMING\n",status,ctype[0]?ctype:"unknown");
  (void)atomic(run_dir,"radio-local-status.txt",sb);
 }
 if(blen){
  size_t sent=0;
  while(sent<blen){
   ssize_t w=write(pfd[1],body0+sent,blen-sent);
   if(w<0&&errno==EINTR)continue;
   if(w<=0)break;
   sent+=(size_t)w;
  }
 }
 char chunk[8192];
 for(;;){
  ssize_t n=tls_on?tls_read(&t,chunk,sizeof chunk):recv(fd,chunk,sizeof chunk,0);
  if(n<=0)break;
  size_t sent=0;
  while(sent<(size_t)n){
   ssize_t w=write(pfd[1],chunk+sent,(size_t)n-sent);
   if(w<0&&errno==EINTR)continue;
   if(w<=0){n=-1;break;}
   sent+=(size_t)w;
  }
  if(n<0)break;
 }
 close(pfd[1]);
 if(tls_on)tls_end(&t);
 close(fd);
 kill(media,SIGTERM);
 int mst=0;
 while(waitpid(media,&mst,0)<0&&errno==EINTR){}
 {
  int mrc=WIFEXITED(mst)?WEXITSTATUS(mst):WIFSIGNALED(mst)?128+WTERMSIG(mst):-1;
  char sb[160];
  snprintf(sb,sizeof sb,"HTTP=%d CT=%.48s MEDIA_RC=%d\n",status,ctype[0]?ctype:"unknown",mrc);
  (void)atomic(run_dir,"radio-local-status.txt",sb);
 }
 return 0;
}
static int radio_local_start(int listener,const char *url,int volume){
 if(!radio_url_ok(url))return -1;
 if(volume<0)volume=0;if(volume>100)volume=100;
 radio_local_stop();
 pid_t p=fork();
 if(p<0)return -1;
 if(!p){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  signal(SIGTERM,SIG_DFL);
  signal(SIGPIPE,SIG_IGN);
  _exit(radio_stream_worker(url,volume));
 }
 radio_local_job=p;
 (void)atomic(run_dir,"radio-local-status.txt","Łączenie ze stacją radiową...\n");
 return 0;
}static struct config alarm_config_pending,smb_config_pending;static char alarm_config_request_id[40],smb_config_request_id[40];static uint64_t smb_last_sig=0,smb_pending_sig=0;static time_t next_smb_upload=0;static int want_smb_upload=0;static int media_jobs=0,alarm_active=0,alarm_key=-1,alarm_cast_pending=0,alarm_remote_requested=0;static time_t snooze_at=0,alarm_retry_at=0;static int want_sync=1;static time_t mono_time(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return t.tv_sec;}
enum audio_test_kind { AUDIO_TEST_NONE, AUDIO_TEST_PCM, AUDIO_TEST_AMPLIFIER, AUDIO_TEST_PCM_LEFT, AUDIO_TEST_PCM_RIGHT, AUDIO_TEST_PCM_LATE, AUDIO_TEST_PCM_SETTLED, AUDIO_TEST_MATRIX, AUDIO_TEST_MP3, AUDIO_TEST_MIC };
static enum audio_test_kind test_tone_kind=AUDIO_TEST_NONE;
static int test_tone_preempted=0;
static const char *audio_test_name(enum audio_test_kind kind){
 return kind==AUDIO_TEST_PCM?"pcm":kind==AUDIO_TEST_PCM_LEFT?"pcm-left":kind==AUDIO_TEST_PCM_RIGHT?"pcm-right":kind==AUDIO_TEST_AMPLIFIER?"amplifier":kind==AUDIO_TEST_PCM_LATE?"pcm-src2-late":kind==AUDIO_TEST_PCM_SETTLED?"pcm-src2-settled":kind==AUDIO_TEST_MATRIX?"pcm-matrix":kind==AUDIO_TEST_MP3?"mp3-selftest":kind==AUDIO_TEST_MIC?"mic":"none";
}
static void audio_test_result(enum audio_test_kind kind,const char *state){
 char b[96];snprintf(b,sizeof b,"TEST=%s STATE=%s\n",audio_test_name(kind),state);atomic(run_dir,"audio-test-result.txt",b);
}
static int start_audio_command(int listener,const char*program,const char*command,const char*argument,const char*argument2,pid_t*slot,const char*logname){
 if(*slot>0)return 0;char log[PATH_MAX];if(!path(log,sizeof log,run_dir,logname))return -1;
 pid_t p=fork();if(!p){if(listener>=0)close(listener);if(active_client>=0)close(active_client);int out=open(log,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);if(out>=0){dup2(out,STDOUT_FILENO);dup2(out,STDERR_FILENO);close(out);}if(argument2)execl(program,program,command,argument,argument2,(char*)NULL);else if(argument)execl(program,program,command,argument,(char*)NULL);else execl(program,program,command,(char*)NULL);_exit(127);}
 if(p<0)return -1;*slot=p;return 0;
}
static int start_pcm_command(int listener,const char*command,const char*argument,const char*argument2,pid_t*slot,const char*logname){
 char program[PATH_MAX];if(test_mode){if(!path(program,sizeof program,run_dir,"pd10-media-mock"))return -1;}else snprintf(program,sizeof program,"/bin/pd10-media");
 return start_audio_command(listener,program,command,argument,argument2,slot,logname);
}
static int start_amplifier_test(int listener){
 char program[PATH_MAX];if(test_mode){if(!path(program,sizeof program,run_dir,"pd10-audio-control-mock"))return -1;}else snprintf(program,sizeof program,"/usr/bin/pd10-audio-control");
 return start_audio_command(listener,program,"tone",NULL,NULL,&test_tone_job,"audio-hardware-test.txt");
}
static int start_pcm_tone(int listener,const char*command,const char*volume,pid_t*slot,const char*logname){return start_pcm_command(listener,command,volume,NULL,slot,logname);}
static void stop_alarm_tone(void){if(alarm_tone_job>0)kill(alarm_tone_job,SIGTERM);}
static void alarm_pcm_priority(int on){char p[PATH_MAX];if(on){(void)atomic(run_dir,"alarm-pcm-priority","1\n");}else if(path(p,sizeof p,run_dir,"alarm-pcm-priority")){(void)unlink(p);}}
/* A Cast acknowledgement is not proof of audible output. Keep local alarm
 * active until explicitly dismissed; the Cast source is only supplemental. */
static void start_alarm_tone(int listener){
 if(!alarm_active||alarm_tone_job>0)return;
 alarm_retry_at=mono_time()+5;
 if(test_tone_job>0){test_tone_preempted=1;kill(test_tone_job,SIGTERM);}
 char volume[4];snprintf(volume,sizeof volume,"%d",cfg.volume);
 if(cfg.source==3&&current_track()==cfg.track){
  char mp3[PATH_MAX];struct stat st;
  if(path(mp3,sizeof mp3,cache_dir,"music.mp3")&&!lstat(mp3,&st)&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=MAXMP3&&
     !start_pcm_command(listener,"alarm-mp3",volume,mp3,&alarm_tone_job,"alarm-audio.txt")){
   atomic(run_dir,"alarm-audio-status.txt","Offline SD MP3 alarm requested; audibility unverified\n");return;
  }
 }
 if(start_pcm_tone(listener,"alarm-tone",volume,&alarm_tone_job,"alarm-audio.txt"))
  atomic(run_dir,"alarm-audio-status.txt","Built-in alarm tone could not start; retrying\n");
 else atomic(run_dir,"alarm-audio-status.txt","Built-in alarm tone requested; audibility unverified\n");
}
static void music_message(const char*s){(void)atomic(run_dir,"music-status.txt",s);}
#include "music-native.h"
static void spotify_clear_pending(void){memset(spotify_state,0,sizeof spotify_state);memset(spotify_verifier,0,sizeof spotify_verifier);memset(spotify_auth_url,0,sizeof spotify_auth_url);spotify_pending_until=0;}
static int spotify_start_worker(int listener,const char*action,const char*callback){
 if(spotify_job>0)return -1;
 if(atomic(run_dir,"spotify-worker.txt","RUNNING\n"))return -1;
 spotify_message("Spotify request running; refresh the panel for the result.");
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);if(active_client>=0)close(active_client);
  signal(SIGALRM,SIG_DFL);alarm(40);int rc;
  if(!strcmp(action,"spotify_callback")){
   rc=spotify_exchange_callback(callback?callback:"");
   /* The exchange publishes the specific, secret-free result. */
  }else rc=!strcmp(action,"native_music")?music_native_execute():spotify_action(action);
  _exit(rc?1:0);
 }
 if(child<0){spotify_message("Spotify worker could not start.");music_message("Spotify request could not start.\n");if(music_job.active)music_response(music_job.id,"FAILED");atomic(run_dir,"spotify-worker.txt","FAILED\n");return -1;}
 spotify_job=child;music_message("Spotify request running; controls remain available.\n");
 /* The child inherited the verifier; the parent must reject replays now. */
 if(!strcmp(action,"spotify_callback"))spotify_clear_pending();
 return 0;
}
static void smb_settings_response(const char*id,const char*result){
 char body[112];
 if(alarm_action_token(id)){
  snprintf(body,sizeof body,"PD10SMB 2 %.39s %.32s\n",id,result);
  (void)atomic(run_dir,"smb-settings-response.txt",body);
 }
}
static int smb_auto_allowed(void){
 if(!cfg.smb_enabled||!cfg.smb_share[0]||!myip[0])return 0;
 if(test_mode&&strncmp(cfg.smb_share,"\\\\127.0.0.1",11))return 0;
 return 1;
}
static void smb_upload_sd_backlog(const char*pass){
 DIR*d=opendir("/mnt/logcard/PD10-Logs");
 if(!d)return;
 char cur_tag[16];
 smb_boot_tag(run_dir,cur_tag);
 struct dirent*de;
 int done=0;
 while(done<3&&(de=readdir(d))!=NULL){
  if(strncmp(de->d_name,"boot-",5)!=0||strlen(de->d_name)!=13)continue;
  const char*tag=de->d_name+5;
  if(!strcmp(tag,cur_tag))continue;
  char mark_name[48],mark[PATH_MAX],bdir[128],st[384];
  snprintf(mark_name,sizeof mark_name,".smb-synced-%.13s",de->d_name);
  if(!path(mark,sizeof mark,run_dir,mark_name))continue;
  struct stat sb;
  if(stat(mark,&sb)==0)continue;
  snprintf(bdir,sizeof bdir,"/mnt/logcard/PD10-Logs/%.13s",de->d_name);
  if(stat(bdir,&sb)!=0||!S_ISDIR(sb.st_mode))continue;
  if(smb_upload_logs_from(bdir,run_dir,tag,myip,cfg.smb_share,cfg.smb_user,pass,st,sizeof st,NULL)==0){
   (void)atomic(run_dir,mark_name,"1\n");
   done++;
  }
 }
 closedir(d);
}
static int smb_start_upload(int listener,int manual){
 if(smb_upload_job>0)return -1;
 if(!myip[0]){atomic(run_dir,"smb-log-status.txt","SMB LOGS IDLE: waiting for Wi-Fi\n");return -1;}
 if(!cfg.smb_share[0]){atomic(run_dir,"smb-log-status.txt","SMB LOGS OFF: share path empty\n");return -1;}
 int nfiles=0;
 uint64_t sig=smb_logs_signature(run_dir,&nfiles);
 if(!manual&&(!nfiles||sig==smb_last_sig)){next_smb_upload=mono_time()+30;return 0;}
 smb_pending_sig=sig;
 char running[320];
 snprintf(running,sizeof running,"SMB LOGS RUNNING: uploading to %.255s\n",cfg.smb_share);
 (void)atomic(run_dir,"smb-log-status.txt",running);
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);if(active_client>=0)close(active_client);
  signal(SIGALRM,SIG_DFL);alarm(90);
  char pass[129]="",st[384]="";
  (void)smb_pass_load(pass,sizeof pass);
  int rc=smb_upload_logs(run_dir,myip,cfg.smb_share,cfg.smb_user,pass,st,sizeof st,NULL);
  if(rc==0)smb_upload_sd_backlog(pass);
  smb_zero(pass,sizeof pass);
  (void)atomic(run_dir,"smb-log-status.txt",st);
  _exit(rc?1:0);
 }
 if(child<0){atomic(run_dir,"smb-log-status.txt","SMB LOGS RETRY: upload worker could not start\n");next_smb_upload=mono_time()+30;return -1;}
 smb_upload_job=child;
 return 0;
}
static void ota_action_response(const char*id,const char*result){
 char body[96];
 snprintf(body,sizeof body,"PD10OTA 1 %s %s\n",id&&*id?id:"-",result);
 (void)atomic(run_dir,"ota-response.txt",body);
}
static int ota_start_worker(int listener,int mode){
 if(ota_job>0)return -2;
 if(!myip[0]){atomic(run_dir,"ota-status.txt","OTA OFFLINE: connect Wi-Fi first\n");return -1;}
 atomic(run_dir,"ota-status.txt",
  mode==7?"OTA FULL RUNNING: pobieranie BOOTIMG + SYSTEM z SMB LAN...\n":
  mode==6?"OTA FULL RUNNING: pobieranie BOOTIMG + SYSTEM z GitHub...\n":
  mode==5?"OTA RECOVERY RUNNING: verifying eMMC and fetching SMB LAN recovery.img...\n":
  mode==4?"OTA RUNNING: downloading and verifying SMB LAN Delta-OTA bundle...\n":
  mode==3?"OTA RUNNING: checking SMB LAN OTA manifest...\n":
  mode==2?"OTA RECOVERY RUNNING: verifying eMMC and fetching GitHub recovery.img...\n":
  mode==1?"OTA RUNNING: downloading and verifying GitHub bundle...\n":
          "OTA RUNNING: checking GitHub manifest...\n");
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  alarm((mode==6||mode==7)?2400:(mode==2||mode==5)?1800:90);
  const char *base=test_mode?getenv("PD10_OTA_TEST_URL"):NULL;
  const char *root=test_mode?getenv("PD10_OTA_TEST_ROOT"):NULL;
  const char *persist=test_mode?getenv("PD10_OTA_TEST_PERSIST"):"/var/lib/pd10-ota";
  const char *dev=test_mode?getenv("PD10_OTA_TEST_EMMC_DEV"):NULL;
  const char *lay=test_mode?getenv("PD10_OTA_TEST_EMMC_LAYOUT"):NULL;
  const char *unl=test_mode?getenv("PD10_OTA_TEST_EMMC_UNLOCK"):NULL;
  char st[256]="";
  int rc;
  if(mode==6){
   rc=ota_flash_full_system(run_dir,base,test_mode,dev,lay,unl,st,sizeof st);
  }else if(mode==7){
   char pass[129]="";
   (void)smb_pass_load(pass,sizeof pass);
   const char *unc=cfg.smb_ota_share[0]?cfg.smb_ota_share:SMB_DEFAULT_OTA_SHARE;
   rc=ota_smb_flash_full_system(run_dir,myip,unc,cfg.smb_user,pass,dev,lay,unl,st,sizeof st);
   smb_zero(pass,sizeof pass);
  }else if(mode>=3){
   char pass[129]="";
   (void)smb_pass_load(pass,sizeof pass);
   const char *unc=cfg.smb_ota_share[0]?cfg.smb_ota_share:SMB_DEFAULT_OTA_SHARE;
   if(mode==5){
    rc=ota_smb_flash_recovery(run_dir,myip,unc,cfg.smb_user,pass,dev,lay,unl,st,sizeof st);
   }else{
    rc=ota_smb_run(run_dir,root,persist,myip,unc,cfg.smb_user,pass,mode==4?1:0,test_mode,st,sizeof st);
   }
   smb_zero(pass,sizeof pass);
  }else if(mode==2){
   rc=ota_flash_recovery(run_dir,base,test_mode,dev,lay,unl,st,sizeof st);
  }else{
   rc=ota_github_run(run_dir,root,base,mode,test_mode,test_mode,st,sizeof st);
  }
  atomic(run_dir,"ota-status.txt",st[0]?st:(rc==0?"OTA OK\n":"OTA FAIL\n"));
  _exit(rc==0?0:1);
 }
 if(child<0){atomic(run_dir,"ota-status.txt","OTA FAIL: worker could not start\n");return -1;}
 ota_job=child;ota_job_apply=mode;
 return 0;
}
static int ha_http_exchange(const char *host,const char *port,const char *http,char *resp,size_t resp_cap,int *http_code,size_t *out_len){
 if(out_len)*out_len=0;
 int fd=connect_host(host,port);if(fd<0)return -1;
 size_t len=strlen(http),sent=0;
 while(sent<len){ssize_t w=send(fd,http+sent,len-sent,0);if(w<=0){close(fd);return -2;}sent+=(size_t)w;}
 size_t tot=0;ssize_t n;
 while(tot+1<resp_cap&&(n=recv(fd,resp+tot,resp_cap-1-tot,0))>0)tot+=(size_t)n;
 resp[tot]=0;close(fd);
 if(tot==0)return -3;
 if(out_len)*out_len=tot;
 *http_code=ha_parse_http_status(resp);
 return 0;
}
static int ha_decode_camera_frame(const char *jpg_data,size_t jpg_len){
 char jpg_path[PATH_MAX],ppm_path[PATH_MAX];
 if(!path(jpg_path,sizeof jpg_path,run_dir,"ha-cam.jpg")||!path(ppm_path,sizeof ppm_path,run_dir,"ha-cam.ppm"))return -1;
 int fd=open(jpg_path,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
 if(fd<0)return -1;
 size_t off=0;
 while(off<jpg_len){
  ssize_t w=write(fd,jpg_data+off,jpg_len-off);
  if(w<=0){close(fd);unlink(jpg_path);return -1;}
  off+=(size_t)w;
 }
 close(fd);
 pid_t pid=fork();
 if(pid==0){
  alarm(10);
  execl("/bin/pd10-media","pd10-media","photo",jpg_path,ppm_path,(char*)NULL);
  _exit(127);
 }
 int ok=0;
 if(pid>0){
  int st=0;
  while(waitpid(pid,&st,0)<0&&errno==EINTR){}
  ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;
 }
 unlink(jpg_path);
 return ok?0:-1;
}
static void ha_worker_run(const char *cmd,const char *req_host,const char *req_port,const char *ent){
 char host[96]="pliki",port[12]="8123",tok[256]="",status_msg[256];
 if(req_host&&ha_host_ok(req_host)&&strcmp(req_host,"default"))snprintf(host,sizeof host,"%.95s",req_host);
 else if(cfg.ha_host[0]&&ha_host_ok(cfg.ha_host))snprintf(host,sizeof host,"%.95s",cfg.ha_host);
 if(req_port&&req_port[0]&&strcmp(req_port,"default"))snprintf(port,sizeof port,"%.8s",req_port);
 else snprintf(port,sizeof port,"%d",cfg.ha_port>0?cfg.ha_port:8123);
 if(!ha_token_load(tok,sizeof tok)){
  if(read_bounded(run_dir,"ha-token.txt",tok,sizeof tok)>0){
   size_t tl=strlen(tok);while(tl&&(tok[tl-1]=='\n'||tok[tl-1]=='\r'))tok[--tl]=0;
   if(!ha_token_ok(tok))tok[0]=0;
  }
 }
 char http[1536];
 if(ha_build_http_req(cmd,host,port,tok,ent,http,sizeof http)<0){
  smb_zero(tok,sizeof tok);
  atomic(run_dir,"ha-status.txt","Błąd parametrów żądania HA\n");
  return;
 }
 int is_cam=!strcmp(cmd,"camera")&&ent&&ha_entity_ok(ent);
 if(!strcmp(cmd,"camera-stream")&&ent&&ha_entity_ok(ent)&&!strncmp(ent,"camera.",7)){
  char url[512],auth_hdr[384]="";
  snprintf(url,sizeof url,"http://%.95s:%.8s/api/camera_proxy_stream/%.63s",host,port,ent);
  if(tok[0])snprintf(auth_hdr,sizeof auth_hdr,"Authorization: Bearer %.255s",tok);
  int mrc=media_hub_request_play(run_dir,"ha","mjpeg",url,ent,auth_hdr[0]?auth_hdr:NULL);
  smb_zero(auth_hdr,sizeof auth_hdr);
  smb_zero(tok,sizeof tok);
  if(mrc==0){
   snprintf(status_msg,sizeof status_msg,"Strumień kamery %.63s uruchomiony (vcodec)\n",ent);
   atomic(run_dir,"ha-status.txt",status_msg);
  }else{
   atomic(run_dir,"ha-status.txt","Błąd uruchomienia strumienia kamery HA\n");
  }
  return;
 }
 size_t rcap=is_cam?2097152U:262144U;
 char *resp=malloc(rcap);
 if(!resp){smb_zero(tok,sizeof tok);atomic(run_dir,"ha-status.txt","Brak pamięci dla odpowiedzi HA\n");return;}
 int code=0;size_t rlen=0;
 int rc=ha_http_exchange(host,port,http,resp,rcap,&code,&rlen);
 if(rc==-1){
  snprintf(status_msg,sizeof status_msg,"Błąd DNS/TCP: brak połączenia z %.64s:%.8s (sprawdź IP lub Wi-Fi)\n",host,port);
  atomic(run_dir,"ha-status.txt",status_msg);
  free(resp);smb_zero(tok,sizeof tok);return;
 }
 if(rc<0||code==0){
  snprintf(status_msg,sizeof status_msg,"Błąd odpowiedzi z %.64s:%.8s (timeout lub pusty wynik)\n",host,port);
  atomic(run_dir,"ha-status.txt",status_msg);
  free(resp);smb_zero(tok,sizeof tok);return;
 }
 if(code==401){
  atomic(run_dir,"ha-status.txt","HTTP 401 — brak/błędny token HA (ustaw w panelu WWW lub na SD)\n");
  free(resp);smb_zero(tok,sizeof tok);return;
 }
 if(code<200||code>=300){
  snprintf(status_msg,sizeof status_msg,"Błąd HTTP %d z %.64s:%.8s\n",code,host,port);
  atomic(run_dir,"ha-status.txt",status_msg);
  free(resp);smb_zero(tok,sizeof tok);return;
 }
 if(is_cam){
  const char *sep=NULL;
  for(size_t i=0;i+3<rlen;i++){
   if(resp[i]=='\r'&&resp[i+1]=='\n'&&resp[i+2]=='\r'&&resp[i+3]=='\n'){sep=resp+i+4;break;}
  }
  if(!sep||sep>=resp+rlen){
   atomic(run_dir,"ha-status.txt","Błąd kamery: pusta klatka HTTP\n");
  }else if(ha_decode_camera_frame(sep,(size_t)((resp+rlen)-sep))==0){
   snprintf(status_msg,sizeof status_msg,"Kamera %.63s: obraz zaktualizowany\n",ent);
   atomic(run_dir,"ha-status.txt",status_msg);
  }else{
   snprintf(status_msg,sizeof status_msg,"Błąd dekodowania klatki z %.63s (oczekiwany JPEG/PNG)\n",ent);
   atomic(run_dir,"ha-status.txt",status_msg);
  }
 }else if(!strcmp(cmd,"toggle")&&ent&&ha_entity_ok(ent)){
  snprintf(status_msg,sizeof status_msg,"OK: przełączono %.63s\n",ent);
  atomic(run_dir,"ha-status.txt",status_msg);
  /* Immediately pull fresh states after toggle so UI reflects actual HA state. */
  if(ha_build_http_req("refresh",host,port,tok,"",http,sizeof http)>0){
   int code2=0;size_t rlen2=0;
   if(ha_http_exchange(host,port,http,resp,rcap,&code2,&rlen2)==0&&code2>=200&&code2<300){
    char out[2560];int cnt=ha_parse_states(resp,out,sizeof out);
    if(cnt>0)atomic(run_dir,"ha-states.txt",out);
   }
  }
 }else{
  char out[2560];int cnt=ha_parse_states(resp,out,sizeof out);
  if(cnt>0){
   atomic(run_dir,"ha-states.txt",out);
   snprintf(status_msg,sizeof status_msg,"Połączono z %.64s:%.8s (%d encji)\n",host,port,cnt);
  }else{
   snprintf(status_msg,sizeof status_msg,"Połączono z %.64s:%.8s, brak encji camera/light/switch/sensor\n",host,port);
  }
  atomic(run_dir,"ha-status.txt",status_msg);
 }
 free(resp);smb_zero(tok,sizeof tok);
}
static int ha_start_worker(int listener,const char *cmd,const char *host,const char *port,const char *ent){
 if(ha_job>0)return -1;
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  alarm(15);
  ha_worker_run(cmd,host,port,ent);
  _exit(0);
 }
 if(child<0)return -1;
 ha_job=child;
 return 0;
}
static char *next_ipc_line(char **cursor){
 if(!cursor||!*cursor||!**cursor)return NULL;
 char *s=*cursor,*nl=strchr(s,'\n');
 if(nl){*nl=0;*cursor=nl+1;}else *cursor=s+strlen(s);
 size_t n=strlen(s);
 while(n&&s[n-1]=='\r')s[--n]=0;
 return s;
}
static void ha_poll_requests(int listener){
 if(ha_job>0)return;
 char req[512];
 if(read_bounded(run_dir,"ha-request.txt",req,sizeof req)<=0)return;
 char rpath[PATH_MAX];if(path(rpath,sizeof rpath,run_dir,"ha-request.txt"))unlink(rpath);
 char *cur=req,*cmd=next_ipc_line(&cur),*host=next_ipc_line(&cur),*port=next_ipc_line(&cur),*ent=next_ipc_line(&cur);
 if(!cmd||!*cmd)return;
 (void)ha_start_worker(listener,cmd,host,port,ent);
}

/* Worker-local diagnostic for SMB. No free-form server text, token or URL. */
static char yt_play_diag[160];
static void yt_write_status(const char *status_line,const char *title_line){
 char buf[544];
 if(title_line&&title_line[0])snprintf(buf,sizeof buf,"%.180s\n%.180s\n",status_line,title_line);
 else snprintf(buf,sizeof buf,"%.180s\n",status_line);
 if(yt_play_diag[0]){
  size_t used=strlen(buf);
  snprintf(buf+used,sizeof buf-used,"%s%s\n",title_line&&title_line[0]?"":"\n",yt_play_diag);
 }
 (void)atomic(run_dir,"yt-status.txt",buf);
}
/* Only protocol error identifiers from this list may reach UI or SMB. */
static const char *yt_oauth_error(const char *json){
 static const char *const names[]={
  "authorization_pending","slow_down","access_denied","expired_token","invalid_grant",
  "invalid_client","unauthorized_client","invalid_request","unsupported_grant_type",
  "temporarily_unavailable","server_error","rate_limit_exceeded","invalid_scope"
 };
 char name[48];
 if(yt_json_str(json,json+strlen(json),"error",name,sizeof name,1)){
  for(size_t i=0;i<sizeof names/sizeof *names;i++)
   if(!strcmp(name,names[i]))return names[i];
 }
 return "";
}

/* Decode both success and error bodies. Public player responses may have
 * large tails, so retain a bounded prefix. Do not copy upstream messages. */
static int yt_http_prefix_decode(char *raw,size_t used,char *out,size_t cap,char *diag,size_t dc){
 out[0]=0;
 char *hdr_end=strstr(raw,"\r\n\r\n");
 if(used<12||!hdr_end||strncmp(raw,"HTTP/1.",7)||raw[8]!=' '||
    !isdigit((unsigned char)raw[9])||!isdigit((unsigned char)raw[10])||
    !isdigit((unsigned char)raw[11])){
  if(diag&&dc)snprintf(diag,dc,"Błędna odpowiedź HTTP");
  return -1;
 }
 int code=(raw[9]-'0')*100+(raw[10]-'0')*10+(raw[11]-'0');
 *hdr_end=0;
 int chunked=strcasestr(raw,"\r\nTransfer-Encoding:")&&strcasestr(raw,"chunked");
 char *data=hdr_end+4;
 size_t rem=used-(size_t)(data-raw),written=0;
 if(chunked){
  while(rem&&written<cap-1){
   char *e=memmem(data,rem,"\r\n",2);
   if(!e||e-data>12)break;
   char size[16];
   memcpy(size,data,(size_t)(e-data));size[e-data]=0;
   char *end=NULL;
   errno=0;
   unsigned long n=strtoul(size,&end,16);
   if(errno||end==size||(*end&&*end!=';')||!n)break;
   size_t skip=(size_t)(e-data)+2;
   data+=skip;rem-=skip;
   size_t take=n<rem?n:rem;
   if(take>cap-1-written)take=cap-1-written;
   memcpy(out+written,data,take);written+=take;
   if(n>rem||rem-n<2||data[n]!='\r'||data[n+1]!='\n')break;
   data+=n+2;rem-=n+2;
  }
 }else{
  written=rem<cap-1?rem:cap-1;
  memcpy(out,data,written);
 }
 out[written]=0;
 if(code>=200&&code<300&&written)return (int)written;
 if(diag&&dc){
  const char *err=yt_oauth_error(out);
  if(*err)snprintf(diag,dc,"HTTP %d (%s)",code,err);
  else snprintf(diag,dc,"HTTP %d",code);
 }
 return -1;
}
/* Bounded verified-TLS HTTPS request that decodes up to cap-1 bytes of JSON
 * (handling chunked prefixes cleanly so large YouTube Innertube responses never fail). */
static int https_yt_prefix(const char *host,const char *uri,const char *ua,const char *extra_hdrs,const char *body,char *out,size_t cap,char *diag,size_t diag_cap){
 if(diag&&diag_cap)diag[0]=0;
 if(!host||!uri||*uri!='/'||!out||cap<64||
    (!body&&(strcmp(host,"www.youtube.com")||strcmp(uri,"/tv")||extra_hdrs))){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"bad args");
  return -1;
 }
 out[0]=0;
 int fd=connect_host(host,"443");
 if(fd<0){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"DNS/TCP failed (%s)",host);
  return -1;
 }
 sock_timeout(fd,12);
 TLS t;
 if(tls_start(&t,fd,host,1)){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"TLS err=%d vfy=0x%x",tls_last_err,tls_last_verify);
  close(fd);return -1;
 }
 char req[6144];size_t blen=body?strlen(body):0;
 const char *ct=(extra_hdrs&&strcasestr(extra_hdrs,"Content-Type:"))?"":"Content-Type: application/json\r\n";
 int rn;
 if(!body)rn=snprintf(req,sizeof req,"GET /tv HTTP/1.1\r\nHost: www.youtube.com\r\nUser-Agent: %s\r\nAccept: text/html\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",ua);
 else rn=snprintf(req,sizeof req,"POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: %s\r\n%sAccept: application/json\r\nAccept-Encoding: identity\r\n%sContent-Length: %zu\r\nConnection: close\r\n\r\n%s",uri,host,ua&&*ua?ua:"Mozilla/5.0",extra_hdrs?extra_hdrs:"",ct,blen,body);
 size_t rmax=cap+16384U,used=0;
 char *raw=malloc(rmax+1U);
 int ret=-1,last_r=0;
 if(!raw||rn<0||(size_t)rn>=sizeof req||tls_all(&t,req,(size_t)rn,1)){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"TLS write/oom failed");
  goto done;
 }
 while(used<rmax){
  int r=tls_read(&t,raw+used,rmax-used);
  last_r=r;
  if(r<=0)break;
  used+=(size_t)r;
 }
 raw[used]=0;
 if(used<12){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"TLS empty read (used=%zu r=%d)",used,last_r);
  goto done;
 }
 ret=yt_http_prefix_decode(raw,used,out,cap,diag,diag_cap);
done:
 if(raw)free(raw);
 tls_end(&t);close(fd);
 return ret;
}
static int https_post_prefix(const char *host,const char *uri,const char *ua,const char *body,char *out,size_t cap,char *diag,size_t diag_cap){
 return https_yt_prefix(host,uri,ua,"",body,out,cap,diag,diag_cap);
}
static void yt_fetch_thumb_slot(const char *vid,int slot){
 if(!vid||strlen(vid)!=11)return;
 char uri[64];
 size_t cap=262144U;
 char *jpg=malloc(cap);if(!jpg)return;
 int code=0,n=-1;
 if(slot<0){
  snprintf(uri,sizeof uri,"/vi/%.11s/maxresdefault.jpg",vid);
  n=https_request("i.ytimg.com","GET",uri,NULL,"image/jpeg","",jpg,cap,&code);
 }
 if(n<=100||code!=200){
  snprintf(uri,sizeof uri,"/vi/%.11s/mqdefault.jpg",vid);
  code=0;
  n=https_request("i.ytimg.com","GET",uri,NULL,"image/jpeg","",jpg,cap,&code);
 }
 if(n>100&&code==200){
  char jname[32],pname[32],tname[40],jpath[PATH_MAX],ppath[PATH_MAX],tpath[PATH_MAX];
  if(slot>=0&&slot<YT_MAX_RESULTS){
   snprintf(jname,sizeof jname,"yt-thumb-%d.jpg",slot);
   snprintf(pname,sizeof pname,"yt-thumb-%d.ppm",slot);
   snprintf(tname,sizeof tname,"yt-thumb-%d.tmp",slot);
  }else{
   snprintf(jname,sizeof jname,"yt-thumb.jpg");
   snprintf(pname,sizeof pname,"yt-thumb.ppm");
   snprintf(tname,sizeof tname,"yt-thumb.tmp");
  }
  if(path(jpath,sizeof jpath,run_dir,jname)&&path(ppath,sizeof ppath,run_dir,pname)&&path(tpath,sizeof tpath,run_dir,tname)){
   int fd=open(jpath,O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);
   if(fd>=0){
    size_t off=0;int w_ok=1;
    while(off<(size_t)n){ssize_t w=write(fd,jpg+off,(size_t)n-off);if(w<=0){w_ok=0;break;}off+=(size_t)w;}
    close(fd);
    if(w_ok){
     pid_t pid=fork();
     if(pid==0){alarm(5);execl("/bin/pd10-media","pd10-media","photo",jpath,tpath,(char*)NULL);_exit(127);}
     if(pid>0){
      int st=0;while(waitpid(pid,&st,0)<0&&errno==EINTR){}
      if(WIFEXITED(st)&&WEXITSTATUS(st)==0)(void)rename(tpath,ppath);
      else (void)unlink(tpath);
     }
    }
    unlink(jpath);
   }
  }
 }
 free(jpg);
}
static int yt_search_api(const char *query,char *out_lines,size_t out_cap,char *fid,size_t fid_cap,char *ftitle,size_t ftitle_cap,char *diag,size_t diag_cap){
 if(diag&&diag_cap)diag[0]=0;
 char qesc[256];
 if(!yt_json_escape(query,qesc,sizeof qesc)){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"pusta fraza");
  return 0;
 }
 size_t jcap=196608U;
 char *json=malloc(jcap);if(!json){
  if(diag&&diag_cap)snprintf(diag,diag_cap,"brak pamięci");
  return 0;
 }
 int cnt=0;
 /* 1. Primary: Direct YouTube Innertube API with videos-only filter ("params":"EgIQAQ%3D%3D"). */
 {
  char body[640],pdiag[128]="";
  snprintf(body,sizeof body,"{\"context\":{\"client\":{\"clientName\":\"WEB\",\"clientVersion\":\"2.20250101.00.00\",\"hl\":\"pl\",\"gl\":\"PL\"}},\"query\":\"%.240s\",\"params\":\"EgIQAQ%%3D%%3D\"}",qesc);
  int got=https_post_prefix("www.youtube.com","/youtubei/v1/search?prettyPrint=false","Mozilla/5.0",body,json,jcap,pdiag,sizeof pdiag);
  if(got>0){
   cnt=yt_parse_search_json(json,out_lines,out_cap,fid,fid_cap,ftitle,ftitle_cap);
   if(cnt==0&&diag&&diag_cap)snprintf(diag,diag_cap,"HTTP 200 (%d B), 0 filmów",got);
  }else if(diag&&diag_cap){
   snprintf(diag,diag_cap,"%.120s",pdiag[0]?pdiag:"błąd Innertube");
  }
 }
 /* 2. Fallback: public Invidious / Piped instances. */
 if(cnt==0){
  static const struct{const char *host;int piped;} backends[]={
   {"inv.nadeko.net",0},
   {"invidious.nerdvpn.de",0},
   {"yewtu.be",0},
   {"pipedapi.kavin.rocks",1},
  };
  char enc[256];
  if(yt_url_encode(query,enc,sizeof enc)){
   for(size_t i=0;i<sizeof backends/sizeof *backends;i++){
    char uri[384];
    if(backends[i].piped)snprintf(uri,sizeof uri,"/search?q=%.255s&filter=videos",enc);
    else snprintf(uri,sizeof uri,"/api/v1/search?q=%.255s&type=video",enc);
    if(https_get(backends[i].host,uri,json,131072U)>0){
     cnt=yt_parse_search_json(json,out_lines,out_cap,fid,fid_cap,ftitle,ftitle_cap);
     if(cnt>0)break;
    }
   }
  }
 }
 free(json);
 return cnt;
}
static int yt_oauth_save(const char *data){
 char parent[PATH_MAX];snprintf(parent,sizeof parent,"%s",yt_oauth_file);
 char *q=strrchr(parent,'/');if(!q||!data||!*data)return -1;*q++=0;
 return settings_atomic(parent,q,data);
}
/* RAM is newer when the persistent settings directory was read-only. Read
 * complete bounded lines, never a partial token or a symlink target. */
struct yt_session {
 char access[1024], refresh[1024], client[160], secret[160];
 int google;
};
static int yt_field(char *dst,size_t cap,const char *src){
 size_t n=strlen(src);
 if(!n||n>=cap)return 0;
 for(size_t i=0;i<n;i++){
  unsigned char c=(unsigned char)src[i];
  if(c<=32||c>=127||c=='"'||c=='\\')return 0;
 }
 memcpy(dst,src,n+1);
 return 1;
}
static void yt_session_load(struct yt_session *s){
 char buf[4097],parent[PATH_MAX];
 memset(s,0,sizeof *s);
 int n=read_bounded(run_dir,"yt-oauth.conf",buf,sizeof buf);
 if(n<0){
  snprintf(parent,sizeof parent,"%s",yt_oauth_file);
  char *base=strrchr(parent,'/');
  if(base){*base++=0;n=read_bounded(parent,base,buf,sizeof buf);}
 }
 if(n<0&&!test_mode)n=read_bounded("/etc/pd10","yt-oauth.conf",buf,sizeof buf);
 if(n<=0||memchr(buf,0,(size_t)n))return;
 char *save=NULL;
 for(char *p=strtok_r(buf,"\r\n",&save);p;p=strtok_r(NULL,"\r\n",&save)){
  if(!strncmp(p,"client_id=",10)){
   if(!yt_field(s->client,sizeof s->client,p+10)){memset(s,0,sizeof *s);break;}
  }else if(!strncmp(p,"client_secret=",14))yt_field(s->secret,sizeof s->secret,p+14);
  else if(!strncmp(p,"access_token=",13))yt_field(s->access,sizeof s->access,p+13);
  else if(!strncmp(p,"refresh_token=",14))yt_field(s->refresh,sizeof s->refresh,p+14);
  else if(!strcmp(p,"provider=google"))s->google=1;
 }
 if(s->client[0])s->google=1;
 smb_zero(buf,sizeof buf);
}
static int yt_session_store(const struct yt_session *s){
 char buf[2560],rp[PATH_MAX];
 int n=snprintf(buf,sizeof buf,"provider=%s\n%s%s%s%s%s%saccess_token=%s\nrefresh_token=%s\n",
   s->google?"google":"youtube",s->client[0]?"client_id=":"",s->client,s->client[0]?"\n":"",
   s->client[0]?"client_secret=":"",s->client[0]?s->secret:"",s->client[0]?"\n":"",
   s->access,s->refresh);
 if(n<=0||(size_t)n>=sizeof buf)return -1;
 int rc=yt_oauth_save(buf);
 if(rc==0){
  if(path(rp,sizeof rp,run_dir,"yt-oauth.conf"))unlink(rp);
 }else rc=atomic(run_dir,"yt-oauth.conf",buf)==0?1:-1;
 smb_zero(buf,sizeof buf);
 return rc;
}
static int yt_oauth_json_str(const char *json,const char *key,char *out,size_t cap){
 char pat[64];
 snprintf(pat,sizeof pat,"\"%s\"",key);
 const char *p=strstr(json,pat);
 if(!p)return 0;
 p+=strlen(pat);
 while(isspace((unsigned char)*p))p++;
 if(*p++!=':')return 0;
 while(isspace((unsigned char)*p))p++;
 if(*p++!='"')return 0;
 const char *end=strchr(p,'"');
 if(!end||end==p||(size_t)(end-p)>=cap)return 0;
 size_t n=(size_t)(end-p);
 for(size_t i=0;i<n;i++)if((unsigned char)p[i]<=32||p[i]=='\\'||(unsigned char)p[i]>=127)return 0;
 memcpy(out,p,n);out[n]=0;
 return 1;
}
static int yt_refresh_session(struct yt_session *s,const char *cid,const char *sec){
 char body[4608],json[4096],diag[100]="",token[1024],rotated[1024];
 if(!s->refresh[0])return 0;
 int got;
 if(s->google){
  char id[480],key[480]="",ref[3072];
  if(!yt_url_encode(cid,id,sizeof id)||(*sec&&!yt_url_encode(sec,key,sizeof key))||
     !yt_url_encode(s->refresh,ref,sizeof ref))return 0;
  snprintf(body,sizeof body,"client_id=%s%s%s&refresh_token=%s&grant_type=refresh_token",
           id,*key?"&client_secret=":"",key,ref);
  got=https_yt_prefix("oauth2.googleapis.com","/token","Mozilla/5.0",
    "Content-Type: application/x-www-form-urlencoded\r\n",body,json,sizeof json,diag,sizeof diag);
 }else{
  snprintf(body,sizeof body,"{\"client_id\":\"%s\",\"client_secret\":\"%s\",\"refresh_token\":\"%s\",\"grant_type\":\"refresh_token\"}",cid,sec,s->refresh);
  got=https_yt_prefix("www.youtube.com","/o/oauth2/token","Mozilla/5.0 (Cobalt) AppleWebKit/537.36",NULL,body,json,sizeof json,diag,sizeof diag);
 }
 if(got<=0)return strstr(diag,"invalid_grant")?-1:0;
 if(!yt_oauth_json_str(json,"access_token",token,sizeof token))return 0;
 strcpy(s->access,token);
 if(yt_oauth_json_str(json,"refresh_token",rotated,sizeof rotated))strcpy(s->refresh,rotated);
 int rc=yt_session_store(s);
 return rc==0?1:rc==1?2:3;
}
/* Keep the version and UA paired with the TV profile in yt-dlp 526601c4. */
#define YT_TV_VERSION "7.20260707.07.00"
#define YT_TV_UA "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/25.lts.30.1034943-gold (unlike Gecko), Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)"

/* Only accept TV version numbers. The bootstrap page cannot change the
 * OAuth destination, add HTTP headers or supply executable code. */
static int yt_tv_version(const char *v){
 if(strncmp(v,"7.",2)||strlen(v)>31)return 0;
 v+=2;
 for(int field=0;field<3;field++){
  size_t digits=strspn(v,"0123456789");
  if(!digits||(field==0?digits!=8:digits>4))return 0;
  v+=digits;
  if(field<2&&*v++!='.')return 0;
 }
 return !*v;
}
static const char *yt_reload_tv(const char *ua,char *version,char *page,size_t cap){
 char diag[96],candidate[32];
 if(https_yt_prefix("www.youtube.com","/tv",ua,NULL,NULL,page,cap,diag,sizeof diag)<=0)
  return "HTTP_ERROR";
 if(!yt_oauth_json_str(page,"INNERTUBE_CONTEXT_CLIENT_VERSION",candidate,sizeof candidate)&&
    !yt_oauth_json_str(page,"INNERTUBE_CLIENT_VERSION",candidate,sizeof candidate))return "NO_VERSION";
 if(!yt_tv_version(candidate))return "INVALID_VERSION";
 if(!strcmp(candidate,version))return "SAME_VERSION";
 if(strncmp(candidate,version,10)<0)return "OLDER_VERSION";
 strcpy(version,candidate);
 return "UPDATED";
}
static void yt_write_login_state(const char *,const char *,const char *,const char *);
static int yt_login_job;
static int yt_resolve_api(const char *vid,char *mp4,size_t mp4_cap,char *audio_fb,size_t audio_cap,char *title,size_t title_cap,char *author,size_t author_cap,char *diag,size_t diag_cap,const char **stream_ua){
 if(diag&&diag_cap)diag[0]=0;
 if(audio_fb&&audio_cap)audio_fb[0]=0;
 size_t jcap=196608U;
 char *json=malloc(jcap);if(!json)return 0;
 int ok=0;
 *stream_ua=NULL;
 /* Try authenticated TV first, then guest formats only when appropriate. */
 {
  static const struct { const char *tag; const char *host; const char *ua; const char *hdrs; const char *pre; const char *suf; int use_oauth; } clients[] = {
   {"IOS", "youtubei.googleapis.com",
    "com.google.ios.youtube/21.26.4 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)",
    "X-YouTube-Client-Name: 5\r\nX-YouTube-Client-Version: 21.26.4\r\n",
    "{\"context\":{\"client\":{\"clientName\":\"IOS\",\"clientVersion\":\"21.26.4\",\"deviceMake\":\"Apple\",\"deviceModel\":\"iPhone16,2\",\"osName\":\"iPhone\",\"osVersion\":\"18.3.2.22D82\",\"hl\":\"en\",\"gl\":\"US\"}},\"contentCheckOk\":true,\"racyCheckOk\":true,\"videoId\":\"",
    "\"}", 0},
   {"TV", "youtubei.googleapis.com", YT_TV_UA,
    "X-YouTube-Client-Name: 7\r\n",
    "", "", 1},
   {"AND", "youtubei.googleapis.com",
    "com.google.android.youtube/21.26.364 (Linux; U; Android 11) gzip",
    "X-YouTube-Client-Name: 3\r\nX-YouTube-Client-Version: 21.26.364\r\n",
    "{\"context\":{\"client\":{\"clientName\":\"ANDROID\",\"clientVersion\":\"21.26.364\",\"androidSdkVersion\":30,\"osName\":\"Android\",\"osVersion\":\"11\",\"hl\":\"en\",\"gl\":\"US\"}},\"contentCheckOk\":true,\"racyCheckOk\":true,\"videoId\":\"",
    "\"}", 0},
   {"VR", "youtubei.googleapis.com",
    "com.google.android.apps.youtube.vr.oculus/1.61.48 (Linux; U; Android 12L; eureka-user Build/SQ3A.220605.009.A1) gzip",
    "X-YouTube-Client-Name: 28\r\nX-YouTube-Client-Version: 1.61.48\r\n",
    "{\"context\":{\"client\":{\"clientName\":\"ANDROID_VR\",\"clientVersion\":\"1.61.48\",\"deviceMake\":\"Oculus\",\"deviceModel\":\"Quest 3\",\"osName\":\"Android\",\"osVersion\":\"12L\",\"androidSdkVersion\":32,\"hl\":\"en\",\"gl\":\"US\"}},\"contentCheckOk\":true,\"racyCheckOk\":true,\"videoId\":\"",
    "\"}", 0},
   {"TVE", "youtubei.googleapis.com",
    "Mozilla/5.0 (Cobalt) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/88.0.4324.152 Safari/537.36",
    "X-YouTube-Client-Name: 85\r\nX-YouTube-Client-Version: 2.0\r\n",
    "{\"context\":{\"client\":{\"clientName\":\"TVHTML5_SIMPLY_EMBEDDED_PLAYER\",\"clientVersion\":\"2.0\",\"hl\":\"en\",\"gl\":\"US\"},\"thirdParty\":{\"embedUrl\":\"https://www.youtube.com/\"}},\"contentCheckOk\":true,\"racyCheckOk\":true,\"videoId\":\"",
    "\"}", 0},
   {"WEB", "www.youtube.com",
    "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36",
    "X-YouTube-Client-Name: 56\r\nX-YouTube-Client-Version: 1.20250310.01.00\r\nOrigin: https://www.youtube.com\r\n",
    "{\"context\":{\"client\":{\"clientName\":\"WEB_EMBEDDED_PLAYER\",\"clientVersion\":\"1.20250310.01.00\",\"hl\":\"en\",\"gl\":\"US\"},\"thirdParty\":{\"embedUrl\":\"https://www.youtube.com/\"}},\"contentCheckOk\":true,\"racyCheckOk\":true,\"videoId\":\"",
    "\"}", 0},
  };
  char oauth_cid[160]="861556708454-d6dlm3lh05idd8npek18k6be8ba3oc68.apps.googleusercontent.com";
  char oauth_sec[160]="SboVhoG9s0rNafixCSGGKXAT";
  int oauth_custom=0;
  struct yt_session sess;
  yt_session_load(&sess);
  oauth_custom=sess.client[0]!=0;
  const char *cid=oauth_custom?sess.client:oauth_cid;
  const char *sec=oauth_custom?sess.secret:oauth_sec;
  int yt_max_w=640;
  char qbuf[32];
  if(read_bounded(run_dir,"yt-quality.txt",qbuf,sizeof qbuf)>0){
   int qv=atoi(qbuf);
   if(qv==426||qv==640||qv==854)yt_max_w=qv;
  }
  int refresh=0,attempted=0,login=0,bootstrapped=0,blocked=0,guest_attempts=0;
  const char *guest_results[3]={"-","-","-"};
  time_t deadline=mono_time()+35;
  int time_budget_used=0;
  const char *tv="NONE",*bootstrap="SKIP",*source="NONE";
  char version[32];
  /* The first ten characters are the fixed prefix and release date. */
  if(read_bounded(run_dir,"yt-tv-version",version,sizeof version)<=0||
     !yt_tv_version(version)||strncmp(version,YT_TV_VERSION,10)<0)
   strcpy(version,YT_TV_VERSION);
  if(!sess.access[0]&&sess.refresh[0]){
   attempted=1;
   refresh=yt_refresh_session(&sess,cid,sec);
   if(refresh<0)blocked=1;
  }
  /* Prefer the account the user selected. Never forward a bearer to
   * anonymous clients or to the public search/stream backends. */
  for(int auth=1;auth>=0&&!ok&&!blocked;auth--){
   for(size_t ci=0;ci<sizeof clients/sizeof *clients&&!ok;ci++){
    if(clients[ci].use_oauth!=auth||(auth&&!sess.access[0]))continue;
    /* After RELOAD try only the three existing public mobile profiles. */
    if(!auth&&guest_attempts==3&&!strcmp(tv,"RELOAD"))break;
    char body[640],pdiag[128],auth_hdr[1408],why[128];
    snprintf(body,sizeof body,"%s%.11s%s",clients[ci].pre,vid,clients[ci].suf);
    for(;;){
     const char *headers=clients[ci].hdrs;
     if(auth){
      int n=snprintf(auth_hdr,sizeof auth_hdr,"%sX-YouTube-Client-Version: %s\r\nAuthorization: Bearer %s\r\n",
                     headers,version,sess.access);
      snprintf(body,sizeof body,"{\"context\":{\"client\":{\"clientName\":\"TVHTML5\",\"clientVersion\":\"%s\","
               "\"hl\":\"en\",\"gl\":\"US\"}},\"videoId\":\"%.11s\"}",version,vid);
      if(n<0||(size_t)n>=sizeof auth_hdr)break;
      headers=auth_hdr;
     }
     if(mono_time()>=deadline){
      time_budget_used=1;
      break;
     }
     if(!auth)guest_attempts++;
     pdiag[0]=why[0]=0;
     int got=https_yt_prefix(clients[ci].host,"/youtubei/v1/player?prettyPrint=false",
                                  clients[ci].ua,headers,body,json,jcap,pdiag,sizeof pdiag);
     if(got>0)(void)yt_extract_playability(json,why,sizeof why);
     int denied=!strncmp(why,"LOGIN_REQUIRED",14)||!strncmp(pdiag,"HTTP 401",8)||!strncmp(pdiag,"HTTP 403",8);
     int reload=!strncmp(why,"UNPLAYABLE",10)&&strstr(why,"page needs to be reloaded");
     if(auth&&reload&&!bootstrapped&&mono_time()<deadline){
      bootstrapped=1;
      bootstrap=yt_reload_tv(clients[ci].ua,version,json,jcap);
      if(!strcmp(bootstrap,"UPDATED"))continue;
     }
     if(auth&&(denied||reload)&&!attempted&&sess.refresh[0]&&mono_time()<deadline){
      attempted=1;
      refresh=yt_refresh_session(&sess,cid,sec);
      if(refresh>0)continue;
     }
     if(denied)login=1;
     if(!auth&&guest_attempts<=3)
      guest_results[guest_attempts-1]=denied?"LOGIN":got<=0?"NET":
       (!why[0]||!strcmp(why,"OK")||!strncmp(why,"OK:",3))?"NO_URL":"DENIED";
     if(auth){
      if(denied||refresh<0||(!reload&&!strncmp(why,"UNPLAYABLE",10)))blocked=1;
      tv=denied?"LOGIN_REQUIRED":reload?"RELOAD":got<=0?"HTTP_ERROR":
         !strncmp(why,"UNPLAYABLE",10)?"UNPLAYABLE":"NO_STREAM";
     }
     if(got>0&&(!why[0]||!strcmp(why,"OK")||!strncmp(why,"OK:",3))&&
        yt_parse_video_stream_ex(json,mp4,mp4_cap,title,title_cap,author,author_cap,yt_max_w)){
      ok=1;
      source=clients[ci].tag;
      if(!auth&&guest_attempts<=3)guest_results[guest_attempts-1]="OK";
      *stream_ua=clients[ci].ua;
      if(audio_fb&&audio_cap)(void)yt_parse_audio_stream(json,audio_fb,audio_cap);
      if(auth){
       tv="OK";
       if(attempted)yt_write_login_state("OK","","https://www.google.com/device","Sesja YouTube odnowiona");
       if(!strcmp(bootstrap,"UPDATED"))(void)atomic(run_dir,"yt-tv-version",version);
      }
     }
     break;
    }
    if(time_budget_used)break;
   }
   if(time_budget_used)break;
  }
  const char *state=refresh<0?"REVOKED":!attempted?"NONE":!refresh?"FAILED":
                    refresh==1?"OK":refresh==2?"RAM":"UNSAVED";
  int relog=!ok&&(refresh<0||!strcmp(tv,"LOGIN_REQUIRED")||(!sess.access[0]&&login));
  if(relog)yt_write_login_state("ERR","","https://www.google.com/device","Zaloguj ponownie do YouTube");
  snprintf(yt_play_diag,sizeof yt_play_diag,
           "TV=%s REFRESH=%s VER=%s BOOT=%s GUEST=%d SRC=%s IOS=%s AND=%s VR=%s",
           tv,state,version,bootstrap,guest_attempts,source,
           guest_results[0],guest_results[1],guest_results[2]);
  if(diag&&diag_cap)snprintf(diag,diag_cap,"%s",relog?"LOGIN_REQUIRED":time_budget_used?"TIMEOUT":
    !strcmp(tv,"RELOAD")?"RELOAD":!strcmp(tv,"UNPLAYABLE")?"UNPLAYABLE":login?"GUEST_LOGIN_REQUIRED":"NO_STREAM");
  smb_zero(&sess,sizeof sess);
  if(blocked||time_budget_used||(!ok&&(login||!strcmp(tv,"RELOAD")))){free(json);return 0;}
 }
 /* 2. Fallback: public Invidious / Piped instances. */
 if(!ok){
  static const struct{const char *host;int piped;} backends[]={
   {"inv.nadeko.net",0},
   {"invidious.nerdvpn.de",0},
   {"yewtu.be",0},
   {"pipedapi.kavin.rocks",1},
  };
  for(size_t i=0;i<sizeof backends/sizeof *backends;i++){
   char uri[96];
   if(backends[i].piped)snprintf(uri,sizeof uri,"/streams/%.11s",vid);
   else snprintf(uri,sizeof uri,"/api/v1/videos/%.11s",vid);
   if(https_get(backends[i].host,uri,json,jcap)>0){
    if(yt_parse_video_stream(json,mp4,mp4_cap,title,title_cap,author,author_cap)){
     if(audio_fb&&audio_cap)(void)yt_parse_audio_stream(json,audio_fb,audio_cap);
     ok=1;break;
    }
   }
  }
 }
 free(json);
 return ok;
}
static void yt_write_login_state(const char *st,const char *code,const char *url,const char *msg){
 char buf[512];
 snprintf(buf,sizeof buf,"STATE=%s\nCODE=%s\nURL=%s\nMSG=%s\n",st?st:"IDLE",code?code:"",url?url:"https://www.google.com/device",msg?msg:"");
 (void)atomic(run_dir,"yt-login.txt",buf);
}
static void yt_login_fail(const char *stage,const char *result,int http,const char *message){
 yt_write_login_state("ERR","","https://www.google.com/device",message);
 snprintf(yt_play_diag,sizeof yt_play_diag,"LOGIN_STAGE=%s RESULT=%s HTTP=%d",stage,result,http);
 yt_write_status("Błąd logowania do YouTube",message);
}

static int yt_oauth_http(const char *diag){
 int code=0;
 if(sscanf(diag,"HTTP %d",&code)!=1||code<100||code>599)return 0;
 return code;
}
static void yt_login_device_flow(void){
 char cid[160]="861556708454-d6dlm3lh05idd8npek18k6be8ba3oc68.apps.googleusercontent.com";
 char csec[160]="SboVhoG9s0rNafixCSGGKXAT";
 int custom_cid=0;
 struct yt_session sess;
 yt_session_load(&sess);
 custom_cid=sess.client[0]!=0;
 if(custom_cid){
  strcpy(cid,sess.client);
  strcpy(csec,sess.secret);
 }
 char body[768],json[4096]="",diag[128]="",enc_id[480],enc_sec[480]="";
 yt_write_login_state("WAIT","","https://www.google.com/device","Pobieranie kodu logowania...");
 int got=-1,used_yt_ep=0;
 if(!custom_cid&&!sess.google){
  snprintf(body,sizeof body,"{\"client_id\":\"%s\",\"scope\":\"http://gdata.youtube.com https://www.googleapis.com/auth/youtube-paid-content\",\"device_model\":\"ytlr::\"}",cid);
  got=https_yt_prefix("www.youtube.com","/o/oauth2/device/code","Mozilla/5.0 (Cobalt) AppleWebKit/537.36",NULL,body,json,sizeof json,diag,sizeof diag);
  if(got>0)used_yt_ep=1;
 }
 if(got<=0){
  if(!yt_url_encode(cid,enc_id,sizeof enc_id)||(*csec&&!yt_url_encode(csec,enc_sec,sizeof enc_sec))){
   yt_login_fail("CODE","invalid_config",0,"Nieprawidłowa konfiguracja konta.");return;
  }
  snprintf(body,sizeof body,"client_id=%s&scope=https%%3A%%2F%%2Fwww.googleapis.com%%2Fauth%%2Fyoutube.readonly",enc_id);
  got=https_yt_prefix("oauth2.googleapis.com","/device/code","Mozilla/5.0","Content-Type: application/x-www-form-urlencoded\r\n",body,json,sizeof json,diag,sizeof diag);
 }
 char dcode[256]="",ucode[32]="",vurl[128]="https://www.google.com/device";
 if(got<=0||!yt_oauth_json_str(json,"device_code",dcode,sizeof dcode)||!yt_oauth_json_str(json,"user_code",ucode,sizeof ucode)){
  const char *error=yt_oauth_error(json);
  yt_login_fail("CODE",*error?error:"no_code",yt_oauth_http(diag),
                "Google nie wydał kodu logowania. Sprawdź konto i połączenie.");
  return;
 }
 char link[128];
 if((yt_oauth_json_str(json,"verification_url",link,sizeof link)||
     yt_oauth_json_str(json,"verification_uri",link,sizeof link))&&
    (!strncmp(link,"https://www.google.com/",23)||!strncmp(link,"https://accounts.google.com/",28)||
     !strncmp(link,"https://www.youtube.com/",24)))strcpy(vurl,link);
 yt_write_login_state("WAIT",ucode,vurl,"Otwórz link / zeskanuj QR i wpisz kod");
 long interval=yt_json_num(json,json+strlen(json),"interval");
 if(interval<1)interval=5;
 long expires=yt_json_num(json,json+strlen(json),"expires_in");
 if(expires<1||expires>3600)expires=1800;
 time_t deadline=mono_time()+expires;
 alarm((unsigned)expires+25);
 for(;;){
  time_t remaining=deadline-mono_time();
  if(remaining<=0)break;
  sleep((unsigned)(interval<remaining?interval:remaining));
  if(mono_time()>=deadline)break;
  char tbody[2048],tjson[4096]="",tdiag[128]="";
  int tgot=-1;
  if(used_yt_ep){
   snprintf(tbody,sizeof tbody,"{\"client_id\":\"%s\",\"client_secret\":\"%s\",\"code\":\"%s\",\"grant_type\":\"http://oauth.net/grant_type/device/1.0\"}",cid,csec,dcode);
   tgot=https_yt_prefix("www.youtube.com","/o/oauth2/token","Mozilla/5.0 (Cobalt) AppleWebKit/537.36",NULL,tbody,tjson,sizeof tjson,tdiag,sizeof tdiag);
  }else{
   char enc_code[768];
   if(!yt_url_encode(dcode,enc_code,sizeof enc_code)){
    yt_login_fail("POLL","invalid_device_code",0,"Nieprawidłowy kod urządzenia. Rozpocznij ponownie.");
    return;
   }
   snprintf(tbody,sizeof tbody,"client_id=%s%s%s&device_code=%s&grant_type=urn%%3Aietf%%3Aparams%%3Aoauth%%3Agrant-type%%3Adevice_code",
            enc_id,*enc_sec?"&client_secret=":"",enc_sec,enc_code);
   tgot=https_yt_prefix("oauth2.googleapis.com","/token","Mozilla/5.0","Content-Type: application/x-www-form-urlencoded\r\n",tbody,tjson,sizeof tjson,tdiag,sizeof tdiag);
  }
  const char *error=yt_oauth_error(tjson);
  int http=yt_oauth_http(tdiag);
  if(tgot>0&&!*error&&yt_oauth_json_str(tjson,"access_token",sess.access,sizeof sess.access)){
   /* A new login may switch Google accounts. Never keep the previous refresh token. */
   sess.refresh[0]=0;
   (void)yt_oauth_json_str(tjson,"refresh_token",sess.refresh,sizeof sess.refresh);
   sess.google=!used_yt_ep;
   int rc=yt_session_store(&sess);
   if(!rc)(void)atomic(run_dir,"sd-config-backup-request","1\n");
   const char *msg=rc<0?"Błąd zapisu sesji":rc?"Zalogowano do restartu. Wybierz ODTWÓRZ":"Zalogowano. Wybierz ODTWÓRZ";
   yt_write_login_state(rc<0?"ERR":"OK","","https://www.google.com/device",msg);
   snprintf(yt_play_diag,sizeof yt_play_diag,"LOGIN_STAGE=TOKEN RESULT=%s HTTP=200",
            rc<0?"store_error":rc?"ram":"ok");
   yt_write_status(msg,NULL);
   return;
  }
  if(!strcmp(error,"authorization_pending")||(!*error&&http==428))continue;
  if(!strcmp(error,"slow_down")||!strcmp(error,"rate_limit_exceeded")||http==429){
   interval+=5;
   continue;
  }
  if(!strcmp(error,"temporarily_unavailable")||!strcmp(error,"server_error")||
     http==408||http>=500||(!*error&&!http&&tgot<0&&!strstr(tdiag,"TLS err="))){
   if(interval<60)interval=interval<=30?interval*2:60;
   continue;
  }
  const char *msg="Błąd autoryzacji Google. Rozpocznij logowanie ponownie.";
  if(!strcmp(error,"access_denied"))msg="Odmowa dostępu na koncie Google.";
  else if(!strcmp(error,"expired_token"))msg="Kod wygasł. Wybierz ZALOGUJ ponownie.";
  else if(!strcmp(error,"invalid_client")||!strcmp(error,"unauthorized_client"))
   msg="Google odrzucił klienta logowania. Sprawdź ustawienia OAuth.";
  else if(!strcmp(error,"invalid_grant"))msg="Google odrzucił kod. Wybierz ZALOGUJ ponownie.";
  else if(strstr(tdiag,"TLS err="))msg="Błąd TLS Google. Sprawdź datę i połączenie.";
  yt_login_fail("POLL",*error?error:"invalid_reply",http,msg);
  return;
 }
 yt_login_fail("POLL","expired",0,"Kod wygasł. Wybierz ZALOGUJ ponownie.");
}
static void yt_worker_run(const char *cmd,const char *arg,const char *cast_ip){
 char msg[256],diag[140]="";
 yt_play_diag[0]=0;
 if(cast_ip&&cast_ip[0]&&local_ip(cast_ip))snprintf(cfg.cast,sizeof cfg.cast,"%.15s",cast_ip);
 if(!strcmp(cmd,"discover")){
  if(!test_mode)(void)discover();
  return;
 }
 if(!strcmp(cmd,"stop")||!strcmp(cmd,"pause")||!strcmp(cmd,"resume")){
  (void)media_hub_request_cmd(run_dir,cmd,NULL);
  const char *ca=!strcmp(cmd,"stop")?"stop":!strcmp(cmd,"pause")?"pause":"play";
  if(local_ip(cfg.cast)&&cfg.cast[0]){
   int rc=cast_cmd_meta(ca,"",cfg.cast_music_volume,0,0,"YouTube","PD10",NULL);
   yt_write_status(rc?"Zatrzymano lokalnie":"Wysłano polecenie do odtwarzacza",NULL);
  }else{
   yt_write_status(!strcmp(cmd,"stop")?"Zatrzymano":!strcmp(cmd,"pause")?"Wstrzymano":"Wznowiono",NULL);
  }
  return;
 }
 if(!strcmp(cmd,"login_start")){
  yt_login_device_flow();
  return;
 }
 if(!arg||!arg[0]){yt_write_status("Wpisz frazę lub link YouTube",NULL);return;}
 if(!strcmp(cmd,"search")){
  char lines[1024],fid[16]="",ftitle[80]="";
  int cnt=yt_search_api(arg,lines,sizeof lines,fid,sizeof fid,ftitle,sizeof ftitle,diag,sizeof diag);
  if(cnt>0){
   (void)atomic(run_dir,"yt-results.txt",lines);
   snprintf(msg,sizeof msg,"Znaleziono %d filmów dla: %.100s",cnt,arg);
   yt_write_status(msg,ftitle[0]?ftitle:NULL);
   char ids[YT_MAX_RESULTS][12];
   int nids=yt_extract_result_ids(lines,ids);
   for(int i=0;i<nids;i++)yt_fetch_thumb_slot(ids[i],i);
   if(fid[0]&&(!nids||strcmp(fid,ids[0])))yt_fetch_thumb_slot(fid,-1);
  }else{
   char rpath[PATH_MAX];if(path(rpath,sizeof rpath,run_dir,"yt-results.txt"))unlink(rpath);
   snprintf(msg,sizeof msg,"Błąd szukania YT: %.120s",diag[0]?diag:"brak wyników");
   yt_write_status(msg,NULL);
  }
  return;
 }
 /* play or cast: resolve videoId first */
 const char *q=arg;
 if(!strncmp(q,"ytsearch1:",10))q+=10;
 char vid[16]="",ftitle[80]="";
 if(!yt_extract_video_id(q,vid,sizeof vid)){
  char lines[1024];
  int cnt=yt_search_api(q,lines,sizeof lines,vid,sizeof vid,ftitle,sizeof ftitle,diag,sizeof diag);
  if(cnt>0){
   (void)atomic(run_dir,"yt-results.txt",lines);
  }
 }
 if(!vid[0]){
  snprintf(msg,sizeof msg,"Nie znaleziono filmu: %.120s",diag[0]?diag:"brak wyników");
  yt_write_status(msg,NULL);
  return;
 }
 char mp4[2560]="",audio_fb[2560]="",title[128]="",author[64]="";
 const char *stream_ua=NULL;
 if(!strcmp(cmd,"play")){
  snprintf(yt_play_diag,sizeof yt_play_diag,"STAGE=RESOLVE");
  yt_write_status("Uruchamianie filmu (pobieranie strumienia)...",ftitle[0]?ftitle:vid);
 }
 if(!yt_resolve_api(vid,mp4,sizeof mp4,audio_fb,sizeof audio_fb,title,sizeof title,author,sizeof author,diag,sizeof diag,&stream_ua)){
  const char *reason=!strncmp(diag,"LOGIN_REQUIRED",14)?"Brak sesji. Wybierz ZALOGUJ i ponów odtwarzanie.":
                     !strncmp(diag,"RELOAD",6)?"Klient TV nadal wymaga przeładowania. Brak dostępnego strumienia YouTube.":
                     !strcmp(diag,"UNPLAYABLE")?"Nie można odtworzyć tego filmu na koncie.":
                     !strcmp(diag,"TIMEOUT")?"Przekroczono czas wyszukiwania strumienia YouTube.":
                     "Brak dostępnego strumienia YouTube.";
  snprintf(msg,sizeof msg,"%s [%.11s] %.40s",reason,vid,diag[0]?diag:"ERROR");
  yt_write_status(msg,ftitle[0]?ftitle:vid);
  return;
 }
 if(!title[0])snprintf(title,sizeof title,"%.79s",ftitle[0]?ftitle:vid);
 if(!author[0])snprintf(author,sizeof author,"YouTube");
 {
  char sbuf[2688];snprintf(sbuf,sizeof sbuf,"%.2559s\n",mp4);
  (void)atomic(run_dir,"yt-stream-url.txt",sbuf);
 }
 if(!strcmp(cmd,"cast")){
  if(!local_ip(cfg.cast)||!cfg.cast[0]){
   yt_write_status("Najpierw wybierz odbiornik Google Cast",title);
   return;
  }
  char thumb[96];snprintf(thumb,sizeof thumb,"https://i.ytimg.com/vi/%.11s/mqdefault.jpg",vid);
  int is_hls=(strstr(mp4,".m3u8")!=NULL||strstr(mp4,"hls_playlist")!=NULL);
  int rc=cast_cmd_meta("load",mp4,cfg.cast_music_volume,0,is_hls,title,author,thumb);
  int used_audio=0;
  if(rc&&audio_fb[0]&&strcmp(audio_fb,mp4)!=0){
   rc=cast_cmd_meta("load",audio_fb,cfg.cast_music_volume,0,0,title,author,thumb);
   if(!rc)used_audio=1;
  }
  if(!rc){
   yt_write_status(used_audio?"Odtwarzanie audio na Chromecast!":"Odtwarzanie na Chromecast (TV)!",title);
  }else{
   snprintf(msg,sizeof msg,"Błąd Cast (%.15s): %.96s",cfg.cast,cast_last_err[0]?cast_last_err:"sprawdź odbiornik");
   yt_write_status(msg,title);
  }
  yt_fetch_thumb_slot(vid,-1);
  return;
 }
 if(media_hub_request_play_ex(run_dir,"yt","video",mp4,title,NULL,stream_ua,audio_fb)==0){
  yt_write_status("Przekazano film do odtwarzacza",title);
 }else{
  yt_write_status("Błąd uruchomienia lokalnego odtwarzacza",title);
 }
}
static void yt_poll_requests(int listener){
 char req[512];
 if(read_bounded(run_dir,"yt-request.txt",req,sizeof req)<=0)return;
 char rpath[PATH_MAX];if(path(rpath,sizeof rpath,run_dir,"yt-request.txt"))unlink(rpath);
 char *cur=req,*cmd=next_ipc_line(&cur),*arg=next_ipc_line(&cur),*cast_ip=next_ipc_line(&cur);
 if(!cmd||!*cmd)return;
 const int cancel_login=!strcmp(cmd,"login_cancel");
 if(cancel_login&&!(yt_job>0&&yt_login_job))return;
 if(yt_job>0&&yt_login_job&&!strcmp(cmd,"discover"))return;
 if(yt_job>0){
  kill(yt_job,SIGTERM);
  int st=0;for(int i=0;i<10;i++){if(waitpid(yt_job,&st,WNOHANG)!=0)break;usleep(10000);}
  if(waitpid(yt_job,&st,WNOHANG)==0){kill(yt_job,SIGKILL);while(waitpid(yt_job,&st,0)<0&&errno==EINTR){}}
  yt_job=0;
 }
 if(cancel_login){
  char login[512];
  yt_login_job=0;
  if(read_bounded(run_dir,"yt-login.txt",login,sizeof login)<=0||!strncmp(login,"STATE=WAIT",10)){
   yt_write_login_state("IDLE","","","Anulowano logowanie");
   yt_write_status("Anulowano logowanie do YouTube",NULL);
  }
  return;
 }
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  alarm(!strcmp(cmd,"login_start")?60:55);
  yt_worker_run(cmd,arg?arg:"",cast_ip?cast_ip:"");
  _exit(0);
 }
 yt_login_job=!strcmp(cmd,"login_start");
 if(child>0)yt_job=child;
 else if(yt_login_job){
  yt_login_fail("WORKER","start_error",0,"Nie można uruchomić logowania.");
  yt_play_diag[0]=0;
 }else yt_write_status("Błąd uruchamiania YouTube",NULL);
}

static void reap(void){int st;pid_t p;while((p=waitpid(-1,&st,WNOHANG))>0){
 if(p==ha_job){ha_job=0;if(!WIFEXITED(st))atomic(run_dir,"ha-status.txt","Timeout połączenia z Home Assistant\n");}
 else if(media_hub_handle_reap(p,st,run_dir)){}
 else if(p==yt_job){
  yt_job=0;
  if(!WIFEXITED(st)||WEXITSTATUS(st)!=0){
   if(yt_login_job){
    yt_login_fail("WORKER","timeout",0,"Przekroczono czas logowania.");
    yt_play_diag[0]=0;
   }else yt_write_status("Timeout zapytania YouTube",NULL);
  }
  yt_login_job=0;
 }
 else if(p==smb_photo_job){
  smb_photo_job=0;
  if(WIFEXITED(st)&&WEXITSTATUS(st)==0){smb_photo_idx++;next_smb_photo=mono_time()+300;}
  else {
   if(!WIFEXITED(st))atomic(run_dir,"smb-photo-status.txt","SMB PHOTO RETRY: timeout pobierania zdjęcia\n");
   next_smb_photo=mono_time()+60;
  }
 }
 else if(p==radio_local_job){radio_local_job=0;(void)atomic(run_dir,"radio-local-status.txt","Radio lokalne zatrzymane\n");}
 else if(p==cast_job){cast_job=0;int ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;if(!ok)atomic(run_dir,"cast-status.txt","CAST failed or timed out\n");if(alarm_cast_pending){alarm_cast_pending=0;if(alarm_active&&!ok&&!alarm_tone_job)alarm_retry_at=mono_time();}}
 else if(p==alarm_config_job){
  alarm_config_job=0;int code=WIFEXITED(st)?WEXITSTATUS(st):2;
  if(code==0||code==2){cfg=alarm_config_pending;alarm_config_advance();alarm_config_response(alarm_config_request_id,code==0?"SAVED":"UNCERTAIN");}
  else alarm_config_response(alarm_config_request_id,"FAILED");
  memset(&alarm_config_pending,0,sizeof alarm_config_pending);alarm_config_request_id[0]=0;
 }
 else if(p==smb_config_job){
  smb_config_job=0;int code=WIFEXITED(st)?WEXITSTATUS(st):2;
  if(code==0||code==2){
   cfg=smb_config_pending;smb_settings_advance();
   smb_last_sig=0;next_smb_upload=0;
   if(!cfg.smb_enabled)atomic(run_dir,"smb-log-status.txt","SMB LOGS OFF: disabled in settings\n");
   else if(!myip[0])atomic(run_dir,"smb-log-status.txt","SMB LOGS IDLE: waiting for Wi-Fi\n");
   smb_settings_response(smb_config_request_id,code==0?"SAVED":"UNCERTAIN");
  }else smb_settings_response(smb_config_request_id,"FAILED");
  memset(&smb_config_pending,0,sizeof smb_config_pending);smb_config_request_id[0]=0;
 }
 else if(p==ota_job){
  int was_mode=ota_job_apply;ota_job=0;ota_job_apply=0;
  int ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;
  if(!WIFEXITED(st))atomic(run_dir,"ota-status.txt","OTA FAIL: worker timed out or stopped\n");
  if(was_mode>0){
   if(cfg.smb_enabled&&cfg.smb_share[0])want_smb_upload=1;
   char marker[PATH_MAX];
   if((was_mode==1||was_mode==4)&&ok&&!test_mode&&path(marker,sizeof marker,run_dir,"ota/restart-net")&&access(marker,F_OK)==0)dying=1;
  }
 }
 else if(p==smb_upload_job){
  smb_upload_job=0;int ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;
  if(ok){smb_last_sig=smb_pending_sig;next_smb_upload=mono_time()+60;}
  else {
   if(!WIFEXITED(st))atomic(run_dir,"smb-log-status.txt","SMB LOGS RETRY: upload worker timed out\n");
   next_smb_upload=mono_time()+30;
  }
 }
 else if(p==alarm_tone_job){alarm_tone_job=0;if(alarm_active){alarm_retry_at=mono_time()+5;if(WIFEXITED(st)&&WEXITSTATUS(st)==4){atomic(run_dir,"alarm-audio-status.txt","Built-in alarm unavailable: ALSA PCM device missing\n");atomic(run_dir,"alarm-status.txt","ALARM RINGING / native PCM unavailable\n");}else if(WIFEXITED(st)&&WEXITSTATUS(st)==6){atomic(run_dir,"alarm-audio-status.txt","Built-in alarm unavailable: PCM initialization failed; see alarm-audio.txt\n");atomic(run_dir,"alarm-status.txt","ALARM RINGING / PCM route initialization failed\n");}else if(WIFEXITED(st)&&WEXITSTATUS(st)==5){atomic(run_dir,"alarm-audio-status.txt","Built-in alarm PCM transfer failed; see alarm-audio.txt; retrying\n");}else if(WIFEXITED(st)&&WEXITSTATUS(st)==75){atomic(run_dir,"alarm-audio-status.txt","Built-in alarm waiting for exclusive PCM access\n");}else{atomic(run_dir,"alarm-audio-status.txt","Built-in alarm tone stopped; retrying\n");}}}
 else if(p==spotify_job){
  spotify_job=0;
  /* Complete catalogs, parent-owned configuration and visible status before
   * either terminal marker. A DONE snapshot always belongs to finished work. */
  int native=music_job.active,ok=WIFEXITED(st)&&WEXITSTATUS(st)==0;
  if(native)ok=music_native_finish(ok);else {music_player_import();(void)music_selection();}
  if(!WIFEXITED(st)){spotify_message("Spotify worker timed out or stopped; retry after checking the connection.");music_message("Spotify request stopped; see result below.\n");}
  else if(!ok)music_message((music_job.active&&music_job.cast)?"Radio/Cast request failed; see result below.\n":"Spotify request failed; see result below.\n");
  else music_message("Spotify request completed.\n");
  if(native){(void)music_response(music_job.id,ok?"DONE":"FAILED");memset(&music_job,0,sizeof music_job);}
  (void)atomic(run_dir,"spotify-worker.txt",ok?"DONE\n":"FAILED\n");
 }
 else if(p==test_tone_job){
  test_tone_job=0;const char *result="FAILED";
  if(test_tone_preempted==1){atomic(run_dir,"audio-test-status.txt",test_tone_kind==AUDIO_TEST_AMPLIFIER?"Amplifier test stopped: alarm has priority\n":"Sound test stopped: alarm has priority\n");result="STOPPED";}
  else if(test_tone_preempted==2){atomic(run_dir,"audio-test-status.txt","Audio test stopped by user\n");result="STOPPED";}
  else if(test_tone_kind==AUDIO_TEST_AMPLIFIER){
   if(WIFEXITED(st)&&WEXITSTATUS(st)==0){atomic(run_dir,"audio-test-status.txt","Amplifier test completed (500 ms); PCM and audibility unverified\n");result="DONE";}
   else if(WIFEXITED(st)&&WEXITSTATUS(st)==127)atomic(run_dir,"audio-test-status.txt","Amplifier test unavailable: native control tool missing\n");
   else atomic(run_dir,"audio-test-status.txt","Amplifier test failed or busy; see audio-hardware-test.txt\n");
  }else if(WIFEXITED(st)&&WEXITSTATUS(st)==0){
   atomic(run_dir,"audio-test-status.txt",test_tone_kind==AUDIO_TEST_PCM_LEFT?"PCM left tone submitted; audibility unverified\n":test_tone_kind==AUDIO_TEST_PCM_RIGHT?"PCM right tone submitted; audibility unverified\n":test_tone_kind==AUDIO_TEST_MATRIX?"Audio matrix completed; see audio-test-matrix.txt (audibility unverified)\n":test_tone_kind==AUDIO_TEST_MP3?"MP3 decoded and PCM submitted; audibility unverified\n":test_tone_kind==AUDIO_TEST_MIC?"Mic test completed (2 s); see audio-test-mic.txt\n":"PCM tone submitted; audibility unverified\n");result="DONE";
  }else if(WIFEXITED(st)&&WEXITSTATUS(st)==4)atomic(run_dir,"audio-test-status.txt","Sound test unavailable: ALSA PCM device missing\n");
  else if(WIFEXITED(st)&&WEXITSTATUS(st)==6)atomic(run_dir,"audio-test-status.txt","Sound test failed: PCM initialization/route error; see matching PCM test log\n");
  else if(WIFEXITED(st)&&WEXITSTATUS(st)==5)atomic(run_dir,"audio-test-status.txt","Sound test failed: PCM transfer/drain error; see matching PCM test log\n");
  else if(WIFEXITED(st)&&WEXITSTATUS(st)==74&&test_tone_kind==AUDIO_TEST_MATRIX)atomic(run_dir,"audio-test-status.txt","Audio matrix stopped: PCM shutdown unverified; see audio-test-matrix.txt\n");
  else if(WIFEXITED(st)&&WEXITSTATUS(st)==75)atomic(run_dir,"audio-test-status.txt","Sound test busy: exclusive PCM access unavailable\n");
  else if(WIFEXITED(st)&&WEXITSTATUS(st)==130){atomic(run_dir,"audio-test-status.txt","Sound test cancelled\n");result="STOPPED";}
  else{char sb[96];if(WIFEXITED(st))snprintf(sb,sizeof sb,"Sound test failed (RC=%d); see matching PCM test log\n",WEXITSTATUS(st));else if(WIFSIGNALED(st))snprintf(sb,sizeof sb,"Sound test failed (SIG=%d); see matching PCM test log\n",WTERMSIG(st));else snprintf(sb,sizeof sb,"Sound test failed; see matching PCM test log\n");atomic(run_dir,"audio-test-status.txt",sb);}
  audio_test_result(test_tone_kind,result);test_tone_kind=AUDIO_TEST_NONE;test_tone_preempted=0;
 }
 else if(p==sync_job)sync_job=0;else if(p==agenda_job)agenda_job=0;else if(media_jobs>0)media_jobs--;
 }}
static void cancel_cast(void){if(cast_job>0){kill(cast_job,SIGKILL);while(waitpid(cast_job,NULL,0)<0&&errno==EINTR){}cast_job=0;}}
static int start_cast(int listener,const char*action,int radio,int ramp){cancel_cast();char url[1024]="";if(!strcmp(action,"load")&&!radio){unsigned char r[16];if(random_bytes(r,sizeof r)){atomic(run_dir,"cast-status.txt","CAST random failure\n");return -1;}hex(media_token,r,sizeof r);served_track=cfg.track;}if(!local_ip(cfg.cast)||!cfg.cast[0]){atomic(run_dir,"cast-status.txt","CAST select local speaker IP\n");return -1;}if(!strcmp(action,"load")&&!media_url(url,sizeof url,radio)){atomic(run_dir,"cast-status.txt","CAST source not ready / cache track or radio URL\n");return -1;}
 /* Publish before fork so the parent cannot overwrite a fast terminal status. */
 atomic(run_dir,"cast-status.txt","CAST connecting\n");
 cast_job=fork();if(!cast_job){if(listener>=0)close(listener);if(active_client>=0)close(active_client);alarm(100);int rc=cast_cmd(action,url,cfg.volume,ramp,radio);atomic(run_dir,"cast-status.txt",rc?"CAST command failed\n":"CAST command acknowledged\n");_exit(rc?1:0);}if(cast_job<0){cast_job=0;atomic(run_dir,"cast-status.txt","CAST process error\n");return -1;}return 0;}
static void import_sd(void){
 struct stat st;
 char p[PATH_MAX];
 if(lstat(settings,&st)!=0&&path(p,sizeof p,cache_dir,"nano-home.conf")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)){
  char prev[PATH_MAX];
  snprintf(prev,sizeof prev,"%s",settings);snprintf(settings,sizeof settings,"%s",p);
  config_load();
  snprintf(settings,sizeof settings,"%s",prev);
  if(config_save()!=-1){
   alarm_config_advance();smb_settings_advance();
   if(cfg.smb_enabled&&cfg.smb_share[0]){smb_last_sig=0;next_smb_upload=0;}
  }
 }
 if(lstat(smb_secret_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-smb-secret")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=256){
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=256){
    FILE*f=fdopen(fd,"r");
    if(f){
     char b[256]="";
     if(fgets(b,sizeof b,f)&&!ferror(f)){
      b[strcspn(b,"\r\n")]=0;
      if(!strncmp(b,"pass=",5)&&b[5]&&smb_pass_ok(b+5)&&smb_pass_save(b+5)!=-1){
       smb_settings_advance();smb_last_sig=0;next_smb_upload=0;
      }
     }
     smb_zero(b,sizeof b);fclose(f);
    }else close(fd);
   }else close(fd);
  }
 }
 if(lstat(ha_token_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-ha-token")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=320){
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=320){
    FILE*f=fdopen(fd,"r");
    if(f){
     char b[320]="";
     if(fgets(b,sizeof b,f)&&!ferror(f)){
      b[strcspn(b,"\r\n")]=0;
      const char*tok=!strncmp(b,"token=",6)?b+6:b;
      if(ha_token_ok(tok))(void)ha_token_save(tok);
     }
     smb_zero(b,sizeof b);fclose(f);
    }else close(fd);
   }else close(fd);
  }
 }
 if(lstat(smb_photo_secret_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-smb-photo-secret")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=256){
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=256){
    FILE*f=fdopen(fd,"r");
    if(f){
     char b[256]="";
     if(fgets(b,sizeof b,f)&&!ferror(f)){
      b[strcspn(b,"\r\n")]=0;
      if(!strncmp(b,"pass=",5)&&b[5]&&smb_pass_ok(b+5))(void)smb_photo_pass_save(b+5);
     }
     smb_zero(b,sizeof b);fclose(f);
    }else close(fd);
   }else close(fd);
  }
 }
 if(lstat(web_pass_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-web-pass")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=160){
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=160){
    FILE*f=fdopen(fd,"r");
    if(f){
     char b[160]="";
     if(fgets(b,sizeof b,f)&&!ferror(f)){
      b[strcspn(b,"\r\n")]=0;
      if(!strncmp(b,"sha256$",7)&&strlen(b)==88&&b[23]=='$'){
       char rec[128];snprintf(rec,sizeof rec,"%.96s\n",b);
       (void)web_pass_save_raw(rec);smb_zero(rec,sizeof rec);
      }
     }
     smb_zero(b,sizeof b);fclose(f);
    }else close(fd);
   }else close(fd);
  }
 }
 if(lstat(spotify_token_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-spotify-token")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=8192){
  char prev_stf[PATH_MAX];
  snprintf(prev_stf,sizeof prev_stf,"%s",spotify_token_file);
  struct spotify_tokens imported={0};
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=8192){
    FILE*f=fdopen(fd,"r");
    if(f){
     int got=0;char lb[4096];
     while(fgets(lb,sizeof lb,f)){
      lb[strcspn(lb,"\r\n")]=0;char*eq=strchr(lb,'=');if(!eq){got=0;break;}*eq++=0;
      if(!strcmp(lb,"access")&&spotify_token_ok(eq,sizeof imported.access)){snprintf(imported.access,sizeof imported.access,"%s",eq);got|=1;}
      else if(!strcmp(lb,"refresh")&&spotify_token_ok(eq,sizeof imported.refresh)){snprintf(imported.refresh,sizeof imported.refresh,"%s",eq);got|=2;}
      else if(!strcmp(lb,"client")&&spotify_id_ok(eq,128)){snprintf(imported.client,sizeof imported.client,"%s",eq);got|=4;}
      else if(!strcmp(lb,"expires")){int v=0;if(number(eq,1,INT_MAX,&v)){imported.expires=(time_t)v;got|=8;}else{got=0;break;}}
      else{got=0;break;}
     }
     smb_zero(lb,sizeof lb);fclose(f);
     if(got==15)(void)spotify_token_save(&imported);
     smb_zero(&imported,sizeof imported);
    }else close(fd);
   }else close(fd);
  }
  snprintf(spotify_token_file,sizeof spotify_token_file,"%s",prev_stf);
 }
 if(lstat(yt_oauth_file,&st)!=0&&path(p,sizeof p,cache_dir,"pd10-yt-oauth")&&lstat(p,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0&&st.st_size<=4096){
  int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
  if(fd>=0){
   struct stat fst;
   if(!fstat(fd,&fst)&&S_ISREG(fst.st_mode)&&fst.st_size>0&&fst.st_size<=4096){
    char yb[4097];ssize_t yn=read(fd,yb,4096);
    if(yn>0){yb[yn]=0;if(strstr(yb,"access_token=")||strstr(yb,"refresh_token="))(void)yt_oauth_save(yb);}
    smb_zero(yb,sizeof yb);
   }
   close(fd);
  }
 }
 /* import_sd runs on every network tick. Never overwrite WAIT, ERR or OK. */
 if(!yt_job&&path(p,sizeof p,run_dir,"yt-login.txt")&&lstat(p,&st)<0&&errno==ENOENT&&
    lstat(yt_oauth_file,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>0)
  yt_write_login_state("SAVED","","https://www.google.com/device","Zapisano dane konta");
}
static void schedule_sync(int listener,int discover_only){
 if(sync_job>0)return;sync_job=fork();
 if(!sync_job){
  if(listener>=0)close(listener);if(active_client>=0)close(active_client);alarm(55);
  if(!discover_only){
   int ntp=test_mode?0:ntp_sync();int cal=calendar_sync();const char*weather=weather_sync();agenda_refresh();char st[192];
   snprintf(st,sizeof st,"Panel ready / LAN; NTP=%s Calendar HTTPS=%s Weather=%s Runtime=%s\n",test_mode?"skipped":ntp?"OK":"retry",cfg.ics[0]?(cal?"OK":"failed, last copy retained"):"not configured",weather,runtime_version);status(st);
  }
  if(!test_mode)discover();_exit(0);
 }
 if(sync_job<0)sync_job=0;
}
static int clock_trusted(void){char b[128];return line(run_dir,"rtc.txt",b,sizeof b)&&(!strncmp(b,"RTC OK",6)||!strncmp(b,"NTP OK",6)||!strncmp(b,"MANUAL",6));}
static void alarm_start(int listener,const char*status_text){
 music_alarm_preempt();
 media_hub_stop(run_dir);
 alarm_active=1;alarm_cast_pending=0;alarm_remote_requested=0;alarm_retry_at=0;
 alarm_pcm_priority(1);atomic(run_dir,"alarm-status.txt",status_text);
 start_alarm_tone(listener);
 if(cfg.source<2&&start_cast(listener,"load",cfg.source,1)==0)alarm_remote_requested=alarm_cast_pending=1;
}
static void alarm_tick(int listener){time_t now=time(NULL);if(snooze_at&&mono_time()>=snooze_at){snooze_at=0;alarm_start(listener,"ALARM RINGING / snooze expired\n");return;}if(alarm_active&&!alarm_tone_job&&mono_time()>=alarm_retry_at)start_alarm_tone(listener);if(!cfg.alarm||!clock_trusted())return;struct tm t;if(!localtime_r(&now,&t))return;int key=(t.tm_year*366+t.tm_yday)*1440+cfg.hour*60+cfg.minute;if(t.tm_hour==cfg.hour&&t.tm_min==cfg.minute&&(cfg.days&(1<<t.tm_wday))&&key!=alarm_key){alarm_key=key;alarm_start(listener,"ALARM RINGING\n");}}
static void alarm_settings_action(int listener){
 if(alarm_config_job>0||smb_config_job>0)return;
 char body[256],id[40]="",values[6][8];int claimed=alarm_action_claim(body,sizeof body);
 if(!claimed)return;
 if(claimed<0){alarm_config_response("","FAILED");return;}
 unsigned long long generation;int enabled,hour,minute,days,source,volume,end=0;
 (void)sscanf(body,"PD10ALARM 1 %39s",id);
 if(!alarm_action_token(id)){return;}
 int fields=sscanf(body,"PD10ALARM 1 %39s %llu %d %d %d %d %d %d %n",
  id,&generation,&enabled,&hour,&minute,&days,&source,&volume,&end);
 if(fields!=8||!alarm_action_token(id)||strspn(body+end,"\r\n")!=strlen(body+end)){
  alarm_config_response(id,"FAILED");return;
 }
 if(generation!=(unsigned long long)alarm_config_generation){alarm_config_response(id,"STALE");return;}
 struct config next=cfg;
 int numbers[]={enabled,hour,minute,days,source,volume};
 const char*keys[]={"alarm","hour","minute","days","source","volume"};
 for(size_t i=0;i<sizeof numbers/sizeof *numbers;i++){
  snprintf(values[i],sizeof values[i],"%d",numbers[i]);
  if(!config_value(&next,keys[i],values[i])){alarm_config_response(id,"FAILED");return;}
 }
 pid_t child=fork();
 if(child==0){if(listener>=0)close(listener);if(active_client>=0)close(active_client);alarm(10);cfg=next;int rc=config_save();_exit(rc==0?0:rc==-2?2:1);}
 if(child<0){alarm_config_response(id,"FAILED");return;}
 alarm_config_pending=next;snprintf(alarm_config_request_id,sizeof alarm_config_request_id,"%s",id);alarm_config_job=child;
}
static int smb_action_claim(char*body,size_t cap){
 char src[PATH_MAX],claimed[PATH_MAX];struct stat st;
 if(!path(src,sizeof src,run_dir,"smb-settings-action")||
    !path(claimed,sizeof claimed,run_dir,"smb-settings-reading"))return 0;
 if(lstat(src,&st))return errno==ENOENT?0:-1;
 if(lstat(claimed,&st)==0||errno!=ENOENT||rename(src,claimed))return -1;
 int fd=open(claimed,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
 if(fd<0){unlink(claimed);return -1;}
 int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
  (st.st_mode&07777)==0600&&st.st_size>0&&(uintmax_t)st.st_size<cap;
 size_t used=0;
 while(ok&&used<(size_t)st.st_size){ssize_t n=read(fd,body+used,(size_t)st.st_size-used);
  if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}used+=(size_t)n;}
 char extra;ssize_t n=-1;if(ok){do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);ok=n==0;}
 close(fd);unlink(claimed);if(!ok){smb_zero(body,cap);return -1;}body[used]=0;
 if(memchr(body,0,used)){smb_zero(body,cap);return -1;}
 return 1;
}
static void smb_settings_action(int listener){
 if(smb_config_job>0||alarm_config_job>0)return;
 char body[768],id[40]="",cmd[16]="";
 int claimed=smb_action_claim(body,sizeof body);
 if(!claimed)return;
 if(claimed<0){smb_zero(body,sizeof body);return;}
 char *nl1=strchr(body,'\n');
 if(nl1)*nl1=0;
 int pos=0;
 if(sscanf(body,"PD10SMB 2 %39s %15s%n",id,cmd,&pos)!=2||!alarm_action_token(id)){
  smb_zero(body,sizeof body);return;
 }
 if(!strcmp(cmd,"UPLOAD")){
  if(body[pos]||(nl1&&nl1[1])){smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;}
  if(!myip[0]){smb_settings_response(id,"OFFLINE");smb_zero(body,sizeof body);return;}
  if(!cfg.smb_share[0]){smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;}
  if(smb_upload_job>0){smb_settings_response(id,"BUSY");smb_zero(body,sizeof body);return;}
  int rc=smb_start_upload(listener,1);
  smb_settings_response(id,rc==0?"QUEUED":"FAILED");
  smb_zero(body,sizeof body);return;
 }
 if(strcmp(cmd,"SAVE")||!nl1){smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;}
 unsigned long long generation=0;int enabled=0,pass_mode=0,end=0;
 if(sscanf(body+pos," %llu %d %d%n",&generation,&enabled,&pass_mode,&end)!=3||body[pos+end]){
  smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;
 }
 if(generation!=(unsigned long long)smb_config_generation){
  smb_settings_response(id,"STALE");smb_zero(body,sizeof body);return;
 }
 char *share=nl1+1;
 char *nl2=strchr(share,'\n');
 char *user=nl2?nl2+1:NULL;
 char *nl3=user?strchr(user,'\n'):NULL;
 char *pass=nl3?nl3+1:NULL;
 char *nl4=pass?strchr(pass,'\n'):NULL;
 if(!nl2||!nl3||(nl4&&nl4[1])){smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;}
 *nl2=0;*nl3=0;if(nl4)*nl4=0;
 struct config next=cfg;
 char en_s[16];snprintf(en_s,sizeof en_s,"%d",enabled);
 if(pass_mode<0||pass_mode>2||!config_value(&next,"smb_enabled",en_s)||
    !config_value(&next,"smb_share",share)||!config_value(&next,"smb_user",user)||
    (pass_mode==1&&!smb_pass_ok(pass))){
  smb_settings_response(id,"FAILED");smb_zero(body,sizeof body);return;
 }
 char pass_copy[129]="";
 if(pass_mode==1){size_t plen=strlen(pass);if(plen<sizeof pass_copy)memcpy(pass_copy,pass,plen+1);}
 smb_zero(body,sizeof body);
 pid_t child=fork();
 if(child==0){
  if(listener>=0)close(listener);if(active_client>=0)close(active_client);
  alarm(10);cfg=next;
  int rc=config_save(),prc=0;
  if(rc!=-1){
   if(pass_mode==1)prc=smb_pass_save(pass_copy);
   else if(pass_mode==2)prc=smb_pass_remove();
  }
  smb_zero(pass_copy,sizeof pass_copy);
  if(rc==-1||prc==-1)_exit(1);
  _exit((rc==-2||prc==-2)?2:0);
 }
 smb_zero(pass_copy,sizeof pass_copy);
 if(child<0){smb_settings_response(id,"FAILED");return;}
 smb_config_pending=next;snprintf(smb_config_request_id,sizeof smb_config_request_id,"%s",id);smb_config_job=child;
}
static int ota_action_claim(char*body,size_t cap){
 char src[PATH_MAX],claimed[PATH_MAX];struct stat st;
 if(!path(src,sizeof src,run_dir,"ota-action")||
    !path(claimed,sizeof claimed,run_dir,"ota-action.reading"))return 0;
 if(lstat(src,&st))return errno==ENOENT?0:-1;
 if(lstat(claimed,&st)==0||errno!=ENOENT||rename(src,claimed))return -1;
 int fd=open(claimed,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
 if(fd<0){unlink(claimed);return -1;}
 int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
  (st.st_mode&07777)==0600&&st.st_size>0&&(uintmax_t)st.st_size<cap;
 size_t used=0;
 while(ok&&used<(size_t)st.st_size){ssize_t n=read(fd,body+used,(size_t)st.st_size-used);
  if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}used+=(size_t)n;}
 char extra;ssize_t n=-1;if(ok){do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);ok=n==0;}
 close(fd);unlink(claimed);if(!ok)return -1;body[used]=0;
 if(memchr(body,0,used))return -1;
 return 1;
}
static int ota_start_reboot(int listener,int mode_id){
 if(ota_job>0)return -2;
 const char *st=mode_id==1?"OTA REBOOTING: uruchamianie ponownie w trybie RECOVERY...\n":
                mode_id==2?"OTA REBOOTING: uruchamianie ponownie w trybie BOOTLOADER...\n":
                mode_id==3?"OTA POWEROFF: wyłączanie tabletu...\n":
                "OTA REBOOTING: restart tabletu...\n";
 atomic(run_dir,"ota-status.txt",st);
 pid_t p=fork();
 if(!p){
  if(listener>=0)close(listener);
  if(active_client>=0)close(active_client);
  alarm(15);
  if(test_mode){
   atomic(run_dir,"test-reboot-cmd.txt",
          mode_id==1?"REBOOT_RECOVERY\n":mode_id==2?"REBOOT_BOOTLOADER\n":mode_id==3?"POWEROFF\n":"REBOOT\n");
   _exit(0);
  }
  const char *mode=mode_id==1?"recovery\n":mode_id==2?"bootloader\n":"normal\n";
  int rfd=open("/sys/bus/platform/devices/c100000c.clock-controller/rtc_reboot_mode",O_WRONLY|O_NOFOLLOW|O_CLOEXEC);
  if(rfd>=0){
   ssize_t w=write(rfd,mode,strlen(mode));
   (void)w;
   close(rfd);
  }
  sync();
  usleep(350000);
  sync();
  if(mode_id==3){
   (void)reboot(LINUX_REBOOT_CMD_POWER_OFF);
   execl("/bin/busybox","busybox","poweroff","-f",(char*)NULL);
   atomic(run_dir,"ota-status.txt","OTA POWEROFF FAILED: poweroff syscall returned\n");
   _exit(1);
  }
#if defined(SYS_reboot) && defined(LINUX_REBOOT_CMD_RESTART2)
  if(mode_id==1)
   (void)syscall(SYS_reboot,LINUX_REBOOT_MAGIC1,LINUX_REBOOT_MAGIC2,LINUX_REBOOT_CMD_RESTART2,"recovery");
  else if(mode_id==2)
   (void)syscall(SYS_reboot,LINUX_REBOOT_MAGIC1,LINUX_REBOOT_MAGIC2,LINUX_REBOOT_CMD_RESTART2,"bootloader");
#endif
  (void)reboot(LINUX_REBOOT_CMD_RESTART);
  execl("/bin/busybox","busybox","reboot","-f",(char*)NULL);
  atomic(run_dir,"ota-status.txt","OTA REBOOT FAILED: reboot syscall returned\n");
  _exit(1);
 }
 if(p<0)return -1;
 return 0;
}
static void ota_local_action(int listener){
 char body[128],id[40]="",cmd[28]="";int pos=0;
 int claimed=ota_action_claim(body,sizeof body);
 if(claimed<=0)return;
 char *nl=strchr(body,'\n');if(nl){if(nl[1])return;*nl=0;}
 if(sscanf(body,"PD10OTA 1 %39s %27s%n",id,cmd,&pos)!=2||body[pos]||!alarm_action_token(id))return;
 if(!strcmp(cmd,"REBOOT")||!strcmp(cmd,"REBOOT_RECOVERY")||!strcmp(cmd,"REBOOT_BOOTLOADER")||!strcmp(cmd,"POWEROFF")){
  int rm=!strcmp(cmd,"REBOOT_RECOVERY")?1:!strcmp(cmd,"REBOOT_BOOTLOADER")?2:!strcmp(cmd,"POWEROFF")?3:0;
  int rc=ota_start_reboot(listener,rm);
  ota_action_response(id,rc==0?"QUEUED":rc==-2?"BUSY":"FAILED");
  return;
 }
 int mode=-1;
 if(!strcmp(cmd,"CHECK"))mode=0;
 else if(!strcmp(cmd,"APPLY"))mode=1;
 else if(!strcmp(cmd,"FLASH_RECOVERY"))mode=2;
 else if(!strcmp(cmd,"FLASH_FULL_SYSTEM"))mode=6;
 else if(!strcmp(cmd,"SMB_CHECK"))mode=3;
 else if(!strcmp(cmd,"SMB_APPLY"))mode=4;
 else if(!strcmp(cmd,"SMB_FLASH_RECOVERY"))mode=5;
 else if(!strcmp(cmd,"SMB_FLASH_FULL_SYSTEM"))mode=7;
 else {ota_action_response(id,"FAILED");return;}
 if(!myip[0]){ota_action_response(id,"OFFLINE");atomic(run_dir,"ota-status.txt","OTA OFFLINE: connect Wi-Fi first\n");return;}
 if(ota_job>0){ota_action_response(id,"BUSY");return;}
 int rc=ota_start_worker(listener,mode);
 ota_action_response(id,rc==0?"QUEUED":rc==-2?"BUSY":"FAILED");
}

static void export_config(int fd){int x=dup(fd);if(x<0)return;FILE*f=fdopen(x,"w");if(!f){close(x);return;}fputs("HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\nContent-Type: text/plain\r\nContent-Disposition: attachment; filename=nano-home.conf\r\n\r\n",f);fprintf(f,"cast=%s\nics=%s\nradio=%s\nlat=%s\nlon=%s\nspotify_client=%s\nspotify_redirect=%s\nspotify_device=%s\nspotify_uri=%s\nspotify_query=%s\nsmb_enabled=%d\nsmb_share=%s\nsmb_ota_share=%s\nsmb_user=%s\nsmb_photo_enabled=%d\nsmb_photo_share=%s\nsmb_photo_user=%s\nha_host=%s\nha_port=%d\nhour=%d\nminute=%d\ndays=%d\nvolume=%d\nalarm=%d\nsource=%d\ntrack=%d\ncast_music_volume=%d\nlocal_volume=%d\n",cfg.cast,cfg.ics,cfg.radio,cfg.lat,cfg.lon,cfg.spotify_client,cfg.spotify_redirect,cfg.spotify_device,cfg.spotify_uri,cfg.spotify_query,cfg.smb_enabled,cfg.smb_share,cfg.smb_ota_share,cfg.smb_user,cfg.smb_photo_enabled,cfg.smb_photo_share,cfg.smb_photo_user,cfg.ha_host,cfg.ha_port,cfg.hour,cfg.minute,cfg.days,cfg.volume,cfg.alarm,cfg.source,cfg.track,cfg.cast_music_volume,cfg.local_volume);fclose(f);}

/* All tokens are validated before cfg or jobs change. Unknown/duplicate
 * names are rejected, but valid fields survive a validation error. */
static int form_value(struct config *c,const char *k,char *v){
 while(*v==' '||*v=='\t')v++;
 size_t len=strlen(v);while(len&&(v[len-1]==' '||v[len-1]=='\t'))v[--len]=0;
 if(!strcmp(k,"lat")||!strcmp(k,"lon")){
  char *comma=strchr(v,',');if(comma&&!strchr(v,'.')&&!strchr(comma+1,','))*comma='.';
 }
 if(!strcmp(k,"ics")&&!*v)return 1;
 return config_value(c,k,v);
}
static int apply_form(char*body,char*action,size_t n,struct config*draft,const char**message,const char**callback){
 struct config next=cfg;char csrf[40]="",smb_pass_new[129]="",smb_photo_pass_new[129]="",ha_token_new[256]="",web_pass_new[65]="";action[0]=0;char*save;
 *callback=NULL;
 const char *names[]={"csrf","action","cast","ics","radio","lat","lon","hour","minute","days","volume","alarm","source","track","spotify_client","spotify_redirect","spotify_device","spotify_uri","spotify_query","spotify_callback","smb_enabled","smb_share","smb_user","smb_pass","smb_ota_share","ha_host","ha_port","ha_token","smb_photo_enabled","smb_photo_share","smb_photo_user","smb_photo_pass","web_pass_new"};
 const char *errors[]={"Invalid CSRF token","Invalid action","Invalid cast: enter an IPv4 address","Invalid ics: use Google Calendar private HTTPS iCal URL","Invalid radio URL","Invalid lat: -90..90","Invalid lon: -180..180","Invalid hour: 0..23","Invalid minute: 0..59","Invalid days: 1..127","Invalid volume: 1..70","Invalid alarm: 0 or 1","Invalid source: 0, 1, 2 or 3","Invalid track: 1..128","Invalid Spotify Client ID","Invalid Spotify loopback redirect URI","Invalid Spotify device ID","Invalid Spotify track/playlist/album/artist URI","Invalid Spotify search query","Invalid Spotify callback","Invalid smb_enabled: 0 or 1","Invalid SMB share: use \\\\host\\share[\\folder]","Invalid SMB username","Invalid SMB password","Invalid SMB OTA share: use \\\\host\\share[\\folder]","Invalid Home Assistant host/IP","Invalid Home Assistant port: 1..65535","Invalid Home Assistant token","Invalid smb_photo_enabled: 0 or 1","Invalid SMB photo share: use \\\\host\\share[\\folder]","Invalid SMB photo username","Invalid SMB photo password","Invalid panel password (4-64 ASCII chars)"};
 uint64_t seen=0;unsigned fields=0;const char *invalid=NULL;int cast_submitted=0,smb_pass_set=0,smb_photo_pass_set=0,ha_token_set=0,web_pass_set=0;
 *draft=cfg;*message="Invalid form";
#define ZERO_FORM_SECRETS() do{smb_zero(smb_pass_new,sizeof smb_pass_new);smb_zero(smb_photo_pass_new,sizeof smb_photo_pass_new);smb_zero(ha_token_new,sizeof ha_token_new);smb_zero(web_pass_new,sizeof web_pass_new);}while(0)
 for(char*t=strtok_r(body,"&",&save);t;t=strtok_r(NULL,"&",&save)){
  if(++fields>44){ZERO_FORM_SECRETS();return 403;}
  char*v=strchr(t,'=');if(!v){ZERO_FORM_SECRETS();return 403;}*v++=0;
  if(!url_decode(t)||!url_decode(v)){ZERO_FORM_SECRETS();return 403;}
  unsigned i;for(i=0;i<sizeof names/sizeof *names;i++)if(!strcmp(t,names[i]))break;
  if(i==sizeof names/sizeof *names){invalid="Unknown settings field";continue;}
  if(seen&(1ULL<<i)){if(i==0){ZERO_FORM_SECRETS();*message="Duplicate CSRF token. Reload the panel.";return 403;}invalid="Duplicate settings field";continue;}
  seen|=1ULL<<i;
  if(i==0){if(strlen(v)>=sizeof csrf){ZERO_FORM_SECRETS();*message="Invalid CSRF token. Reload the panel.";return 403;}strcpy(csrf,v);}
  else if(i==1){if(strlen(v)>=n){invalid=errors[i];continue;}strcpy(action,v);}
  else if(i==19){if(strlen(v)>=1900||!safe_value(v,1900)){if(!invalid)invalid=errors[i];}else *callback=v;}
  else if(i==23){
   if(*v){
    if(!smb_pass_ok(v)){if(!invalid)invalid=errors[i];}
    else {size_t plen=strlen(v);if(plen<sizeof smb_pass_new){memcpy(smb_pass_new,v,plen+1);smb_pass_set=1;}}
    smb_zero(v,strlen(v));
   }
  }
  else if(i==27){
   if(*v){
    if(!ha_token_ok(v)){if(!invalid)invalid=errors[i];}
    else {size_t tlen=strlen(v);if(tlen<sizeof ha_token_new){memcpy(ha_token_new,v,tlen+1);ha_token_set=1;}}
    smb_zero(v,strlen(v));
   }
  }
  else if(i==31){
   if(*v){
    if(!smb_pass_ok(v)){if(!invalid)invalid=errors[i];}
    else {size_t plen=strlen(v);if(plen<sizeof smb_photo_pass_new){memcpy(smb_photo_pass_new,v,plen+1);smb_photo_pass_set=1;}}
    smb_zero(v,strlen(v));
   }
  }
  else if(i==32){
   if(*v){
    if(!web_pass_ok(v)){if(!invalid)invalid=errors[i];}
    else {size_t plen=strlen(v);if(plen<sizeof web_pass_new){memcpy(web_pass_new,v,plen+1);web_pass_set=1;}}
    smb_zero(v,strlen(v));
   }
  }
  else {if(i==2)cast_submitted=1;if(!form_value(&next,t,v)&&!invalid)invalid=errors[i];}
 }
 if(!(seen&1ULL)||!equal(csrf,secret)){ZERO_FORM_SECRETS();*message="Invalid or expired CSRF token. Reload the panel and use the current PIN.";return 403;}
 /* Pressing Enter can submit without the clicked button. Default to SAVE,
  * never to a network/media action. */
 if(!(seen&2ULL)){if(n<5){ZERO_FORM_SECRETS();return 403;}strcpy(action,"save");}
 if(!strcmp(action,"save")&&*callback&&**callback)strcpy(action,"spotify_callback");
 if(!strcmp(action,"spotify_callback")&&(!*callback||!**callback))invalid="Paste the full Spotify redirect callback URL.";
 const char*valid[]={"save","sync","discover","mp3","radio","pause","play","stop","volume","snooze","clearics","bench","smb_upload","smb_clear_pass","smb_photo_fetch","smb_photo_clear_pass","web_clear_pass","ha_refresh","ha_clear_token","ota_check","ota_apply","ota_flash_recovery","ota_flash_full_system","ota_smb_check","ota_smb_apply","ota_smb_flash_recovery","ota_smb_flash_full_system","ota_reboot","ota_reboot_recovery","sd_backup_config","spotify_auth","spotify_callback","spotify_disconnect","spotify_devices","spotify_playlists","spotify_saved","spotify_search","spotify_select","spotify_transfer","spotify_play","spotify_pause","spotify_next","spotify_previous","spotify_state"};
 int ok=0;for(size_t i=0;i<sizeof valid/sizeof *valid;i++)if(!strcmp(action,valid[i]))ok=1;
 if(!ok&&!invalid)invalid="Invalid action";
 /* An unchanged speaker from a previous WLAN must not prevent unrelated
  * settings saves; actual Cast dispatch still checks local_ip(). */
 if(cast_submitted&&strcmp(next.cast,cfg.cast)&&next.cast[0]&&!local_ip(next.cast)){
  snprintf(next.cast,sizeof next.cast,"%s",cfg.cast);if(!invalid)invalid="Invalid cast: select a receiver on the local network";
 }
 *draft=next;
 if(invalid){ZERO_FORM_SECRETS();*message=invalid;return 422;}
 if(alarm_active&&(!strcmp(action,"mp3")||!strcmp(action,"radio")||!strcmp(action,"play")||!strcmp(action,"pause"))){ZERO_FORM_SECRETS();*message="Alarm has priority; dismiss it before starting other playback.";return 422;}
 if(spotify_job>0&&(!strncmp(action,"spotify_",8)||strcmp(cfg.spotify_client,next.spotify_client)||strcmp(cfg.spotify_redirect,next.spotify_redirect)||strcmp(cfg.spotify_device,next.spotify_device)||strcmp(cfg.spotify_uri,next.spotify_uri)||strcmp(cfg.spotify_query,next.spotify_query)||(music_job.active&&music_job.cast&&(strcmp(cfg.cast,next.cast)||strcmp(cfg.radio,next.radio)||cfg.track!=next.track)))){ZERO_FORM_SECRETS();*message="Spotify request in progress; wait for its result and reload the panel.";return 422;}
 if(music_job.active&&music_job.cast&&(!strcmp(action,"mp3")||!strcmp(action,"radio")||!strcmp(action,"play")||!strcmp(action,"pause")||!strcmp(action,"volume"))){ZERO_FORM_SECRETS();*message="Google Cast request in progress; wait or press Stop.";return 422;}
 if((alarm_config_job>0||smb_config_job>0)&&(memcmp(&cfg,&next,sizeof cfg)||!strcmp(action,"save")||smb_pass_set||!strcmp(action,"smb_clear_pass")||smb_photo_pass_set||!strcmp(action,"smb_photo_clear_pass")||ha_token_set||!strcmp(action,"ha_clear_token")||web_pass_set||!strcmp(action,"web_clear_pass"))){
  if(!strcmp(action,"stop")||!strcmp(action,"snooze")){next=cfg;*draft=cfg;smb_pass_set=0;smb_photo_pass_set=0;ha_token_set=0;web_pass_set=0;}
  else {ZERO_FORM_SECRETS();*message="Another settings save is still running; reload before saving again.";return 503;}
 }
 if(!strcmp(action,"clearics"))next.ics[0]=0;
 struct config previous=cfg;cfg=next;
 int ics_changed=strcmp(previous.ics,next.ics)!=0||!strcmp(action,"clearics");
 int location_changed=strcmp(previous.lat,next.lat)!=0||strcmp(previous.lon,next.lon)!=0;
 int smb_changed=previous.smb_enabled!=next.smb_enabled||strcmp(previous.smb_share,next.smb_share)!=0||strcmp(previous.smb_user,next.smb_user)!=0||smb_pass_set||!strcmp(action,"smb_clear_pass");
 int smb_photo_changed=previous.smb_photo_enabled!=next.smb_photo_enabled||strcmp(previous.smb_photo_share,next.smb_photo_share)!=0||strcmp(previous.smb_photo_user,next.smb_photo_user)!=0||smb_photo_pass_set||!strcmp(action,"smb_photo_clear_pass");
 if(strcmp(previous.spotify_client,next.spotify_client)||strcmp(previous.spotify_redirect,next.spotify_redirect)){spotify_state[0]=spotify_verifier[0]=spotify_auth_url[0]=0;spotify_pending_until=0;music_native_clear();}
 if(ics_changed){
  if(sync_job>0){kill(sync_job,SIGKILL);while(waitpid(sync_job,NULL,0)<0&&errno==EINTR){}sync_job=0;}
  if(agenda_job>0){kill(agenda_job,SIGKILL);while(waitpid(agenda_job,NULL,0)<0&&errno==EINTR){}agenda_job=0;}
  if(clear_google_cache()){cfg=previous;ZERO_FORM_SECRETS();*message="ICS changed, but cached calendar data could not be removed.";return 500;}
  want_sync=1;agenda_refresh();
 }
 if(location_changed){if(sync_job>0){kill(sync_job,SIGKILL);while(waitpid(sync_job,NULL,0)<0&&errno==EINTR){}sync_job=0;}if(reset_weather_state()){cfg=previous;ZERO_FORM_SECRETS();*message="Location changed, but weather status could not be updated.";return 500;}want_sync=1;}
 int write_result=0,pass_result=0,photo_pass_res=0,ha_tok_res=0,web_pw_res=0;
 int save_config=!strcmp(action,"save")||!strcmp(action,"sd_backup_config")||!strcmp(action,"ha_refresh")||!strcmp(action,"smb_photo_fetch")||strcmp(previous.cast,next.cast)||strcmp(previous.ics,next.ics)||strcmp(previous.radio,next.radio)||strcmp(previous.lat,next.lat)||strcmp(previous.lon,next.lon)||strcmp(previous.spotify_client,next.spotify_client)||strcmp(previous.spotify_redirect,next.spotify_redirect)||strcmp(previous.spotify_device,next.spotify_device)||strcmp(previous.spotify_uri,next.spotify_uri)||strcmp(previous.spotify_query,next.spotify_query)||previous.smb_enabled!=next.smb_enabled||strcmp(previous.smb_share,next.smb_share)||strcmp(previous.smb_ota_share,next.smb_ota_share)||strcmp(previous.smb_user,next.smb_user)||previous.smb_photo_enabled!=next.smb_photo_enabled||strcmp(previous.smb_photo_share,next.smb_photo_share)||strcmp(previous.smb_photo_user,next.smb_photo_user)||strcmp(previous.ha_host,next.ha_host)||previous.ha_port!=next.ha_port||previous.hour!=next.hour||previous.minute!=next.minute||previous.days!=next.days||previous.volume!=next.volume||previous.alarm!=next.alarm||previous.source!=next.source||previous.track!=next.track;
 if(save_config){write_result=config_save();if(write_result!=-1)alarm_config_advance();}
 if(write_result==-1){cfg=previous;ZERO_FORM_SECRETS();if(ics_changed)want_sync=1;*message="Settings not saved: storage write failed (check overlay/state).";return 500;}
 if(!strcmp(action,"smb_clear_pass"))pass_result=smb_pass_remove();
 else if(smb_pass_set)pass_result=smb_pass_save(smb_pass_new);
 if(!strcmp(action,"smb_photo_clear_pass"))photo_pass_res=smb_photo_pass_remove();
 else if(smb_photo_pass_set)photo_pass_res=smb_photo_pass_save(smb_photo_pass_new);
 if(!strcmp(action,"ha_clear_token"))ha_tok_res=ha_token_remove();
 else if(ha_token_set)ha_tok_res=ha_token_save(ha_token_new);
 if(!strcmp(action,"web_clear_pass"))web_pw_res=web_pass_remove();
 else if(web_pass_set)web_pw_res=web_pass_save(web_pass_new);
 ZERO_FORM_SECRETS();
#undef ZERO_FORM_SECRETS
 if(pass_result==-1||photo_pass_res==-1||ha_tok_res==-1||web_pw_res==-1){*message="Secret/token could not be saved: check persistent /etc storage.";return 500;}
 ha_host_publish();
 if(smb_changed){
  smb_settings_advance();smb_last_sig=0;next_smb_upload=0;
  if(!cfg.smb_enabled)atomic(run_dir,"smb-log-status.txt","SMB LOGS OFF: disabled in settings\n");
 }
 if(smb_photo_changed){
  next_smb_photo=0;
  if(!cfg.smb_photo_enabled)atomic(run_dir,"smb-photo-status.txt","SMB PHOTO OFF: wyłączone w ustawieniach\n");
 }
 if(previous.track!=next.track)served_track=0;
 if(strcmp(previous.spotify_device,cfg.spotify_device)){
  music_spotify_name[0]=music_volume_device[0]=0;music_spotify_volume=music_supports_volume=-1;
 }
 if(strcmp(previous.cast,cfg.cast))music_cast_name[0]=0;
 (void)music_selection();
 if(write_result==-2||pass_result==-2){char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);(void)atomic(run_dir,"cast-track",track);*message="Settings written but storage sync failed; durability is uncertain.";return 500;}
 return 0;
}
static unsigned bad_auth=0;static time_t bad_since=0;
static long long monotonic_ms(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;return t.tv_sec*1000LL+t.tv_nsec/1000000;}
static ssize_t recv_until(int fd,void*data,size_t size,long long deadline){
 while(!dying){
  long long now=monotonic_ms(),left=deadline-now;
  if(now<0||left<=0){errno=ETIMEDOUT;return -1;}
  struct pollfd wait={.fd=fd,.events=POLLIN};int ready=poll(&wait,1,left>INT_MAX?INT_MAX:(int)left);
  if(ready<0&&errno==EINTR)continue;
  if(ready<=0){if(!ready)errno=ETIMEDOUT;return -1;}
  ssize_t got=recv(fd,data,size,MSG_DONTWAIT);
  if(got<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
  return got;
 }
 errno=EINTR;return -1;
}
static void handle(int fd,int listener,const char*peer){char buf[16385],method[8],target[160],version[16],host[64],expected[64],v[512];if(!local_ip(peer))return;sock_timeout(fd,2);long long started=monotonic_ms();if(started<0)return;long long deadline=started+2000;size_t n=0;char*end=NULL;while(n<8192&&!end){ssize_t z=recv_until(fd,buf+n,8192-n,deadline);if(z<=0)return;n+=(size_t)z;buf[n]=0;end=strstr(buf,"\r\n\r\n");}if(!end||sscanf(buf,"%7s %159s %15s",method,target,version)!=3||strncmp(version,"HTTP/1.",7)){reply(fd,400,"Bad Request",NULL,"Bad request");return;}size_t header=(size_t)(end-buf)+4;snprintf(expected,sizeof expected,"%s:%u",myip,webport);if(!hdr(buf,"Host",host,sizeof host)||strcmp(host,expected)){reply(fd,400,"Bad Request",NULL,"Use the tablet IP and port");return;}int get=!strcmp(method,"GET"),head=!strcmp(method,"HEAD"),post=!strcmp(method,"POST");char media_path[64];snprintf(media_path,sizeof media_path,"/media/%s",media_token);if(equal(target,media_path)&&served_track&&served_track==current_track()&&!strcmp(method,"OPTIONS")){reply(fd,204,"No Content","Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, HEAD, OPTIONS\r\nAccess-Control-Allow-Headers: Range\r\n","");return;}if((get||head)&&equal(target,media_path)&&served_track&&served_track==current_track()){if(media_jobs>=4){reply(fd,503,"Busy",NULL,"Too many streams");return;}pid_t p=fork();if(!p){close(listener);alarm(120);sock_timeout(fd,8);serve_mp3(fd,buf,head);close(fd);_exit(0);}if(p>0)media_jobs++;else reply(fd,503,"Busy",NULL,"Cannot serve media");return;}
 if(get&&!strcmp(target,"/login")){web_login_page(fd,200,NULL,web_pass_has());return;}
 if(post&&!strcmp(target,"/logout")){reply(fd,303,"See Other","Set-Cookie: pd10_session=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0\r\nLocation: /login\r\n","Logged out");return;}
 if(post&&!strcmp(target,"/login")){
  if(mono_time()-bad_since>60){bad_since=mono_time();bad_auth=0;}
  if(bad_auth>8){web_login_page(fd,429,"Zbyt wiele prób logowania — spróbuj za minutę.",web_pass_has());return;}
  if(!hdr(buf,"Content-Type",v,sizeof v)||strncasecmp(v,"application/x-www-form-urlencoded",33)||!hdr(buf,"Content-Length",v,sizeof v)){reply(fd,400,"Bad Request",NULL,"Expected form");return;}
  int length=0;if(!number(v,1,512,&length)||header+(size_t)length>=sizeof buf){reply(fd,413,"Payload Too Large",NULL,"Form too large");return;}
  while(n<header+(size_t)length){ssize_t z=recv_until(fd,buf+n,header+(size_t)length-n,deadline);if(z<=0)return;n+=(size_t)z;}
  buf[header+(size_t)length]=0;
  char pw[128]="";char *sv=NULL;
  for(char*tk=strtok_r(buf+header,"&",&sv);tk;tk=strtok_r(NULL,"&",&sv)){
   char*eq=strchr(tk,'=');if(!eq)continue;*eq++=0;
   if(url_decode(tk)&&url_decode(eq)&&!strcmp(tk,"password")&&strlen(eq)<sizeof pw)snprintf(pw,sizeof pw,"%s",eq);
  }
  smb_zero(buf+header,(size_t)length);
  int ok=web_pass_verify(pw);
  smb_zero(pw,sizeof pw);
  if(!ok){++bad_auth;web_login_page(fd,401,"Nieprawidłowe hasło lub PIN.",web_pass_has());return;}
  bad_auth=0;
  char extra[192];
  snprintf(extra,sizeof extra,"Set-Cookie: pd10_session=%s; HttpOnly; SameSite=Strict; Path=/\r\nLocation: /\r\n",session_token);
  reply(fd,303,"See Other",extra,"OK");
  return;
 }
 if(mono_time()-bad_since>60){bad_since=mono_time();bad_auth=0;}
 {
  int basic_ok=hdr(buf,"Authorization",v,sizeof v)&&!strncmp(v,"Basic ",6)&&equal(v+6,auth);
  int sess_ok=cookie_session_ok(buf);
  if(!basic_ok&&!sess_ok){
   if(++bad_auth>8){reply(fd,429,"Too Many Requests",NULL,"Try in one minute");return;}
   if(get&&!strcmp(target,"/")&&hdr(buf,"Accept",v,sizeof v)&&strstr(v,"text/html")){
    web_login_page(fd,401,NULL,web_pass_has());return;
   }
   reply(fd,401,"Unauthorized","WWW-Authenticate: Basic realm=\"Nano Home\"\r\n","Login: nano / PIN shown on tablet");return;
  }
 }
 bad_auth=0;
 if(get&&!strcmp(target,"/")){panel(fd);return;}if(get&&!strcmp(target,"/?saved=1")){panel_view(fd,200,"Settings saved.",&cfg);return;}
 if(get&&!strcmp(target,"/boot-log")){char p[PATH_MAX],log[8193];if(!path(p,sizeof p,run_dir,"boot-timing.txt")){reply(fd,404,"Not Found",NULL,"No boot log");return;}int f=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);struct stat st;if(f<0||fstat(f,&st)||!S_ISREG(st.st_mode)){if(f>=0)close(f);reply(fd,404,"Not Found",NULL,"No boot log");return;}ssize_t got=read(f,log,sizeof log-1);close(f);if(got<0){reply(fd,500,"Internal Server Error",NULL,"Cannot read boot log");return;}log[got]=0;reply(fd,200,"OK","Content-Disposition: attachment; filename=PD10-boot.log\r\n",log);return;}if(get&&!strcmp(target,"/config")){export_config(fd);return;}if(!post||strcmp(target,"/action")){reply(fd,404,"Not Found",NULL,"Not found");return;}
 if(hdr(buf,"Origin",v,sizeof v)){char origin[80];snprintf(origin,sizeof origin,"http://%s",expected);if(strcmp(v,origin)){reply(fd,403,"Forbidden",NULL,"Origin denied");return;}}
 if(!hdr(buf,"Content-Type",v,sizeof v)||strncasecmp(v,"application/x-www-form-urlencoded",33)||!hdr(buf,"Content-Length",v,sizeof v)){reply(fd,400,"Bad Request",NULL,"Expected form");return;}int length;if(!number(v,1,8192,&length)||header+(size_t)length>=sizeof buf){reply(fd,413,"Payload Too Large",NULL,"Form too large");return;}while(n<header+(size_t)length){ssize_t z=recv_until(fd,buf+n,header+(size_t)length-n,deadline);if(z<=0)return;n+=(size_t)z;}buf[header+(size_t)length]=0;if(memchr(buf+header,0,(size_t)length)){reply(fd,400,"Bad Request",NULL,"Invalid body");return;}char action[32];struct config draft;const char*message=NULL,*callback=NULL;int form=apply_form(buf+header,action,sizeof action,&draft,&message,&callback);if(form){smb_zero(buf+header,(size_t)length);if(form==403)panel_view(fd,403,message,&cfg);else panel_view(fd,form,message,&draft);return;}
 if(!strcmp(action,"bench")){atomic(run_dir,"sd-benchmark.txt","SD queued until local ownership\n");atomic(run_dir,"emmc-benchmark.txt","eMMC queued\n");atomic(run_dir,"sd-benchmark-request","1\n");atomic(run_dir,"emmc-benchmark-request","1\n");}else if(!strcmp(action,"ha_refresh")){(void)ha_start_worker(listener,"refresh",cfg.ha_host,NULL,"");}else if(!strcmp(action,"smb_photo_fetch")){if(smb_start_photo(listener,1)!=0&&smb_photo_job>0)want_smb_photo=1;}else if(!strcmp(action,"sd_backup_config")){atomic(run_dir,"sd-config-backup.txt","SD VAULT QUEUED: oczekiwanie na kartę SD (odłącz USB, wymagany PD10-LOG.OK)\n");atomic(run_dir,"sd-config-backup-request","1\n");}else if(!strcmp(action,"smb_upload")){if(smb_start_upload(listener,1)!=0&&smb_upload_job>0)want_smb_upload=1;}else if(!strcmp(action,"ota_reboot")||!strcmp(action,"ota_reboot_recovery")){(void)ota_start_reboot(listener,!strcmp(action,"ota_reboot_recovery"));}else if(!strcmp(action,"ota_check")||!strcmp(action,"ota_apply")||!strcmp(action,"ota_flash_recovery")||!strcmp(action,"ota_smb_check")||!strcmp(action,"ota_smb_apply")||!strcmp(action,"ota_smb_flash_recovery")){int m=!strcmp(action,"ota_smb_flash_recovery")?5:!strcmp(action,"ota_smb_apply")?4:!strcmp(action,"ota_smb_check")?3:!strcmp(action,"ota_flash_recovery")?2:!strcmp(action,"ota_apply")?1:0;(void)ota_start_worker(listener,m);}else if(!strcmp(action,"sync")||!strcmp(action,"clearics"))want_sync=1;else if(!strcmp(action,"discover"))schedule_sync(listener,1);else if(!strcmp(action,"mp3")||!strcmp(action,"radio"))start_cast(listener,"load",!strcmp(action,"radio"),0);else if(!strcmp(action,"stop")||!strcmp(action,"snooze")){if(music_job.active&&music_job.cast)music_native_cancel("Music request stopped by user.\n");int stop_remote=!alarm_active||alarm_remote_requested;if(!strcmp(action,"snooze")&&alarm_active){snooze_at=mono_time()+300;atomic(run_dir,"alarm-status.txt","ALARM SNOOZED 5 min\n");}else{snooze_at=0;atomic(run_dir,"alarm-status.txt","ALARM STOPPED\n");}alarm_active=0;alarm_cast_pending=0;alarm_retry_at=0;stop_alarm_tone();alarm_pcm_priority(0);alarm_remote_requested=0;if(stop_remote)start_cast(listener,"stop",0,0);}else if(!strcmp(action,"pause")||!strcmp(action,"play")||!strcmp(action,"volume"))start_cast(listener,action,0,0);
 else if(!strncmp(action,"spotify_",8)){
  if(!strcmp(action,"spotify_auth")||!strcmp(action,"spotify_disconnect")){
   (void)spotify_action(action);
  }else if(spotify_start_worker(listener,action,callback)){
   smb_zero(buf+header,(size_t)length);
   reply(fd,503,"Busy",NULL,"Spotify worker unavailable; retry.");return;
  }
 }
 smb_zero(buf+header,(size_t)length);
 reply(fd,303,"See Other","Location: /?saved=1\r\n","Saved");}
static int network_address(char*out,size_t n){if(test_mode){char unavailable[PATH_MAX];if(path(unavailable,sizeof unavailable,run_dir,"test-network-offline")&&access(unavailable,F_OK)==0)return 0;snprintf(out,n,"127.0.0.1");mask=0xffffffffU;return 1;}char ip[32];if(!line(run_dir,"lease.wlan0",ip,sizeof ip)||!ipv4(ip))return 0;int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(fd<0)return 0;struct ifreq ifr={0};snprintf(ifr.ifr_name,sizeof ifr.ifr_name,"wlan0");int ok=ioctl(fd,SIOCGIFNETMASK,&ifr)==0;struct sockaddr_in a;memcpy(&a,&ifr.ifr_netmask,sizeof a);if(ok)mask=ntohl(a.sin_addr.s_addr);if(ok){ok=ioctl(fd,SIOCGIFADDR,&ifr)==0;memcpy(&a,&ifr.ifr_addr,sizeof a);char actual[16];if(!inet_ntop(AF_INET,&a.sin_addr,actual,sizeof actual)||strcmp(ip,actual))ok=0;}close(fd);if(!ok||!mask||strlen(ip)>=n)return 0;strcpy(out,ip);return 1;}
static int listen_on(void){int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);if(fd<0)return -1;int yes=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(webport)};inet_pton(AF_INET,myip,&a.sin_addr);if(bind(fd,(void*)&a,sizeof a)||listen(fd,8)){close(fd);return -1;}return fd;}
static void screen_info(void){char b[96];if(*myip)snprintf(b,sizeof b,"http://%s:%u\nPIN %s (login nano)\n",myip,webport,pin);else snprintf(b,sizeof b,"Network settings: waiting for Wi-Fi\n");atomic(run_dir,"net-display.txt",b);}
/* The native UI writes one whitelisted action into a root-owned mailbox.
 * Claim by rename before reading: a new UI request can be published safely.
 * This interface accepts no paths, credentials, command arguments or shell. */
static void local_music_action(int listener){
 char request[PATH_MAX],claimed[PATH_MAX],action[512];struct stat st;
 if(!path(request,sizeof request,run_dir,"music-action")||
    !path(claimed,sizeof claimed,run_dir,"music-action.reading"))return;
 if(lstat(request,&st)){if(errno!=ENOENT)music_message("Cannot read music request.\n");return;}
 if(S_ISDIR(st.st_mode)){music_message("Invalid music request: expected a private regular file.\n");return;}
 if(rename(request,claimed)){music_message("Cannot claim music request.\n");return;}
 int valid=lstat(claimed,&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
           (st.st_mode&07777)==0600&&st.st_size>0&&st.st_size<(off_t)sizeof action;
 int size=valid?read_bounded(run_dir,"music-action.reading",action,sizeof action):-1;
 (void)unlink(claimed);
 if(size<=0||memchr(action,0,(size_t)size)){
  music_message("Invalid music request: expected a private regular file.\n");return;
 }
 if(action[size-1]=='\n')action[--size]=0;
 if(!strncmp(action,"PD10MUSIC ",10)){music_native_request(action,listener);return;}
 const char*allowed[]={"spotify_play","spotify_pause","spotify_next","spotify_previous",
  "spotify_state","spotify_devices","spotify_playlists","spotify_saved"};
 unsigned selected;for(selected=0;selected<sizeof allowed/sizeof *allowed;selected++)
  if(!strcmp(action,allowed[selected]))break;
 if(selected==sizeof allowed/sizeof *allowed){music_message("Invalid music action.\n");return;}
 if(alarm_active&&selected<4){music_message("Alarm has priority; dismiss it before changing playback.\n");return;}
 if(!myip[0]){music_message("Connect Wi-Fi before using Spotify.\n");return;}
 if(spotify_job>0){music_message("Spotify busy; wait for its result and tap again.\n");return;}
 struct spotify_tokens token={0};
 int linked=cfg.spotify_client[0]&&spotify_token_load(&token)&&!strcmp(token.client,cfg.spotify_client);
 memset(&token,0,sizeof token);
 if(!linked){music_message("Authorize Spotify in the web panel first.\n");return;}
 if(spotify_start_worker(listener,action,NULL))music_message("Spotify request could not start.\n");
}
static void audio_test_requests(int fd){
 char p[PATH_MAX];int pcm=path(p,sizeof p,run_dir,"audio-test-request")&&unlink(p)==0;
 int left=path(p,sizeof p,run_dir,"audio-test-left-request")&&unlink(p)==0;
 int right=path(p,sizeof p,run_dir,"audio-test-right-request")&&unlink(p)==0;
 int late=path(p,sizeof p,run_dir,"audio-test-src2-late-request")&&unlink(p)==0;
 int settled=path(p,sizeof p,run_dir,"audio-test-src2-settled-request")&&unlink(p)==0;
 int matrix=path(p,sizeof p,run_dir,"audio-test-matrix-request")&&unlink(p)==0;
 int hardware=path(p,sizeof p,run_dir,"audio-hardware-test-request")&&unlink(p)==0;
 int selfmp3=path(p,sizeof p,run_dir,"audio-test-mp3-request")&&unlink(p)==0;
 int mic=path(p,sizeof p,run_dir,"audio-test-mic-request")&&unlink(p)==0;
 int cancel=path(p,sizeof p,run_dir,"audio-test-stop-request")&&unlink(p)==0;
 if(cancel){
  if(test_tone_job>0){test_tone_preempted=2;kill(test_tone_job,SIGTERM);atomic(run_dir,"audio-test-status.txt","Stopping audio test\n");}
  else atomic(run_dir,"audio-test-status.txt","No audio test is running\n");
  return;
 }
 int requests=pcm+left+right+hardware+late+settled+matrix+selfmp3+mic;if(!requests)return;
 enum audio_test_kind kind=mic?AUDIO_TEST_MIC:selfmp3?AUDIO_TEST_MP3:hardware?AUDIO_TEST_AMPLIFIER:left?AUDIO_TEST_PCM_LEFT:right?AUDIO_TEST_PCM_RIGHT:late?AUDIO_TEST_PCM_LATE:settled?AUDIO_TEST_PCM_SETTLED:matrix?AUDIO_TEST_MATRIX:AUDIO_TEST_PCM;
 if(alarm_active){atomic(run_dir,"audio-test-status.txt","Audio test rejected: alarm has priority\n");if(!test_tone_job&&requests==1)audio_test_result(kind,"FAILED");return;}
 if(test_tone_job>0){atomic(run_dir,"audio-test-status.txt","Audio test already running; new request ignored\n");return;}
 if(requests!=1){atomic(run_dir,"audio-test-status.txt","Choose one audio test; simultaneous requests ignored\n");return;}
 test_tone_kind=kind;test_tone_preempted=0;
 if(matrix&&path(p,sizeof p,run_dir,"audio-matrix-stage.txt"))unlink(p);
 const char *command=mic?"test-mic":selfmp3?"mp3-play":matrix?"test-tone-matrix":left?"test-tone-left":right?"test-tone-right":late?"test-tone-src2-late":settled?"test-tone-src2-settled":"test-tone";
 const char *test_log=mic?"audio-test-mic.txt":selfmp3?"audio-test-mp3.txt":matrix?"audio-test-matrix.txt":late?"audio-test-src2-late.txt":settled?"audio-test-src2-settled.txt":left?"audio-test-left.txt":right?"audio-test-right.txt":"audio-test.txt";
 char sample[PATH_MAX];struct stat sample_stat;
 const char *mp3=selfmp3?"/etc/pd10-test.mp3":NULL;
 if(matrix&&path(sample,sizeof sample,cache_dir,"music.mp3")&&
    !lstat(sample,&sample_stat)&&S_ISREG(sample_stat.st_mode)&&sample_stat.st_size>0&&sample_stat.st_size<=MAXMP3)
  mp3=sample;
 int rc=hardware?start_amplifier_test(fd):start_pcm_command(fd,command,mp3,NULL,&test_tone_job,test_log);
 if(rc){audio_test_result(kind,"FAILED");test_tone_kind=AUDIO_TEST_NONE;atomic(run_dir,"audio-test-status.txt",hardware?"Amplifier test could not start\n":"Sound test could not start\n");}
 else {audio_test_result(kind,"RUNNING");atomic(run_dir,"audio-test-status.txt",hardware?"Amplifier test running (500 ms); PCM and audibility unverified\n":left?"PCM left channel test running (3 s); audibility unverified\n":right?"PCM right channel test running (3 s); audibility unverified\n":late?"PCM C: SRC2 after AFE enable\n":settled?"PCM D: SRC2 after AFE + 200us\n":matrix?"Audio matrix running: D0/D3/D4/D5\n":selfmp3?"MP3 self-test running (44.1 kHz mono)\n":mic?"Mic test running (2 s, 16 kHz)\n":"Sound test running; audibility unverified\n");}
}
static void offline_actions(int fd){local_music_action(fd);audio_test_requests(fd);alarm_settings_action(fd);smb_settings_action(fd);ota_local_action(fd);char p[PATH_MAX];
 if(path(p,sizeof p,run_dir,"alarm-snooze")&&unlink(p)==0&&alarm_active){
  snooze_at=mono_time()+300;alarm_active=0;alarm_cast_pending=0;alarm_retry_at=0;
  stop_alarm_tone();alarm_pcm_priority(0);atomic(run_dir,"alarm-status.txt","ALARM SNOOZED 5 min\n");
  atomic(run_dir,"alarm-audio-status.txt","Alarm snoozed locally\n");
  if(alarm_remote_requested)start_cast(fd,"stop",0,0);alarm_remote_requested=0;
 }
 if(path(p,sizeof p,run_dir,"alarm-dismiss")&&unlink(p)==0){snooze_at=0;alarm_active=0;alarm_cast_pending=0;alarm_retry_at=0;stop_alarm_tone();alarm_pcm_priority(0);atomic(run_dir,"alarm-status.txt","ALARM STOPPED\n");atomic(run_dir,"alarm-audio-status.txt","Alarm dismissed\n");if(alarm_remote_requested)start_cast(fd,"stop",0,0);alarm_remote_requested=0;}}
static int daemon_run(void){
 if(!create_auth())return 1;config_load();if(!test_mode){
  uint64_t generation;if(random_bytes(&generation,sizeof generation))return 1;
  alarm_config_generation=generation?generation:1;
  if(random_bytes(&generation,sizeof generation))return 1;
  smb_config_generation=generation?generation:1;
 }load_runtime_version();local_volume_publish();(void)alarm_config_publish();(void)smb_settings_publish();ha_host_publish();atomic(run_dir,"smb-log-status.txt",cfg.smb_enabled?"SMB LOGS IDLE: waiting for Wi-Fi\n":"SMB LOGS OFF: disabled in settings\n");atomic(run_dir,"ota-status.txt","OTA IDLE: GitHub rocky57/Mtk (pd10-ota-latest)\n");music_native_clear();alarm_pcm_priority(0);atomic(run_dir,"spotify-worker.txt","IDLE\n");music_message("Music controls ready.\n");
 char weather[256];if(read_bounded(run_dir,"net-weather.txt",weather,sizeof weather)<0&&reset_weather_state())status("Weather status initialization failed\n");
 if(!cfg.ics[0]&&clear_google_cache())status("Google calendar cache cleanup failed\n");
 agenda_refresh();char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);atomic(run_dir,"cast-track",track);screen_info();
 int fd=-1;time_t next_sync=0,next_agenda=0;
 while(!dying){
  reap();ha_poll_requests(fd);yt_poll_requests(fd);media_hub_poll_requests(run_dir,fd,active_client,test_mode,alarm_active);import_sd();time_t now=mono_time();
  static time_t next_vault;
  if(!test_mode&&now>=next_vault){
   next_vault=now+15;
   (void)vault_refresh("/etc",getenv("PD10_EMMC_STATE"));
  }
  char ip[16]="";int have=network_address(ip,sizeof ip);
  if(strcmp(myip,have?ip:"")){if(fd>=0)close(fd);fd=-1;snprintf(myip,sizeof myip,"%s",have?ip:"");screen_info();want_sync=1;cancel_cast();if(music_job.active&&music_job.cast)music_native_cancel("Google Cast stopped: network address changed.\n");if(*myip){smb_last_sig=0;next_smb_upload=0;}else if(cfg.smb_enabled){atomic(run_dir,"smb-log-status.txt","SMB LOGS IDLE: waiting for Wi-Fi\n");}}
  if(*myip&&fd<0){fd=listen_on();if(fd<0)status("Panel bind failed\n");else status("Panel ready / LAN\n");}
  if(fd>=0&&!sync_job&&(want_sync||(!test_mode&&now>=next_sync))){want_sync=0;next_sync=now+(clock_trusted()?900:60);schedule_sync(fd,0);}
  if(*myip&&!smb_upload_job&&(want_smb_upload||(smb_auto_allowed()&&now>=next_smb_upload))){int manual=want_smb_upload;want_smb_upload=0;(void)smb_start_upload(fd,manual);}
  if(*myip&&!smb_photo_job&&(want_smb_photo||(cfg.smb_photo_enabled&&cfg.smb_photo_share[0]&&!test_mode&&now>=next_smb_photo))){int manual=want_smb_photo;want_smb_photo=0;(void)smb_start_photo(fd,manual);}
  if(now>=next_agenda&&!agenda_job){next_agenda=now+30;agenda_job=fork();if(!agenda_job){if(fd>=0)close(fd);alarm(8);agenda_refresh();_exit(0);}if(agenda_job<0)agenda_job=0;}
  alarm_tick(fd);offline_actions(fd);if(fd<0){sleep(1);continue;}
  struct pollfd p={fd,POLLIN,0};if(poll(&p,1,1000)>0&&(p.revents&POLLIN)){struct sockaddr_in a;socklen_t z=sizeof a;int c=accept4(fd,(void*)&a,&z,SOCK_CLOEXEC);if(c>=0){char peer[16]="";inet_ntop(AF_INET,&a.sin_addr,peer,sizeof peer);active_client=c;handle(c,fd,peer);active_client=-1;close(c);}}
 }
 if(fd>=0)close(fd);media_hub_stop(run_dir);radio_local_stop();cancel_cast();stop_alarm_tone();alarm_pcm_priority(0);if(spotify_job>0){kill(spotify_job,SIGKILL);while(waitpid(spotify_job,NULL,0)<0&&errno==EINTR){}spotify_job=0;}if(alarm_config_job>0){kill(alarm_config_job,SIGKILL);while(waitpid(alarm_config_job,NULL,0)<0&&errno==EINTR){}alarm_config_job=0;}if(smb_config_job>0){kill(smb_config_job,SIGKILL);while(waitpid(smb_config_job,NULL,0)<0&&errno==EINTR){}smb_config_job=0;}if(smb_upload_job>0){kill(smb_upload_job,SIGKILL);while(waitpid(smb_upload_job,NULL,0)<0&&errno==EINTR){}smb_upload_job=0;}if(smb_photo_job>0){kill(smb_photo_job,SIGKILL);while(waitpid(smb_photo_job,NULL,0)<0&&errno==EINTR){}smb_photo_job=0;}if(ota_job>0){kill(ota_job,SIGKILL);while(waitpid(ota_job,NULL,0)<0&&errno==EINTR){}ota_job=0;}if(ha_job>0){kill(ha_job,SIGKILL);while(waitpid(ha_job,NULL,0)<0&&errno==EINTR){}ha_job=0;}if(yt_job>0){kill(yt_job,SIGKILL);while(waitpid(yt_job,NULL,0)<0&&errno==EINTR){}yt_job=0;}if(test_tone_job>0)kill(test_tone_job,SIGTERM);if(sync_job>0)kill(sync_job,SIGKILL);if(agenda_job>0)kill(agenda_job,SIGKILL);return 0;
}
#ifndef NANO_LIBRARY
int main(int argc,char**argv){umask(077);setenv("TZ",TZ_WARSAW,1);tzset();signal(SIGPIPE,SIG_IGN);signal(SIGTERM,stop);signal(SIGINT,stop);if(argc==4&&!strcmp(argv[1],"--bench")&&(!strcmp(argv[3],"SD")||!strcmp(argv[3],"eMMC")))return bench_read(argv[2],argv[3]);if(argc!=1){
#ifdef NANO_HOST_TEST
 int p;if(argc!=4||strcmp(argv[1],"--test-server")||!number(argv[3],1024,65535,&p)||strlen(argv[2])>PATH_MAX-32)return 2;test_mode=1;webport=(unsigned short)p;snprintf(run_dir,sizeof run_dir,"%s",argv[2]);snprintf(cache_dir,sizeof cache_dir,"%s",argv[2]);snprintf(settings,sizeof settings,"%s/settings",argv[2]);snprintf(spotify_token_file,sizeof spotify_token_file,"%s/spotify-token",argv[2]);snprintf(smb_secret_file,sizeof smb_secret_file,"%s/smb-secret",argv[2]);snprintf(smb_photo_secret_file,sizeof smb_photo_secret_file,"%s/smb-photo-secret",argv[2]);snprintf(ha_token_file,sizeof ha_token_file,"%s/ha-token",argv[2]);snprintf(web_pass_file,sizeof web_pass_file,"%s/web-pass",argv[2]);snprintf(yt_oauth_file,sizeof yt_oauth_file,"%s/yt-oauth",argv[2]);
#else
 (void)argv;return 2;
#endif
 }return daemon_run();}
#endif
