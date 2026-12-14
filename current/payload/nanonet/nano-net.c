/* SPDX-License-Identifier: GPL-2.0-only */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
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
#include <linux/fs.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "tls.h"
#define RUN "/run/pd10"
#define CACHE "/run/pd10-net"
#define PORT 8080
#define MAXICS (512U*1024U)
#define MAXMP3 (16U*1024U*1024U)
#define MAXMSG 32768
#define TZ_WARSAW "CET-1CEST,M3.5.0,M10.5.0/3"
static char myip[INET_ADDRSTRLEN],pin[9],secret[33],auth[64];
static char cache_dir[PATH_MAX]=CACHE,run_dir[PATH_MAX]=RUN,settings[PATH_MAX]="/etc/nano-home.conf";
static unsigned short webport=PORT;
static uint32_t mask=0xffffff00U;
static int test_mode=0;
static volatile sig_atomic_t dying;
static void stop(int s){(void)s;dying=1;}
static int path(char*out,size_t n,const char*dir,const char*name){int r=snprintf(out,n,"%s/%s",dir,name);return r>=0&&(size_t)r<n;}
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
static int url_ok(const char*s){if(strncmp(s,"http://",7)&&strncmp(s,"https://",8))return 0;for(;*s;s++)if((unsigned char)*s<=32||(unsigned char)*s>=127||strchr("\"\\<>#",*s))return 0;return 1;}
static int google_url(const char*s){return !strncmp(s,"https://calendar.google.com/calendar/ical/",strlen("https://calendar.google.com/calendar/ical/"))&&url_ok(s);}
static int number(const char*s,int lo,int hi,int*out){char*e;errno=0;long v=strtol(s,&e,10);if(!*s||*e||errno||v<lo||v>hi)return 0;*out=(int)v;return 1;}
static int coord(const char*s,double lo,double hi){char*e;double x=strtod(s,&e);return *s&&!*e&&x>=lo&&x<=hi&&strlen(s)<16;}
struct config{char cast[16],ics[1024],radio[768],lat[16],lon[16];int hour,minute,days,volume,alarm,source,track;};
static struct config cfg={.hour=6,.minute=30,.days=62,.volume=25,.track=1};
static int config_value(struct config*c,const char*k,const char*v){int n;if(!strcmp(k,"cast")){if(*v&&!ipv4(v))return 0;snprintf(c->cast,sizeof c->cast,"%s",v);return 1;}if(!strcmp(k,"ics")){if(*v&&(!google_url(v)||!safe_value(v,sizeof c->ics)))return 0;snprintf(c->ics,sizeof c->ics,"%s",v);return 1;}if(!strcmp(k,"radio")){if(*v&&(!url_ok(v)||!safe_value(v,sizeof c->radio)))return 0;snprintf(c->radio,sizeof c->radio,"%s",v);return 1;}if(!strcmp(k,"lat")||!strcmp(k,"lon")){int lat=!strcmp(k,"lat");if(*v&&!coord(v,lat?-90:-180,lat?90:180))return 0;snprintf(lat?c->lat:c->lon,16,"%s",v);return 1;}if(!strcmp(k,"hour")&&number(v,0,23,&n))c->hour=n;else if(!strcmp(k,"minute")&&number(v,0,59,&n))c->minute=n;else if(!strcmp(k,"days")&&number(v,1,127,&n))c->days=n;else if(!strcmp(k,"volume")&&number(v,1,70,&n))c->volume=n;else if(!strcmp(k,"alarm")&&number(v,0,1,&n))c->alarm=n;else if(!strcmp(k,"source")&&number(v,0,1,&n))c->source=n;else if(!strcmp(k,"track")&&number(v,1,128,&n))c->track=n;else return 0;return 1;}
static void config_load(void){int fd=open(settings,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>8192){close(fd);return;}FILE*f=fdopen(fd,"r");if(!f){close(fd);return;}struct config n=cfg;char b[2048];int good=1;while(fgets(b,sizeof b,f)){if(!strchr(b,'\n')&&!feof(f)){good=0;break;}b[strcspn(b,"\r\n")]=0;char*eq=strchr(b,'=');if(!eq){good=0;break;}*eq++=0;if(!config_value(&n,b,eq)){good=0;break;}}fclose(f);if(good)cfg=n;}

/* Only settings need durability; frequent /run status updates stay cheap. */
static int settings_atomic(const char*dir,const char*name,const char*data){
 char p[PATH_MAX],tmp[PATH_MAX];if(!path(p,sizeof p,dir,name)||snprintf(tmp,sizeof tmp,"%s.XXXXXX",p)>=(int)sizeof tmp)return -1;
 int f=mkstemp(tmp);if(f<0)return -1;
 FILE*w=fdopen(f,"w");if(!w){close(f);unlink(tmp);return -1;}
 int ok=fputs(data,w)>=0&&!fflush(w)&&!fsync(fileno(w));if(fclose(w))ok=0;
 if(!ok||rename(tmp,p)){unlink(tmp);return -1;}
 /* Directory sync may fail after rename: report uncertain durability. */
 int d=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d<0)return -2;
 int rc=fsync(d);close(d);return rc?-2:0;
}
static int config_save(void){char text[4096],parent[PATH_MAX];snprintf(text,sizeof text,"cast=%s\nics=%s\nradio=%s\nlat=%s\nlon=%s\nhour=%d\nminute=%d\ndays=%d\nvolume=%d\nalarm=%d\nsource=%d\ntrack=%d\n",cfg.cast,cfg.ics,cfg.radio,cfg.lat,cfg.lon,cfg.hour,cfg.minute,cfg.days,cfg.volume,cfg.alarm,cfg.source,cfg.track);snprintf(parent,sizeof parent,"%s",settings);char*q=strrchr(parent,'/');if(!q)return -1;*q++=0;int written=settings_atomic(parent,q,text);if(written)return written;char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);(void)atomic(run_dir,"cast-track",track);return 0;}
static int sock_timeout(int fd,int sec){struct timeval t={sec,0};return setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t)||setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t);}
static int connect_host(const char*host,const char*port){struct addrinfo h={.ai_family=AF_INET,.ai_socktype=SOCK_STREAM},*r=NULL;if(getaddrinfo(host,port,&h,&r))return -1;int fd=-1;for(struct addrinfo*a=r;a;a=a->ai_next){fd=socket(a->ai_family,a->ai_socktype|SOCK_CLOEXEC,a->ai_protocol);if(fd<0)continue;int flags=fcntl(fd,F_GETFL);fcntl(fd,F_SETFL,flags|O_NONBLOCK);int x=connect(fd,a->ai_addr,a->ai_addrlen);if(x&&errno==EINPROGRESS){struct pollfd p={fd,POLLOUT,0};int error=1;socklen_t z=sizeof error;if(poll(&p,1,4000)>0&&!getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&z)&&!error)x=0;}if(!x){fcntl(fd,F_SETFL,flags);sock_timeout(fd,5);break;}close(fd);fd=-1;}freeaddrinfo(r);return fd;}
static int tls_all(TLS*t,const void*v,size_t n,int wr){size_t off=0;while(off<n){int r=wr?tls_write(t,(const char*)v+off,n-off):tls_read(t,(char*)v+off,n-off);if(r<=0)return -1;off+=(size_t)r;}return 0;}
static size_t var_put(unsigned char*p,uint32_t v){size_t n=0;while(v>=128){p[n++]=(unsigned char)(v|128);v>>=7;}p[n++]=(unsigned char)v;return n;}
static int var_get(const unsigned char*p,size_t n,size_t*at,uint32_t*v){*v=0;for(unsigned i=0;i<5;i++){if(*at>=n)return 0;unsigned b=p[(*at)++];if(i==4&&(b&0xf0))return 0;*v|=(uint32_t)(b&127)<<(7*i);if(!(b&128))return 1;}return 0;}
static size_t field(unsigned char*p,unsigned tag,const char*s){size_t l=strlen(s);p[0]=(unsigned char)(tag*8+2);size_t n=1+var_put(p+1,(uint32_t)l);memcpy(p+n,s,l);return n+l;}
static const char*nsconn="urn:x-cast:com.google.cast.tp.connection",*nsheart="urn:x-cast:com.google.cast.tp.heartbeat",*nsrecv="urn:x-cast:com.google.cast.receiver",*nsmedia="urn:x-cast:com.google.cast.media";
static int cast_send(TLS*t,const char*dest,const char*ns,const char*j){unsigned char b[4096];if(strlen(j)>3500||strlen(dest)>128||strlen(ns)>128)return -1;size_t n=4;b[n++]=8;b[n++]=0;n+=field(b+n,2,"sender-0");n+=field(b+n,3,dest);n+=field(b+n,4,ns);b[n++]=40;b[n++]=0;n+=field(b+n,6,j);uint32_t z=htonl((uint32_t)(n-4));memcpy(b,&z,4);return tls_all(t,b,n,1);}
static int cast_recv(TLS*t,char*j,size_t cap,char*ns,size_t nslen){unsigned char b[MAXMSG];uint32_t z=0;if(tls_all(t,&z,4,0))return -1;size_t n=ntohl(z),a=0;if(!n||n>sizeof b||tls_all(t,b,n,0))return -1;j[0]=ns[0]=0;while(a<n){uint32_t k,v;if(!var_get(b,n,&a,&k))return -1;if((k&7)==0){if(!var_get(b,n,&a,&v))return -1;continue;}if((k&7)!=2||!var_get(b,n,&a,&v)||v>n-a)return -1;if((k>>3)==6||(k>>3)==4){char*d=(k>>3)==6?j:ns;size_t c=(k>>3)==6?cap:nslen;if(v>=c||memchr(b+a,0,v))return -1;memcpy(d,b+a,v);d[v]=0;}a+=v;}return *j&&*ns?0:-1;}
/* Bounded JSON scanner: skip complete strings, then accept exact field names. */
static const char*json_key(const char*j,const char*k){size_t len=strlen(k);while(*j){if(*j++!='"')continue;const char*s=j;while(*j&&*j!='"'){if(*j=='\\'&&j[1])j++;j++;}if(!*j)return NULL;const char*e=j++;while(isspace((unsigned char)*j))j++;if(*j==':'&&(size_t)(e-s)==len&&!memcmp(s,k,len)){j++;while(isspace((unsigned char)*j))j++;return j;}}return NULL;}
static int json_str(const char*j,const char*k,char*out,size_t n){const char*p=json_key(j,k);if(!p||*p++!='"')return 0;size_t a=0;while(*p&&*p!='"'){if(*p=='\\'||a+1>=n||(unsigned char)*p<32)return 0;out[a++]=*p++;}if(*p!='"')return 0;out[a]=0;return 1;}
static int json_int(const char*j,const char*k,int*out){const char*p=json_key(j,k);if(!p||!isdigit((unsigned char)*p))return 0;char*end;long v=strtol(p,&end,10);if(v>INT_MAX||(*end&&*end!=','&&*end!='}'&&*end!=']'&&!isspace((unsigned char)*end)))return 0;*out=(int)v;return 1;}
static int id_ok(const char*s){if(!*s||strlen(s)>80)return 0;for(;*s;s++)if(!isalnum((unsigned char)*s)&&!strchr("-_.:",*s))return 0;return 1;}
static int cast_wait(TLS*t,int req,const char*want,char*out,size_t cap){char ns[128],type[80];for(int i=0;i<24;i++){int id;if(cast_recv(t,out,cap,ns,sizeof ns))return -1;if(!json_str(out,"type",type,sizeof type))continue;if(!strcmp(ns,nsheart)&&!strcmp(type,"PING")){if(cast_send(t,"receiver-0",nsheart,"{\"type\":\"PONG\"}"))return -1;continue;}if(!json_int(out,"requestId",&id)||id!=req)continue;if(!strcmp(type,want)&&!strcmp(ns,!strcmp(want,"RECEIVER_STATUS")?nsrecv:nsmedia))return 0;return -1;}return -1;}
static int cast_volume(TLS*t,int req,int v,char*reply){char b[160];snprintf(b,sizeof b,"{\"type\":\"SET_VOLUME\",\"requestId\":%d,\"volume\":{\"level\":0.%02d}}",req,v);return cast_send(t,"receiver-0",nsrecv,b)||cast_wait(t,req,"RECEIVER_STATUS",reply,MAXMSG);}
static int cast_cmd(const char*action,const char*media,int volume,int ramp,int live){if(!local_ip(cfg.cast)||!cfg.cast[0])return -1;int fd=connect_host(cfg.cast,"8009");if(fd<0)return -1;TLS t;if(tls_start(&t,fd,cfg.cast,0)){close(fd);return -1;}char *r=malloc(MAXMSG);char transport[96],app[96],b[2048];int rc=-1,req=1;if(!r)goto done;
 if(cast_send(&t,"receiver-0",nsconn,"{\"type\":\"CONNECT\"}")||cast_send(&t,"receiver-0",nsrecv,"{\"type\":\"GET_STATUS\",\"requestId\":1}")||cast_wait(&t,1,"RECEIVER_STATUS",r,MAXMSG))goto done;
 if(!strcmp(action,"volume")){rc=cast_volume(&t,++req,volume,r);goto done;}
 int playing=!strcmp(action,"load");if(!json_str(r,"appId",app,sizeof app)||strcmp(app,"CC1AD845")){if(!playing)goto done;snprintf(b,sizeof b,"{\"type\":\"LAUNCH\",\"appId\":\"CC1AD845\",\"requestId\":%d}",++req);if(cast_send(&t,"receiver-0",nsrecv,b)||cast_wait(&t,req,"RECEIVER_STATUS",r,MAXMSG))goto done;}
 if(!json_str(r,"appId",app,sizeof app)||strcmp(app,"CC1AD845")||!json_str(r,"transportId",transport,sizeof transport)||!id_ok(transport)||cast_send(&t,transport,nsconn,"{\"type\":\"CONNECT\"}"))goto done;
 if(playing){if(!url_ok(media)||strlen(media)>1000)goto done;int start=ramp&&volume>10?10:volume;if(cast_volume(&t,++req,start,r))goto done;snprintf(b,sizeof b,"{\"type\":\"LOAD\",\"requestId\":%d,\"autoplay\":true,\"media\":{\"contentId\":\"%s\",\"contentType\":\"audio/mpeg\",\"streamType\":\"%s\"}}",++req,media,live?"LIVE":"BUFFERED");if(cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG))goto done;int sid;char state[32];if(!json_int(r,"mediaSessionId",&sid)||!json_str(r,"playerState",state,sizeof state)||(!strcmp(state,"IDLE")))goto done;rc=0;if(ramp&&volume>start){for(int i=1;i<=12;i++){sleep(5);if(cast_volume(&t,++req,start+(volume-start)*i/12,r)){rc=-1;break;}}}}
 else {snprintf(b,sizeof b,"{\"type\":\"GET_STATUS\",\"requestId\":%d}",++req);if(cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG))goto done;int sid;if(!json_int(r,"mediaSessionId",&sid))goto done;snprintf(b,sizeof b,"{\"type\":\"%s\",\"requestId\":%d,\"mediaSessionId\":%d}",!strcmp(action,"pause")?"PAUSE":!strcmp(action,"play")?"PLAY":"STOP",++req,sid);rc=cast_send(&t,transport,nsmedia,b)||cast_wait(&t,req,"MEDIA_STATUS",r,MAXMSG);}
 done:free(r);tls_end(&t);close(fd);return rc;}
/* DNS-SD discovery: query the standard Cast service; accept only A records
 * referenced by an SRV for that service. Manual IPv4 remains available. */
static unsigned be16(const unsigned char*p){return (unsigned)p[0]*256+p[1];}
static int dns_name(const unsigned char*b,size_t n,size_t*at,char*out,size_t cap){size_t a=*at,used=0,end=0;unsigned steps=0;while(a<n&&steps++<128){unsigned l=b[a++];if(!l){*at=end?end:a;if(used)used--;out[used]=0;return 1;}if((l&192)==192){if(a>=n)return 0;size_t off=((l&63U)<<8)|b[a++];if(off>=n)return 0;if(!end)end=a;a=off;continue;}if(l>63||l>n-a||used+l+1>=cap)return 0;for(unsigned i=0;i<l;i++){unsigned x=b[a++];if(x<32||x>126)return 0;out[used++]=(char)x;}out[used++]='.';}return 0;}
static int ends(const char*a,const char*b){size_t n=strlen(a),m=strlen(b);return n>=m&&!strcasecmp(a+n-m,b);}
struct srv{char name[256],host[256];};struct addr{char name[256],ip[16];};
static int dns_records(const unsigned char*b,size_t n,struct srv*s,unsigned*ns,struct addr*a,unsigned*na){if(n<12||!(b[2]&128))return 0;unsigned q=be16(b+4),count=be16(b+6)+be16(b+8)+be16(b+10);size_t pos=12;char name[256];if(q>16||count>256)return 0;for(unsigned i=0;i<q;i++){if(!dns_name(b,n,&pos,name,sizeof name)||n-pos<4)return 0;pos+=4;}for(unsigned i=0;i<count;i++){if(!dns_name(b,n,&pos,name,sizeof name)||n-pos<10)return 0;unsigned type=be16(b+pos),len=be16(b+pos+8);pos+=10;if(len>n-pos)return 0;if(type==33&&len>6&&be16(b+pos+4)==8009&&ends(name,"._googlecast._tcp.local")&&*ns<24){size_t p=pos+6;char host[256];if(dns_name(b,n,&p,host,sizeof host)&&p<=pos+len){snprintf(s[*ns].name,256,"%s",name);snprintf(s[*ns].host,256,"%s",host);(*ns)++;}}else if(type==1&&len==4&&*na<48){snprintf(a[*na].name,256,"%s",name);inet_ntop(AF_INET,b+pos,a[*na].ip,16);(*na)++;}pos+=len;}return 1;}
static void discover(void){int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(fd<0)return;struct sockaddr_in me={.sin_family=AF_INET},dst={.sin_family=AF_INET,.sin_port=htons(5353)};inet_pton(AF_INET,myip,&me.sin_addr);inet_pton(AF_INET,"224.0.0.251",&dst.sin_addr);if(bind(fd,(void*)&me,sizeof me)||setsockopt(fd,IPPROTO_IP,IP_MULTICAST_IF,&me.sin_addr,sizeof me.sin_addr)){close(fd);return;}unsigned char q[]={0,0,0,0,0,1,0,0,0,0,0,0,11,'_','g','o','o','g','l','e','c','a','s','t',4,'_','t','c','p',5,'l','o','c','a','l',0,0,12,128,1};struct srv s[24];struct addr a[48];unsigned ns=0,na=0;char out[4096]="";if(sendto(fd,q,sizeof q,0,(void*)&dst,sizeof dst)!=(ssize_t)sizeof q){close(fd);return;}for(int i=0;i<16;i++){struct pollfd p={fd,POLLIN,0};if(poll(&p,1,200)<=0)continue;unsigned char b[4096];ssize_t n=recv(fd,b,sizeof b,0);if(n>0)dns_records(b,(size_t)n,s,&ns,a,&na);}close(fd);size_t used=0;for(unsigned i=0;i<ns;i++)for(unsigned j=0;j<na;j++)if(!strcasecmp(s[i].host,a[j].name)&&local_ip(a[j].ip)){int len=snprintf(out+used,sizeof out-used,"%s %s\n",a[j].ip,s[i].name);if(len<0||(size_t)len>=sizeof out-used)goto finish;used+=(size_t)len;break;}finish:(void)atomic(run_dir,"cast-devices.txt",out);}
static int ntp_packet(const unsigned char*b,size_t n,const unsigned char nonce[8],time_t*out){if(n<48||(b[0]>>6)==3||(b[0]&7)!=4||((b[0]>>3)&7)<3||b[1]<1||b[1]>15||memcmp(b+24,nonce,8))return 0;uint32_t t;memcpy(&t,b+40,4);uint64_t seconds=ntohl(t);if(seconds<2208988800ULL)seconds+=4294967296ULL;seconds-=2208988800ULL;if(seconds<1577836800ULL||seconds>2145916799ULL)return 0;*out=(time_t)seconds;return 1;}
static int ntp_sync(void){struct addrinfo h={.ai_family=AF_INET,.ai_socktype=SOCK_DGRAM},*a=NULL;int ok=0;if(getaddrinfo("pool.ntp.org","123",&h,&a))return 0;for(struct addrinfo*p=a;p&&!ok;p=p->ai_next){int fd=socket(p->ai_family,p->ai_socktype|SOCK_CLOEXEC,p->ai_protocol);if(fd<0)continue;sock_timeout(fd,3);unsigned char b[48]={0},nonce[8],reply[512];b[0]=0x23;if(random_bytes(nonce,8)){close(fd);break;}memcpy(b+40,nonce,8);if(!connect(fd,p->ai_addr,p->ai_addrlen)&&send(fd,b,sizeof b,0)==sizeof b){ssize_t n=recv(fd,reply,sizeof reply,0);time_t epoch;if(n>0&&ntp_packet(reply,(size_t)n,nonce,&epoch)){struct timespec t={epoch,0};if(!clock_settime(CLOCK_REALTIME,&t)){atomic(run_dir,"rtc.txt","NTP OK / Europe-Warsaw\n");ok=1;}}}close(fd);}freeaddrinfo(a);return ok;}
/* Minimal bounded HTTPS GET for two known public services. Never disables
 * certificate/hostname checks and never logs the secret calendar path. */
static int http_decode(char*b,size_t n,char*out,size_t cap){char*head=strstr(b,"\r\n\r\n");if(!head||strncmp(b,"HTTP/1.",7)||strlen(b)<12||strncmp(b+9,"200",3))return -1;size_t hdr=(size_t)(head-b)+4,remain=n-hdr;*head=0;char*p=head+4;size_t used=0;char*te=strcasestr(b,"\r\nTransfer-Encoding:");char*cl=strcasestr(b,"\r\nContent-Length:");char*ce=strcasestr(b,"\r\nContent-Encoding:");if(ce){ce+=strlen("\r\nContent-Encoding:");while(*ce==' ')ce++;if(strncasecmp(ce,"identity",8))return -1;}
 if(te){te+=strlen("\r\nTransfer-Encoding:");while(*te==' ')te++;if(strncasecmp(te,"chunked",7))return -1;while(remain){char*e=memmem(p,remain,"\r\n",2);if(!e||e-p>12)return -1;char len[16];memcpy(len,p,(size_t)(e-p));len[e-p]=0;char*end;errno=0;unsigned long k=strtoul(len,&end,16);if(errno||end==len||(*end&&*end!=';'))return -1;size_t skip=(size_t)(e-p)+2;p+=skip;remain-=skip;if(!k){out[used]=0;return (int)used;}if(k>remain||remain-k<2||p[k]!='\r'||p[k+1]!='\n'||k>=cap-used)return -1;memcpy(out+used,p,k);used+=k;p+=k+2;remain-=k+2;}return -1;}
 if(cl){cl+=strlen("\r\nContent-Length:");while(*cl==' ')cl++;char*e;errno=0;unsigned long z=strtoul(cl,&e,10);if(errno||e==cl||z!=remain)return -1;}if(remain>=cap)return -1;memcpy(out,p,remain);out[remain]=0;return (int)remain;}
static int https_get(const char*host,const char*uri,char*out,size_t cap){if(!uri||*uri!='/'||strlen(uri)>1500)return -1;int fd=connect_host(host,"443");if(fd<0)return -1;TLS t;if(tls_start(&t,fd,host,1)){close(fd);return -1;}char req[2048];int n=snprintf(req,sizeof req,"GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: NanoHome-PD10/%s\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",uri,host,runtime_version);int ret=-1;size_t max=cap+65536,used=0;char*b=malloc(max+1);if(!b||n<0||(size_t)n>=sizeof req||tls_all(&t,req,(size_t)n,1))goto done;while(used<max){int r=tls_read(&t,b+used,max-used);if(r==0)break;if(r<0){if(!used)goto done;b[used]=0;char*h=strstr(b,"\r\n\r\n");if(!h)goto done;char c=*h;*h=0;int framed=strcasestr(b,"\r\nContent-Length:")||strcasestr(b,"\r\nTransfer-Encoding:");*h=c;if(!framed)goto done;break;}used+=(size_t)r;}if(used==max)goto done;b[used]=0;ret=http_decode(b,used,out,cap);done:free(b);tls_end(&t);close(fd);return ret;}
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
struct event{time_t start;int have,utc,skip,all_day;char summary[192],rrule[256];};struct agenda{time_t now,when;char text[192];int all_day,events,skipped;};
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
static void event_finish(struct event*e,struct agenda*a){if(!e->have||e->skip){a->skipped++;return;}time_t when=0;if(!recurrence(e,a->now,&when)){a->skipped++;return;}a->events++;if(when>=a->now&&(!a->when||when<a->when)){a->when=when;a->all_day=e->all_day;snprintf(a->text,sizeof a->text,"%s",e->summary[0]?e->summary:"Event");}}
static void ical_line(char*b,struct event*e,int*inside,struct agenda*a){if(!strcmp(b,"BEGIN:VEVENT")){memset(e,0,sizeof *e);*inside=1;return;}if(!strcmp(b,"END:VEVENT")){if(*inside)event_finish(e,a);*inside=0;return;}if(!*inside)return;char*v=strchr(b,':');if(!v)return;*v++=0;if(!strncmp(b,"DTSTART",7)&&(b[7]==0||b[7]==';')){if(strstr(b,"TZID=")&&!strstr(b,"TZID=Europe/Warsaw")&&!strstr(b,"TZID=UTC")){e->skip=1;return;}e->utc=ends(v,"Z")||strstr(b,"TZID=UTC")!=NULL;e->all_day=strlen(v)==8;e->have=ical_date(v,e->utc,&e->start);}else if(!strncmp(b,"SUMMARY",7)&&(b[7]==0||b[7]==';'))clean_summary(e->summary,sizeof e->summary,v);else if(!strcmp(b,"RRULE")){if(strlen(v)>=sizeof e->rrule)e->skip=1;else strcpy(e->rrule,v);}else if(!strncmp(b,"EXDATE",6)||!strncmp(b,"RDATE",5)||!strncmp(b,"RECURRENCE-ID",13)||(!strcmp(b,"STATUS")&&!strcmp(v,"CANCELLED")))e->skip=1;}
static void calendar_file(const char*name,struct agenda*a){char p[PATH_MAX];if(!path(p,sizeof p,cache_dir,name))return;int fd=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return;struct stat st;if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size>MAXICS){close(fd);return;}FILE*f=fdopen(fd,"r");if(!f){close(fd);return;}char raw[2048],logical[4096]="";int inside=0;struct event e={0};while(fgets(raw,sizeof raw,f)){size_t len=strlen(raw);if(!len||(!strchr(raw,'\n')&&!feof(f))){inside=0;break;}raw[strcspn(raw,"\r\n")]=0;if(raw[0]==' '||raw[0]=='\t'){size_t at=strlen(logical);if(strlen(raw+1)>=sizeof logical-at){inside=0;break;}strcat(logical,raw+1);}else{ical_line(logical,&e,&inside,a);snprintf(logical,sizeof logical,"%s",raw);}}ical_line(logical,&e,&inside,a);fclose(f);}
static void agenda_refresh(void){struct agenda a={.now=time(NULL)-60};calendar_file("calendar.ics",&a);calendar_file("google.ics",&a);char b[320];if(a.when){struct tm t;localtime_r(&a.when,&t);char when[32];strftime(when,sizeof when,a.all_day?"%d.%m ALL DAY":"%d.%m %H:%M",&t);snprintf(b,sizeof b,"%s %s\nEvents=%d unsupported=%d\n",when,a.text,a.events,a.skipped);}else snprintf(b,sizeof b,"No upcoming supported events\nEvents=%d unsupported=%d\n",a.events,a.skipped);atomic(run_dir,"net-calendar.txt",b);}
static char media_token[33];static int served_track=0;
static void hex(char*out,const unsigned char*p,size_t n){static const char*d="0123456789abcdef";for(size_t i=0;i<n;i++){out[2*i]=d[p[i]>>4];out[2*i+1]=d[p[i]&15];}out[2*n]=0;}
static void b64(char*out,const unsigned char*p,size_t n){static const char*d="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";size_t a=0;for(size_t i=0;i<n;i+=3){uint32_t x=(uint32_t)p[i]<<16;if(i+1<n)x|=(uint32_t)p[i+1]<<8;if(i+2<n)x|=p[i+2];out[a++]=d[x>>18];out[a++]=d[(x>>12)&63];out[a++]=i+1<n?d[(x>>6)&63]:'=';out[a++]=i+2<n?d[x&63]:'=';}out[a]=0;}
static int create_auth(void){unsigned char r[36];if(random_bytes(r,sizeof r))return 0;uint32_t x;memcpy(&x,r,4);snprintf(pin,sizeof pin,"%08u",x%100000000U);hex(secret,r+4,16);hex(media_token,r+20,16);char login[20];snprintf(login,sizeof login,"nano:%s",pin);b64(auth,(const unsigned char*)login,strlen(login));return 1;}
static int equal(const char*a,const char*b){size_t n=strlen(a),m=strlen(b);if(n!=m)return 0;unsigned v=0;for(size_t i=0;i<n;i++)v|=(unsigned char)a[i]^(unsigned char)b[i];return !v;}
static int send_all(int fd,const void*buf,size_t n){size_t off=0;while(off<n){ssize_t r=send(fd,(const char*)buf+off,n-off,MSG_NOSIGNAL);if(r<=0)return -1;off+=(size_t)r;}return 0;}
static void reply(int fd,int code,const char*reason,const char*extra,const char*body){char h[1024];size_t n=strlen(body);int x=snprintf(h,sizeof h,"HTTP/1.1 %d %s\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: %zu\r\n%s\r\n",code,reason,n,extra?extra:"");if(x>0&&(size_t)x<sizeof h){send_all(fd,h,(size_t)x);send_all(fd,body,n);}}
static int hdr(const char*b,const char*k,char*out,size_t cap){size_t len=strlen(k);const char*p=strstr(b,"\r\n");while(p){p+=2;if(!strncmp(p,"\r\n",2))return 0;const char*e=strstr(p,"\r\n");if(!e)return 0;if((size_t)(e-p)>len&&!strncasecmp(p,k,len)&&p[len]==':'){const char*v=p+len+1;while(v<e&&(*v==' '||*v=='\t'))v++;while(e>v&&(e[-1]==' '||e[-1]=='\t'))e--;if((size_t)(e-v)>=cap)return 0;memcpy(out,v,(size_t)(e-v));out[e-v]=0;return 1;}p=e;}return 0;}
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
static void panel_view(int fd,int code,const char*notice,const struct config*view){
 int x=dup(fd);if(x<0)return;FILE*f=fdopen(x,"w");if(!f){close(x);return;}
 fprintf(f,"HTTP/1.1 %d %s\r\n",code,code==200?"OK":code==403?"Forbidden":code==422?"Unprocessable Content":"Internal Server Error");
 fputs("Connection: close\r\nCache-Control: no-store\r\nContent-Type: text/html; charset=utf-8\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\nX-Content-Type-Options: nosniff\r\n\r\n<!doctype html><html lang=pl><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>Nano Home PD10</title><style>body{background:#102436;color:#edf6fb;font:16px system-ui;max-width:680px;margin:auto;padding:16px}section{background:#1b3447;padding:15px;margin:12px 0;border-radius:12px}label{display:block;margin:10px 0}input{display:block;box-sizing:border-box;width:100%;padding:8px;font-size:16px}button{padding:10px;margin:4px;background:#67d3b1;border:0;border-radius:6px;color:#102436;font-weight:bold}pre{white-space:pre-wrap;overflow-wrap:anywhere}a{color:#67d3b1}</style><h1>Nano Home ",f);
 escape_html(f,runtime_version);
 fputs("</h1><p>Panel HTTP tylko w zaufanej sieci lokalnej. PIN zmienia się po restarcie. Bez dostępu z Internetu.</p><section><h2>Status</h2><pre>",f);
 if(notice){fputs("</pre><p role=status>",f);escape_html(f,notice);fputs("</p><pre>",f);}
 show_file(f,run_dir,"net-status.txt",512);show_file(f,run_dir,"rtc.txt",128);show_file(f,run_dir,"net-calendar.txt",1024);show_file(f,run_dir,"net-weather.txt",128);show_file(f,run_dir,"cast-status.txt",256);show_file(f,run_dir,"alarm-status.txt",256);show_file(f,run_dir,"cast-cache.txt",256);show_file(f,run_dir,"sd-benchmark.txt",128);show_file(f,run_dir,"emmc-benchmark.txt",128);show_file(f,run_dir,"boot-timing.txt",8192);
 fputs("</pre></section><form method=post action=/action><input type=hidden name=csrf value=\"",f);fputs(secret,f);fputs("\"><section><h2>Chromecast i muzyka</h2><p>Wykryte odbiorniki:</p><pre>",f);show_file(f,run_dir,"cast-devices.txt",4096);fputs("</pre>",f);
 input(f,"IP głośnika lub grupy (z listy)","cast",view->cast,15);input_num(f,"Numer MP3 z karty (1-128)","track",view->track,1,128);input_num(f,"Głośność % (maks. 70)","volume",view->volume,1,70);input(f,"Radio MP3, URL http/https","radio",view->radio,767);button(f,"discover","Szukaj Cast");button(f,"mp3","Odtwórz MP3");button(f,"radio","Radio");button(f,"pause","Pauza");button(f,"play","Wznów");button(f,"stop","Stop");button(f,"volume","Ustaw głośność");
 fputs("<p>MP3 jest kopiowany do RAM przez właściciela SD (maks. 16 MiB/utwór). Zmianę numeru zapisz i poczekaj na gotowość. Spotify: sesję uruchom w aplikacji Spotify; ten build nie uruchamia Spotify Cast.</p></section><section><h2>Kalendarz i pogoda</h2><p>Plik calendar.ics w głównym katalogu SD lub TabletOS-calendar/calendar.ics. Opcjonalny prywatny URL Google iCal. Nie wpisuj go w niezaufanej sieci HTTP.</p>",f);
 input(f,view->ics[0]?"Prywatny Google ICS (ustawiony; puste = zachowaj)":"Prywatny Google ICS (opcjonalny)","ics","",1023);button(f,"clearics","Usuń adres ICS");input(f,"Szerokość geograficzna (opcjonalnie)","lat",view->lat,15);input(f,"Długość geograficzna (opcjonalnie)","lon",view->lon,15);button(f,"sync","Synchronizuj teraz");fputs("</section><section><h2>Budzik</h2>",f);
 input_num(f,"Aktywny 0/1","alarm",view->alarm,0,1);input_num(f,"Godzina","hour",view->hour,0,23);input_num(f,"Minuta","minute",view->minute,0,59);input_num(f,"Maska dni: niedz=1, pon=2, wt=4, śr=8, czw=16, pt=32, sob=64; robocze=62, wszystkie=127","days",view->days,1,127);input_num(f,"Źródło: MP3=0, radio=1","source",view->source,0,1);button(f,"snooze","Drzemka 5 min");button(f,"stop","Wyłącz alarm / dźwięk");
 fputs("<p>Budzenie wymaga sprawnego Wi-Fi i wybranego głośnika. Brak połączenia oznacza alarm wizualny; głośnik tabletu nie jest jeszcze obsługiwany.</p></section>",f);button(f,"save","Zapisz ustawienia");button(f,"bench","Benchmark SD/eMMC (odczyt)");fputs("</form><p><a href=/boot-log>Pobierz log startu</a> | <a href=/config>Eksport ustawień (zawiera prywatny URL ICS!)</a>. Recovery: zapisz jako nano-home.conf na SD, aby zachować po restarcie. eMMC: ustawienia w trwałym overlay, jeżeli jest aktywny.</p></html>",f);fclose(f);
}
static void panel(int fd){panel_view(fd,200,NULL,&cfg);}
static int current_track(void){char b[32];int n;return line(cache_dir,"track",b,sizeof b)&&number(b,1,128,&n)?n:0;}
static int media_url(char*b,size_t n,int radio){if(radio){if(!url_ok(cfg.radio))return 0;snprintf(b,n,"%s",cfg.radio);return 1;}if(current_track()!=cfg.track)return 0;char p[PATH_MAX];struct stat st;if(!path(p,sizeof p,cache_dir,"music.mp3")||lstat(p,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>MAXMP3)return 0;int x=snprintf(b,n,"http://%s:%u/media/%s",myip,webport,media_token);return x>0&&(size_t)x<n;}
static int range(const char*s,uint64_t size,uint64_t*start,uint64_t*end){if(!s[0]){*start=0;*end=size-1;return 0;}if(strncmp(s,"bytes=",6)||strchr(s,','))return -1;const char*p=s+6;char*e;errno=0;if(*p=='-'){uint64_t k=strtoull(p+1,&e,10);if(errno||e==p+1||*e||!k)return -1;if(k>size)k=size;*start=size-k;*end=size-1;return 1;}if(!isdigit((unsigned char)*p))return -1;uint64_t a=strtoull(p,&e,10);if(errno||*e!='-'||a>=size)return -1;p=e+1;uint64_t b=size-1;if(*p){if(!isdigit((unsigned char)*p))return -1;errno=0;b=strtoull(p,&e,10);if(errno||*e||b<a)return -1;if(b>=size)b=size-1;}*start=a;*end=b;return 1;}
static void serve_mp3(int fd,const char*request,int head){char p[PATH_MAX],r[128]="",h[512];if(!path(p,sizeof p,cache_dir,"music.mp3")){reply(fd,404,"Not Found",NULL,"No MP3");return;}int f=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);struct stat st;if(f<0||fstat(f,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>MAXMP3||current_track()!=served_track){if(f>=0)close(f);reply(fd,404,"Not Found",NULL,"MP3 not ready");return;}(void)hdr(request,"Range",r,sizeof r);uint64_t a,b,size=(uint64_t)st.st_size;int k=range(r,size,&a,&b);if(k<0){char ext[128];snprintf(ext,sizeof ext,"Content-Range: bytes */%llu\r\n",(unsigned long long)size);reply(fd,416,"Range Not Satisfiable",ext,"Invalid range");close(f);return;}uint64_t remain=b-a+1;char ext[128]="";if(k)snprintf(ext,sizeof ext,"Content-Range: bytes %llu-%llu/%llu\r\n",(unsigned long long)a,(unsigned long long)b,(unsigned long long)size);int n=snprintf(h,sizeof h,"HTTP/1.1 %s\r\nConnection: close\r\nContent-Type: audio/mpeg\r\nAccept-Ranges: bytes\r\nAccess-Control-Allow-Origin: *\r\nContent-Length: %llu\r\n%s\r\n",k?"206 Partial Content":"200 OK",(unsigned long long)remain,ext);if(n<0||(size_t)n>=sizeof h||send_all(fd,h,(size_t)n)||head||lseek(f,(off_t)a,SEEK_SET)<0){close(f);return;}char buf[8192];while(remain){ssize_t z=read(f,buf,remain>sizeof buf?sizeof buf:(size_t)remain);if(z<=0||send_all(fd,buf,(size_t)z))break;remain-=(uint64_t)z;}close(f);}
static int active_client=-1;static pid_t cast_job=0,sync_job=0,agenda_job=0;static int media_jobs=0,alarm_active=0,alarm_key=-1;static time_t snooze_at=0;static int want_sync=1;static time_t mono_time(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return t.tv_sec;}
static void reap(void){int st;pid_t p;while((p=waitpid(-1,&st,WNOHANG))>0){if(p==cast_job){cast_job=0;if(!WIFEXITED(st)||WEXITSTATUS(st))atomic(run_dir,"cast-status.txt","CAST failed or timed out\n");}else if(p==sync_job)sync_job=0;else if(p==agenda_job)agenda_job=0;else if(media_jobs>0)media_jobs--;}}
static void cancel_cast(void){if(cast_job>0){kill(cast_job,SIGKILL);while(waitpid(cast_job,NULL,0)<0&&errno==EINTR){}cast_job=0;}}
static void start_cast(int listener,const char*action,int radio,int ramp){cancel_cast();char url[1024]="";if(!strcmp(action,"load")&&!radio){unsigned char r[16];if(random_bytes(r,sizeof r)){atomic(run_dir,"cast-status.txt","CAST random failure\n");return;}hex(media_token,r,sizeof r);served_track=cfg.track;}if(!local_ip(cfg.cast)||!cfg.cast[0]){atomic(run_dir,"cast-status.txt","CAST select local speaker IP\n");return;}if(!strcmp(action,"load")&&!media_url(url,sizeof url,radio)){atomic(run_dir,"cast-status.txt","CAST source not ready / cache track or radio URL\n");return;}cast_job=fork();if(!cast_job){if(listener>=0)close(listener);if(active_client>=0)close(active_client);alarm(100);int rc=cast_cmd(action,url,cfg.volume,ramp,radio);atomic(run_dir,"cast-status.txt",rc?"CAST command failed\n":"CAST command acknowledged\n");_exit(rc?1:0);}if(cast_job<0){cast_job=0;atomic(run_dir,"cast-status.txt","CAST process error\n");}else atomic(run_dir,"cast-status.txt","CAST connecting\n");}
static void import_sd(void){struct stat st;if(lstat(settings,&st)==0)return;char p[PATH_MAX];if(!path(p,sizeof p,cache_dir,"nano-home.conf")||lstat(p,&st)||!S_ISREG(st.st_mode))return;char prev[PATH_MAX];snprintf(prev,sizeof prev,"%s",settings);snprintf(settings,sizeof settings,"%s",p);config_load();snprintf(settings,sizeof settings,"%s",prev);config_save();}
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
static void alarm_tick(int listener){time_t now=time(NULL);if(snooze_at&&mono_time()>=snooze_at){snooze_at=0;alarm_active=1;atomic(run_dir,"alarm-status.txt","ALARM RINGING / snooze expired\n");start_cast(listener,"load",cfg.source,1);return;}if(!cfg.alarm||!clock_trusted())return;struct tm t;if(!localtime_r(&now,&t))return;int key=t.tm_year*366+t.tm_yday;if(t.tm_hour==cfg.hour&&t.tm_min==cfg.minute&&(cfg.days&(1<<t.tm_wday))&&key!=alarm_key){alarm_key=key;alarm_active=1;atomic(run_dir,"alarm-status.txt","ALARM RINGING\n");start_cast(listener,"load",cfg.source,1);}}
static void export_config(int fd){int x=dup(fd);if(x<0)return;FILE*f=fdopen(x,"w");if(!f){close(x);return;}fputs("HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\nContent-Type: text/plain\r\nContent-Disposition: attachment; filename=nano-home.conf\r\n\r\n",f);fprintf(f,"cast=%s\nics=%s\nradio=%s\nlat=%s\nlon=%s\nhour=%d\nminute=%d\ndays=%d\nvolume=%d\nalarm=%d\nsource=%d\ntrack=%d\n",cfg.cast,cfg.ics,cfg.radio,cfg.lat,cfg.lon,cfg.hour,cfg.minute,cfg.days,cfg.volume,cfg.alarm,cfg.source,cfg.track);fclose(f);}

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
static int apply_form(char*body,char*action,size_t n,struct config*draft,const char**message){
 struct config next=cfg;char csrf[40]="";action[0]=0;char*save;
 const char *names[]={"csrf","action","cast","ics","radio","lat","lon","hour","minute","days","volume","alarm","source","track"};
 const char *errors[]={"Invalid CSRF token","Invalid action","Invalid cast: enter an IPv4 address","Invalid ics: use Google Calendar private HTTPS iCal URL","Invalid radio URL","Invalid lat: -90..90","Invalid lon: -180..180","Invalid hour: 0..23","Invalid minute: 0..59","Invalid days: 1..127","Invalid volume: 1..70","Invalid alarm: 0 or 1","Invalid source: 0 or 1","Invalid track: 1..128"};
 unsigned seen=0,fields=0;const char *invalid=NULL;int cast_submitted=0;
 *draft=cfg;*message="Invalid form";
 for(char*t=strtok_r(body,"&",&save);t;t=strtok_r(NULL,"&",&save)){
  if(++fields>20)return 403;
  char*v=strchr(t,'=');if(!v)return 403;*v++=0;
  if(!url_decode(t)||!url_decode(v))return 403;
  unsigned i;for(i=0;i<sizeof names/sizeof *names;i++)if(!strcmp(t,names[i]))break;
  if(i==sizeof names/sizeof *names){invalid="Unknown settings field";continue;}
  if(seen&(1U<<i)){if(i==0){*message="Duplicate CSRF token. Reload the panel.";return 403;}invalid="Duplicate settings field";continue;}
  seen|=1U<<i;
  if(i==0){if(strlen(v)>=sizeof csrf){*message="Invalid CSRF token. Reload the panel.";return 403;}strcpy(csrf,v);}
  else if(i==1){if(strlen(v)>=n){invalid=errors[i];continue;}strcpy(action,v);}
  else {if(i==2)cast_submitted=1;if(!form_value(&next,t,v)&&!invalid)invalid=errors[i];}
 }
 if(!(seen&1U)||!equal(csrf,secret)){*message="Invalid or expired CSRF token. Reload the panel and use the current PIN.";return 403;}
 /* Pressing Enter can submit without the clicked button. Default to SAVE,
  * never to a network/media action. */
 if(!(seen&2U)){if(n<5)return 403;strcpy(action,"save");}
 const char*valid[]={"save","sync","discover","mp3","radio","pause","play","stop","volume","snooze","clearics","bench"};
 int ok=0;for(size_t i=0;i<sizeof valid/sizeof *valid;i++)if(!strcmp(action,valid[i]))ok=1;
 if(!ok&&!invalid)invalid="Invalid action";
 /* An unchanged speaker from a previous WLAN must not prevent unrelated
  * settings saves; actual Cast dispatch still checks local_ip(). */
 if(cast_submitted&&strcmp(next.cast,cfg.cast)&&next.cast[0]&&!local_ip(next.cast)){
  snprintf(next.cast,sizeof next.cast,"%s",cfg.cast);if(!invalid)invalid="Invalid cast: select a receiver on the local network";
 }
 *draft=next;
 if(invalid){*message=invalid;return 422;}
 if(!strcmp(action,"clearics"))next.ics[0]=0;
 struct config previous=cfg;cfg=next;
 int ics_changed=strcmp(previous.ics,next.ics)!=0||!strcmp(action,"clearics");
 int location_changed=strcmp(previous.lat,next.lat)!=0||strcmp(previous.lon,next.lon)!=0;
 if(ics_changed){
  if(sync_job>0){kill(sync_job,SIGKILL);while(waitpid(sync_job,NULL,0)<0&&errno==EINTR){}sync_job=0;}
  if(agenda_job>0){kill(agenda_job,SIGKILL);while(waitpid(agenda_job,NULL,0)<0&&errno==EINTR){}agenda_job=0;}
  if(clear_google_cache()){cfg=previous;*message="ICS changed, but cached calendar data could not be removed.";return 500;}
  want_sync=1;agenda_refresh();
 }
 if(location_changed){if(reset_weather_state()){cfg=previous;*message="Location changed, but weather status could not be updated.";return 500;}want_sync=1;}
 int write_result=0;
 if(!strcmp(action,"save")||strcmp(previous.cast,next.cast)||strcmp(previous.ics,next.ics)||strcmp(previous.radio,next.radio)||strcmp(previous.lat,next.lat)||strcmp(previous.lon,next.lon)||previous.hour!=next.hour||previous.minute!=next.minute||previous.days!=next.days||previous.volume!=next.volume||previous.alarm!=next.alarm||previous.source!=next.source||previous.track!=next.track)write_result=config_save();
 if(write_result==-1){cfg=previous;if(ics_changed)want_sync=1;*message="Settings not saved: storage write failed (check overlay/state).";return 500;}
 if(previous.track!=next.track)served_track=0;
 if(write_result==-2){char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);(void)atomic(run_dir,"cast-track",track);*message="Settings written but storage sync failed; durability is uncertain.";return 500;}
 return 0;
}
static unsigned bad_auth=0;static time_t bad_since=0;
static void handle(int fd,int listener,const char*peer){char buf[16385],method[8],target[160],version[16],host[64],expected[64],v[512];if(!local_ip(peer))return;sock_timeout(fd,2);size_t n=0;char*end=NULL;while(n<8192&&!end){ssize_t z=recv(fd,buf+n,8192-n,0);if(z<=0)return;n+=(size_t)z;buf[n]=0;end=strstr(buf,"\r\n\r\n");}if(!end||sscanf(buf,"%7s %159s %15s",method,target,version)!=3||strncmp(version,"HTTP/1.",7)){reply(fd,400,"Bad Request",NULL,"Bad request");return;}size_t header=(size_t)(end-buf)+4;snprintf(expected,sizeof expected,"%s:%u",myip,webport);if(!hdr(buf,"Host",host,sizeof host)||strcmp(host,expected)){reply(fd,400,"Bad Request",NULL,"Use the tablet IP and port");return;}int get=!strcmp(method,"GET"),head=!strcmp(method,"HEAD"),post=!strcmp(method,"POST");char media_path[64];snprintf(media_path,sizeof media_path,"/media/%s",media_token);if(equal(target,media_path)&&served_track&&served_track==current_track()&&!strcmp(method,"OPTIONS")){reply(fd,204,"No Content","Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, HEAD, OPTIONS\r\nAccess-Control-Allow-Headers: Range\r\n","");return;}if((get||head)&&equal(target,media_path)&&served_track&&served_track==current_track()){if(media_jobs>=4){reply(fd,503,"Busy",NULL,"Too many streams");return;}pid_t p=fork();if(!p){close(listener);alarm(120);sock_timeout(fd,8);serve_mp3(fd,buf,head);close(fd);_exit(0);}if(p>0)media_jobs++;else reply(fd,503,"Busy",NULL,"Cannot serve media");return;}
 if(mono_time()-bad_since>60){bad_since=mono_time();bad_auth=0;}if(!hdr(buf,"Authorization",v,sizeof v)||strncmp(v,"Basic ",6)||!equal(v+6,auth)){if(++bad_auth>8){reply(fd,429,"Too Many Requests",NULL,"Try in one minute");return;}reply(fd,401,"Unauthorized","WWW-Authenticate: Basic realm=\"Nano Home\"\r\n","Login: nano / PIN shown on tablet");return;}bad_auth=0;
 if(get&&!strcmp(target,"/")){panel(fd);return;}if(get&&!strcmp(target,"/?saved=1")){panel_view(fd,200,"Settings saved.",&cfg);return;}
 if(get&&!strcmp(target,"/boot-log")){char p[PATH_MAX],log[8193];if(!path(p,sizeof p,run_dir,"boot-timing.txt")){reply(fd,404,"Not Found",NULL,"No boot log");return;}int f=open(p,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);struct stat st;if(f<0||fstat(f,&st)||!S_ISREG(st.st_mode)){if(f>=0)close(f);reply(fd,404,"Not Found",NULL,"No boot log");return;}ssize_t got=read(f,log,sizeof log-1);close(f);if(got<0){reply(fd,500,"Internal Server Error",NULL,"Cannot read boot log");return;}log[got]=0;reply(fd,200,"OK","Content-Disposition: attachment; filename=PD10-boot.log\r\n",log);return;}if(get&&!strcmp(target,"/config")){export_config(fd);return;}if(!post||strcmp(target,"/action")){reply(fd,404,"Not Found",NULL,"Not found");return;}
 if(hdr(buf,"Origin",v,sizeof v)){char origin[80];snprintf(origin,sizeof origin,"http://%s",expected);if(strcmp(v,origin)){reply(fd,403,"Forbidden",NULL,"Origin denied");return;}}
 if(!hdr(buf,"Content-Type",v,sizeof v)||strncasecmp(v,"application/x-www-form-urlencoded",33)||!hdr(buf,"Content-Length",v,sizeof v)){reply(fd,400,"Bad Request",NULL,"Expected form");return;}int length;if(!number(v,1,8192,&length)||header+(size_t)length>=sizeof buf){reply(fd,413,"Payload Too Large",NULL,"Form too large");return;}while(n<header+(size_t)length){ssize_t z=recv(fd,buf+n,header+(size_t)length-n,0);if(z<=0)return;n+=(size_t)z;}buf[header+(size_t)length]=0;if(memchr(buf+header,0,(size_t)length)){reply(fd,400,"Bad Request",NULL,"Invalid body");return;}char action[24];struct config draft;const char*message=NULL;int form=apply_form(buf+header,action,sizeof action,&draft,&message);if(form){if(form==403)panel_view(fd,403,message,&cfg);else panel_view(fd,form,message,&draft);return;}
 if(!strcmp(action,"bench")){atomic(run_dir,"sd-benchmark.txt","SD queued until local ownership\n");atomic(run_dir,"emmc-benchmark.txt","eMMC queued\n");atomic(run_dir,"sd-benchmark-request","1\n");atomic(run_dir,"emmc-benchmark-request","1\n");}else if(!strcmp(action,"sync")||!strcmp(action,"clearics"))want_sync=1;else if(!strcmp(action,"discover"))schedule_sync(listener,1);else if(!strcmp(action,"mp3")||!strcmp(action,"radio"))start_cast(listener,"load",!strcmp(action,"radio"),0);else if(!strcmp(action,"stop")||!strcmp(action,"snooze")){if(!strcmp(action,"snooze")&&alarm_active){snooze_at=mono_time()+300;atomic(run_dir,"alarm-status.txt","ALARM SNOOZED 5 min\n");}else{snooze_at=0;atomic(run_dir,"alarm-status.txt","ALARM STOPPED\n");}alarm_active=0;start_cast(listener,"stop",0,0);}else if(!strcmp(action,"pause")||!strcmp(action,"play")||!strcmp(action,"volume"))start_cast(listener,action,0,0);
 reply(fd,303,"See Other","Location: /?saved=1\r\n","Saved");}
static int network_address(char*out,size_t n){if(test_mode){snprintf(out,n,"127.0.0.1");mask=0xffffffffU;return 1;}char ip[32];if(!line(run_dir,"lease.wlan0",ip,sizeof ip)||!ipv4(ip))return 0;int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);if(fd<0)return 0;struct ifreq ifr={0};snprintf(ifr.ifr_name,sizeof ifr.ifr_name,"wlan0");int ok=ioctl(fd,SIOCGIFNETMASK,&ifr)==0;struct sockaddr_in a;memcpy(&a,&ifr.ifr_netmask,sizeof a);if(ok)mask=ntohl(a.sin_addr.s_addr);if(ok){ok=ioctl(fd,SIOCGIFADDR,&ifr)==0;memcpy(&a,&ifr.ifr_addr,sizeof a);char actual[16];if(!inet_ntop(AF_INET,&a.sin_addr,actual,sizeof actual)||strcmp(ip,actual))ok=0;}close(fd);if(!ok||!mask||strlen(ip)>=n)return 0;strcpy(out,ip);return 1;}
static int listen_on(void){int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);if(fd<0)return -1;int yes=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(webport)};inet_pton(AF_INET,myip,&a.sin_addr);if(bind(fd,(void*)&a,sizeof a)||listen(fd,8)){close(fd);return -1;}return fd;}
static void screen_info(void){char b[96];if(*myip)snprintf(b,sizeof b,"http://%s:%u\nPIN %s (login nano)\n",myip,webport,pin);else snprintf(b,sizeof b,"Network settings: waiting for Wi-Fi\n");atomic(run_dir,"net-display.txt",b);}
static void offline_actions(int fd){char p[PATH_MAX];if(path(p,sizeof p,run_dir,"alarm-dismiss")&&unlink(p)==0){snooze_at=0;alarm_active=0;atomic(run_dir,"alarm-status.txt","ALARM STOPPED\n");start_cast(fd,"stop",0,0);}}
static int daemon_run(void){
 if(!create_auth())return 1;config_load();load_runtime_version();
 char weather[256];if(read_bounded(run_dir,"net-weather.txt",weather,sizeof weather)<0&&reset_weather_state())status("Weather status initialization failed\n");
 if(!cfg.ics[0]&&clear_google_cache())status("Google calendar cache cleanup failed\n");
 agenda_refresh();char track[16];snprintf(track,sizeof track,"%d\n",cfg.track);atomic(run_dir,"cast-track",track);screen_info();
 int fd=-1;time_t next_sync=0,next_agenda=0;
 while(!dying){
  reap();import_sd();time_t now=mono_time();char ip[16]="";int have=network_address(ip,sizeof ip);
  if(strcmp(myip,have?ip:"")){if(fd>=0)close(fd);fd=-1;snprintf(myip,sizeof myip,"%s",have?ip:"");screen_info();want_sync=1;cancel_cast();}
  if(*myip&&fd<0){fd=listen_on();if(fd<0)status("Panel bind failed\n");else status("Panel ready / LAN\n");}
  if(fd>=0&&!sync_job&&(want_sync||(!test_mode&&now>=next_sync))){want_sync=0;next_sync=now+(clock_trusted()?900:60);schedule_sync(fd,0);}
  if(now>=next_agenda&&!agenda_job){next_agenda=now+30;agenda_job=fork();if(!agenda_job){if(fd>=0)close(fd);alarm(8);agenda_refresh();_exit(0);}if(agenda_job<0)agenda_job=0;}
  alarm_tick(fd);offline_actions(fd);if(fd<0){sleep(1);continue;}
  struct pollfd p={fd,POLLIN,0};if(poll(&p,1,1000)>0&&(p.revents&POLLIN)){struct sockaddr_in a;socklen_t z=sizeof a;int c=accept4(fd,(void*)&a,&z,SOCK_CLOEXEC);if(c>=0){char peer[16]="";inet_ntop(AF_INET,&a.sin_addr,peer,sizeof peer);active_client=c;handle(c,fd,peer);active_client=-1;close(c);}}
 }
 if(fd>=0)close(fd);cancel_cast();if(sync_job>0)kill(sync_job,SIGKILL);if(agenda_job>0)kill(agenda_job,SIGKILL);return 0;
}
#ifndef NANO_LIBRARY
int main(int argc,char**argv){umask(077);setenv("TZ",TZ_WARSAW,1);tzset();signal(SIGPIPE,SIG_IGN);signal(SIGTERM,stop);signal(SIGINT,stop);if(argc==4&&!strcmp(argv[1],"--bench")&&(!strcmp(argv[3],"SD")||!strcmp(argv[3],"eMMC")))return bench_read(argv[2],argv[3]);if(argc!=1){
#ifdef NANO_HOST_TEST
 int p;if(argc!=4||strcmp(argv[1],"--test-server")||!number(argv[3],1024,65535,&p)||strlen(argv[2])>PATH_MAX-32)return 2;test_mode=1;webport=(unsigned short)p;snprintf(run_dir,sizeof run_dir,"%s",argv[2]);snprintf(cache_dir,sizeof cache_dir,"%s",argv[2]);snprintf(settings,sizeof settings,"%s/settings",argv[2]);
#else
 (void)argv;return 2;
#endif
 }return daemon_run();}
#endif
