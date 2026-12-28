/* SPDX-License-Identifier: GPL-2.0-only */
/* Native, local-only wpa_supplicant control client. No shell or secret logging. */
#include <ctype.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <stddef.h>

#define WIFI_MAX 12
#define WIFI_REPLY 16384
#define WIFI_LOCAL_ROOT "/run/pd10"
enum wifi_state { W_NO_DEVICE, W_NO_SERVICE, W_IDLE, W_ASSOC, W_LINK, W_IP, W_ERROR };
enum wifi_op { W_STATUS, W_SCAN, W_CONNECT, W_DISCONNECT };
enum wifi_security { W_OPEN, W_PSK, W_UNSUPPORTED };
struct wifi_network { char ssid[33]; int signal, security; };
struct wifi_result {
 int state, count, scanned, ok;
 char iface[16], ssid[33], ip[48], message[80];
 struct wifi_network list[WIFI_MAX];
};
struct wifi_credentials { char ssid[33], pass[65]; int security, hidden; };
struct wifi_ctrl { int fd; char dir[96], path[108]; };
_Static_assert(sizeof(struct wifi_result)<=4096,"worker response must fit a Linux atomic pipe write");
static void wifi_clear(void *ptr,size_t n){volatile unsigned char *p=ptr;while(n--)*p++=0;}
static void wifi_msg(struct wifi_result *r,const char *s){snprintf(r->message,sizeof(r->message),"%s",s);}
static int wifi_hex_digit(unsigned char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
static int wifi_psk_valid(const char *s){size_t n=strlen(s);if(n==64){for(size_t i=0;i<n;i++)if(wifi_hex_digit((unsigned char)s[i])<0)return 0;return 1;}if(n<8||n>63)return 0;for(size_t i=0;i<n;i++)if((unsigned char)s[i]<32||(unsigned char)s[i]>126)return 0;return 1;}
static int wifi_persistent_storage(void){const char *state=getenv("PD10_EMMC_STATE");if(!state||strcmp(state,"rw"))return 0;const char *mode=getenv("PD10_WIFI_PROFILE_MODE_FILE");FILE *f=fopen(mode?mode:"/run/pd10/wlan-profile-mode.txt","r");char b[32];if(!f)return 0;int ok=fgets(b,sizeof b,f)&&!strcmp(b,"persistent\n");fclose(f);return ok;}
static int wifi_sync_profile_at(const char *path){
 char parent[PATH_MAX];const char *slash=strrchr(path,'/');if(!slash||slash==path||strlen(path)>=sizeof(parent))return 0;
 memcpy(parent,path,(size_t)(slash-path));parent[slash-path]=0;
 int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return 0;
 struct stat st;int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&077)&&!fsync(fd);
 if(close(fd))ok=0;
 if(!ok)return 0;
 int dir=open(parent,O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(dir<0)return 0;
 ok=!fsync(dir);if(close(dir))ok=0;return ok;
}
static int wifi_sync_profile(void){return wifi_sync_profile_at("/etc/pd10-wpa.conf");}
static void wifi_stage_ram_profile(const char *root,const struct wifi_credentials *cred){
 size_t n=strlen(cred->ssid),pn=strlen(cred->pass);
 if(!root||!root[0]||!n||n>32||(cred->security!=W_OPEN&&cred->security!=W_PSK))return;
 if(cred->security==W_PSK&&!wifi_psk_valid(cred->pass))return;
 char hex[65],body[320],tmp[PATH_MAX],dst[PATH_MAX];
 static const char digits[]="0123456789abcdef";
 for(size_t i=0;i<n;i++){unsigned char x=(unsigned char)cred->ssid[i];hex[i*2]=digits[x>>4];hex[i*2+1]=digits[x&15];}
 hex[2*n]=0;
 int len=0;
 if(cred->security==W_PSK){
  len=snprintf(body,sizeof(body),"network={\n\tssid=%s\n\tkey_mgmt=WPA-PSK\n%s\tpsk=%s%s%s\n}\n",
   hex,cred->hidden?"\tscan_ssid=1\n":"",pn==64?"":"\"",cred->pass,pn==64?"":"\"");
 }else{
  len=snprintf(body,sizeof(body),"network={\n\tssid=%s\n\tkey_mgmt=NONE\n%s}\n",
   hex,cred->hidden?"\tscan_ssid=1\n":"");
 }
 if(len<=0||(size_t)len>=sizeof(body)||
    snprintf(dst,sizeof(dst),"%s/wpa-ram-profile.conf",root)>=(int)sizeof(dst)||
    snprintf(tmp,sizeof(tmp),"%s/.wpa-ram-profile.XXXXXX",root)>=(int)sizeof(tmp)){
  wifi_clear(body,sizeof(body));return;
 }
 int fd=mkstemp(tmp),ok=fd>=0;
 if(ok){
  ok=!fchmod(fd,0600);
  size_t off=0;
  while(ok&&off<(size_t)len){
   ssize_t z=write(fd,body+off,(size_t)len-off);
   if(z<0&&errno==EINTR)continue;
   if(z<=0)ok=0;else off+=(size_t)z;
  }
  if(close(fd))ok=0;
 }
 wifi_clear(body,sizeof(body));
 if(!ok||rename(tmp,dst)!=0)(void)unlink(tmp);
}
static int wifi_decode_ssid(const char *in,char out[33]){
 size_t n=0;while(*in){unsigned char c=(unsigned char)*in++;
  if(c=='\\'){c=(unsigned char)*in++;if(!c)return 0;
   if(c=='x'){if(!in[0]||!in[1])return 0;int a=wifi_hex_digit((unsigned char)in[0]),b=wifi_hex_digit((unsigned char)in[1]);if(a<0||b<0)return 0;c=(unsigned char)(a*16+b);in+=2;}
   else if(c=='n')c='\n';else if(c=='r')c='\r';else if(c=='t')c='\t';else if(c=='e')c=27;else if(c!='\\'&&c!='"')return 0;
  }
  if(!c||n>=32)return 0;out[n++]=(char)c;
 }out[n]=0;return n>0;
}
static int wifi_security_type(const char *flags){
 if(strstr(flags,"PSK")&&(strstr(flags,"WPA")||strstr(flags,"RSN"))&&!strstr(flags,"WPA-NONE"))return W_PSK;
 if(strstr(flags,"WPA")||strstr(flags,"RSN")||strstr(flags,"WEP")||strstr(flags,"SAE")||strstr(flags,"OWE")||strstr(flags,"PRIVACY")||strstr(flags,"EAP")||strstr(flags,"IBSS")||strstr(flags,"P2P"))return W_UNSUPPORTED;
 return strstr(flags,"[ESS]")?W_OPEN:W_UNSUPPORTED;
}
static int wifi_network_cmp(const void *a,const void *b){const struct wifi_network *x=a,*y=b;return (y->signal>x->signal)-(y->signal<x->signal);}
static void wifi_parse_scan(char *buf,struct wifi_result *r){
 char *save=NULL,*line=strtok_r(buf,"\n",&save);r->count=0;r->scanned=1;
 if(!line||strncmp(line,"bssid",5)){wifi_msg(r,"Invalid scan reply");r->scanned=0;return;}
 while((line=strtok_r(NULL,"\n",&save))){char *fields[5]={line};int good=1;
  for(int i=1;i<5;i++){char *t=strchr(fields[i-1],'\t');if(!t){good=0;break;}*t=0;fields[i]=t+1;}if(!good)continue;
  char *end=NULL;long signal=strtol(fields[2],&end,10);if(!*fields[2]||*end||signal< -200||signal>0)continue;
  struct wifi_network n={0};if(!wifi_decode_ssid(fields[4],n.ssid))continue;n.signal=(int)signal;n.security=wifi_security_type(fields[3]);
  int ix=-1;for(int i=0;i<r->count;i++)if(!strcmp(n.ssid,r->list[i].ssid)&&n.security==r->list[i].security){ix=i;break;}
  if(ix>=0){if(n.signal>r->list[ix].signal)r->list[ix]=n;continue;}
  if(r->count<WIFI_MAX)r->list[r->count++]=n;
  else{int weakest=0;for(int i=1;i<r->count;i++)if(r->list[i].signal<r->list[weakest].signal)weakest=i;if(n.signal>r->list[weakest].signal)r->list[weakest]=n;}
 }qsort(r->list,(size_t)r->count,sizeof(r->list[0]),wifi_network_cmp);
}
static int wifi_iface_name(const char *s){size_t n=strlen(s);if(!n||n>=16||!strcmp(s,"lo")||!strcmp(s,".")||!strcmp(s,".."))return 0;for(size_t i=0;i<n;i++)if(!isalnum((unsigned char)s[i])&&s[i]!='_'&&s[i]!='-'&&s[i]!='.')return 0;return 1;}
static int wifi_discover(char *socket_path,size_t cap,struct wifi_result *r){
 DIR *d=opendir("/sys/class/net");struct dirent *e;int seen=0;struct stat st;
 if(!d){wifi_msg(r,"Wi-Fi interface not detected");return 0;}while((e=readdir(d))){if(!wifi_iface_name(e->d_name))continue;
  char path[128];snprintf(path,sizeof(path),"/sys/class/net/%.15s/wireless",e->d_name);int wireless=!stat(path,&st);
  snprintf(path,sizeof(path),"/sys/class/net/%.15s/phy80211",e->d_name);wireless|=!stat(path,&st);
  if(wireless&&!seen){seen=1;snprintf(r->iface,sizeof(r->iface),"%.15s",e->d_name);}
  const char *roots[]={"/run/wpa_supplicant","/var/run/wpa_supplicant"};
  for(size_t i=0;i<2;i++){snprintf(path,sizeof(path),"%s/%.15s",roots[i],e->d_name);if(!lstat(path,&st)&&S_ISSOCK(st.st_mode)){
    if(strlen(path)>=cap)continue;memcpy(socket_path,path,strlen(path)+1);snprintf(r->iface,sizeof(r->iface),"%.15s",e->d_name);closedir(d);return 1;
  }}
  }closedir(d);r->state=seen?W_NO_SERVICE:W_NO_DEVICE;wifi_msg(r,seen?"wpa_supplicant not running":"Wi-Fi interface not detected");
 if(!seen){FILE *f=fopen("/run/pd10/radio-hif.txt","r");char l[256];if(f){while(fgets(l,sizeof(l),f)){if(strstr(l,"RADIO FW READY PASS")||strstr(l,"RADIO FW READY already set"))wifi_msg(r,"MT6620 firmware ready in test / no WLAN driver");else if(strstr(l,"RADIO FW FAIL"))wifi_msg(r,"MT6620 firmware boot failed / see USB log");else if(strstr(l,"RADIO FW loading"))wifi_msg(r,"MT6620 firmware boot test in progress");else if(strstr(l,"RADIO HIF ownership PASS"))wifi_msg(r,"MT6620 HIF OK / firmware not ready");else if(strstr(l,"RADIO HIF WCIR="))wifi_msg(r,"MT6620 registers accessible / WLAN not ready");}fclose(f);}}
 return 0;
}
static void wifi_ctrl_close(struct wifi_ctrl *c){if(c->fd>=0)close(c->fd);if(c->path[0])unlink(c->path);if(c->dir[0])rmdir(c->dir);c->fd=-1;}
static int wifi_ctrl_open(struct wifi_ctrl *c,const char *remote,const char *root){
 memset(c,0,sizeof(*c));c->fd=-1;struct sockaddr_un peer={.sun_family=AF_UNIX},local={.sun_family=AF_UNIX};
 if(strlen(remote)>=sizeof(peer.sun_path)||strlen(root)+24>=sizeof(c->dir))return 0;
 snprintf(c->dir,sizeof(c->dir),"%s/wifi-ctrl-XXXXXX",root);if(!mkdtemp(c->dir)){c->dir[0]=0;return 0;}
 snprintf(c->path,sizeof(c->path),"%.95s/s",c->dir);strcpy(local.sun_path,c->path);strcpy(peer.sun_path,remote);
 c->fd=socket(AF_UNIX,SOCK_DGRAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
 if(c->fd<0||bind(c->fd,(struct sockaddr*)&local,sizeof(local))||connect(c->fd,(struct sockaddr*)&peer,sizeof(peer))){wifi_ctrl_close(c);return 0;}return 1;
}
static int wifi_recv(struct wifi_ctrl *c,char *buf,size_t cap,int ms){struct pollfd p={.fd=c->fd,.events=POLLIN};if(poll(&p,1,ms)<=0||!(p.revents&POLLIN))return 0;ssize_t n=recv(c->fd,buf,cap-1,MSG_TRUNC);if(n<=0||(size_t)n>=cap)return 0;buf[n]=0;return 1;}
static int wifi_cmd(struct wifi_ctrl *c,const char *cmd,char *buf,size_t cap){size_t n=strlen(cmd);return send(c->fd,cmd,n,0)==(ssize_t)n&&wifi_recv(c,buf,cap,1200);}
static int wifi_ok(struct wifi_ctrl *c,const char *cmd){char buf[128];return wifi_cmd(c,cmd,buf,sizeof(buf))&&(!strcmp(buf,"OK\n")||!strcmp(buf,"OK"));}
static void wifi_status(struct wifi_ctrl *c,struct wifi_result *r){
 char buf[4096],*save=NULL,*line;r->state=W_IDLE;r->ssid[0]=r->ip[0]=0;
 if(!wifi_cmd(c,"STATUS",buf,sizeof(buf))){r->state=W_ERROR;wifi_msg(r,"Wi-Fi service did not respond");return;}
 int complete=0,found=0;for(line=strtok_r(buf,"\n",&save);line;line=strtok_r(NULL,"\n",&save)){
  if(!strncmp(line,"wpa_state=",10)){const char *v=line+10;found=1;if(!strcmp(v,"COMPLETED"))complete=1;else if(!strcmp(v,"SCANNING")||!strcmp(v,"ASSOCIATING")||!strcmp(v,"ASSOCIATED")||!strcmp(v,"AUTHENTICATING")||!strcmp(v,"4WAY_HANDSHAKE")||!strcmp(v,"GROUP_HANDSHAKE"))r->state=W_ASSOC;}
  else if(!strncmp(line,"ssid=",5)){if(!wifi_decode_ssid(line+5,r->ssid))r->ssid[0]=0;}
  else if(!strncmp(line,"ip_address=",11))snprintf(r->ip,sizeof(r->ip),"%.47s",line+11);
 }if(!found){r->state=W_ERROR;wifi_msg(r,"Invalid STATUS reply");}else if(complete)r->state=r->ip[0]&&strcmp(r->ip,"0.0.0.0")?W_IP:W_LINK;
}
static int wifi_scan(struct wifi_ctrl *c,const char *remote,const char *root,struct wifi_result *r){
 struct wifi_ctrl events;char buf[WIFI_REPLY];int event_ok=wifi_ctrl_open(&events,remote,root);int attached=event_ok&&wifi_ok(&events,"ATTACH");
 if(!wifi_ok(c,"SCAN")){wifi_msg(r,"Scan busy or rejected - try again");if(attached)(void)wifi_ok(&events,"DETACH");if(event_ok)wifi_ctrl_close(&events);return 0;}
 int ready=0;if(attached){struct timespec t0,t;clock_gettime(CLOCK_MONOTONIC,&t0);do{
  if(wifi_recv(&events,buf,sizeof(buf),500)){if(strstr(buf,"CTRL-EVENT-SCAN-RESULTS")){ready=1;break;}if(strstr(buf,"CTRL-EVENT-SCAN-FAILED"))break;}
  clock_gettime(CLOCK_MONOTONIC,&t);
 }while(t.tv_sec-t0.tv_sec<8);}
 if(attached)(void)wifi_ok(&events,"DETACH");if(event_ok)wifi_ctrl_close(&events);
 if(!ready){wifi_msg(r,"Scan completion not confirmed - retry");return 0;}
 if(!wifi_cmd(c,"SCAN_RESULTS",buf,sizeof(buf))){wifi_msg(r,"Cannot read scan results");return 0;}
 wifi_parse_scan(buf,r);if(!r->scanned)return 0;wifi_msg(r,r->count?"Select a network":"No visible networks");return 1;
}
static int wifi_connect(struct wifi_ctrl *c,const struct wifi_credentials *cred,struct wifi_result *r){
 size_t n=strlen(cred->ssid),pn=strlen(cred->pass);char buf[128],cmd[200],hex[65];int result=0;
 if(!n||n>32||(cred->security!=W_OPEN&&cred->security!=W_PSK)||(cred->security==W_PSK&&!wifi_psk_valid(cred->pass))){wifi_msg(r,"Invalid network or password");return 0;}
 if(!wifi_cmd(c,"ADD_NETWORK",buf,sizeof(buf))){wifi_msg(r,"Cannot create temporary profile");return 0;}
 char *end;long id=strtol(buf,&end,10);if(end==buf||id<0||id>INT_MAX||(*end&&strcmp(end,"\n"))){wifi_msg(r,"Cannot create temporary profile");return 0;}
 static const char digits[]="0123456789abcdef";for(size_t i=0;i<n;i++){unsigned char x=(unsigned char)cred->ssid[i];hex[i*2]=digits[x>>4];hex[i*2+1]=digits[x&15];}hex[2*n]=0;
 snprintf(cmd,sizeof(cmd),"SET_NETWORK %ld ssid %s",id,hex);if(!wifi_ok(c,cmd))goto fail;
 snprintf(cmd,sizeof(cmd),"SET_NETWORK %ld key_mgmt %s",id,cred->security==W_PSK?"WPA-PSK":"NONE");if(!wifi_ok(c,cmd))goto fail;
 if(cred->hidden){snprintf(cmd,sizeof(cmd),"SET_NETWORK %ld scan_ssid 1",id);if(!wifi_ok(c,cmd))goto fail;}
 if(cred->security==W_PSK){/* WPA config parses quoted passphrases literally up to the last quote. ASCII controls are rejected above. */
  if(pn==64)snprintf(cmd,sizeof(cmd),"SET_NETWORK %ld psk %s",id,cred->pass);
  else snprintf(cmd,sizeof(cmd),"SET_NETWORK %ld psk \"%s\"",id,cred->pass);
  int ok=wifi_ok(c,cmd);wifi_clear(cmd,sizeof(cmd));if(!ok)goto fail;
 }
 snprintf(cmd,sizeof(cmd),"SELECT_NETWORK %ld",id);if(!wifi_ok(c,cmd))goto fail;
 result=1;
 if(wifi_persistent_storage()){
  if(!wifi_ok(c,"SAVE_CONFIG"))wifi_msg(r,"Connection requested, but profile was not saved");
  else if(wifi_sync_profile())wifi_msg(r,"Connection requested; profile saved root-only on eMMC");
  else wifi_msg(r,"Profile written, but eMMC sync failed; durability is uncertain");
 }else wifi_msg(r,"Connection requested; profile is RAM-only and will be lost on restart");
 goto done;
fail:snprintf(cmd,sizeof(cmd),"REMOVE_NETWORK %ld",id);(void)wifi_ok(c,cmd);wifi_msg(r,"Connection request rejected");
done:wifi_clear(cmd,sizeof(cmd));return result;
}
static struct wifi_result wifi_perform(enum wifi_op op,const struct wifi_credentials *cred,const char *test_remote,const char *root){
 struct wifi_result r={.state=W_NO_DEVICE};char remote[108];struct wifi_ctrl c;
 if(test_remote){if(strlen(test_remote)>=sizeof(remote))return r;strcpy(remote,test_remote);strcpy(r.iface,"test0");}else if(!wifi_discover(remote,sizeof(remote),&r))return r;
 if(!wifi_ctrl_open(&c,remote,root)){r.state=W_NO_SERVICE;wifi_msg(&r,"Cannot open Wi-Fi control socket");return r;}
 if(op==W_SCAN)r.ok=wifi_scan(&c,remote,root,&r);
 else if(op==W_CONNECT){r.ok=wifi_connect(&c,cred,&r);if(r.ok&&!test_remote)wifi_stage_ram_profile(root,cred);}
 else if(op==W_DISCONNECT){r.ok=wifi_ok(&c,"DISCONNECT");wifi_msg(&r,r.ok?"Disconnected":"Disconnect rejected");}
 else r.ok=1;
 wifi_status(&c,&r);wifi_ctrl_close(&c);return r;
}
static struct wifi_result wifi_data={.state=W_NO_DEVICE,.message="Wi-Fi interface not detected"};
static int wifi_pipe=-1;static pid_t wifi_pid=-1;static enum wifi_op wifi_pending;
static int wifi_start(enum wifi_op op, const struct wifi_credentials *cred){
 if(wifi_pid>0)return 0;int f[2];if(pipe(f))return 0;pid_t pid=fork();if(pid<0){close(f[0]);close(f[1]);return 0;}
 if(!pid){close(f[0]);struct wifi_result r=wifi_perform(op,cred,NULL,WIFI_LOCAL_ROOT);ssize_t n;do{n=write(f[1],&r,sizeof(r));}while(n<0&&errno==EINTR);close(f[1]);_exit(n==(ssize_t)sizeof(r)?0:1);}
 close(f[1]);int fl=fcntl(f[0],F_GETFL);if(fl<0||fcntl(f[0],F_SETFL,fl|O_NONBLOCK)<0){close(f[0]);kill(pid,SIGKILL);waitpid(pid,NULL,0);return 0;}
 wifi_pipe=f[0];wifi_pid=pid;wifi_pending=op;return 1;
}
static int wifi_poll(void){
 if(wifi_pid<0)return 0;struct wifi_result r;ssize_t n=read(wifi_pipe,&r,sizeof(r));if(n<0&&(errno==EAGAIN||errno==EINTR))return 0;
 close(wifi_pipe);wifi_pipe=-1;while(waitpid(wifi_pid,NULL,0)<0&&errno==EINTR){}wifi_pid=-1;
 if(n!=(ssize_t)sizeof(r)){wifi_data.state=W_ERROR;wifi_msg(&wifi_data,"Wi-Fi worker failed");return 1;}
 struct wifi_result old=wifi_data;if(wifi_pending==W_STATUS&&r.state!=W_ERROR&&r.state!=W_NO_DEVICE&&r.state!=W_NO_SERVICE){if(old.state!=W_NO_DEVICE&&old.state!=W_NO_SERVICE)memcpy(r.message,old.message,sizeof(r.message));else wifi_msg(&r,r.state==W_ASSOC?"Connecting...":"Wi-Fi ready");}
 if(!r.scanned&&r.state!=W_NO_DEVICE&&r.state!=W_NO_SERVICE&&!strcmp(old.iface,r.iface)){r.count=old.count;memcpy(r.list,old.list,sizeof(r.list));}
 wifi_data=r;return 1;
}
static void wifi_stop(void){if(wifi_pid>0){kill(wifi_pid,SIGKILL);waitpid(wifi_pid,NULL,0);close(wifi_pipe);wifi_pid=-1;wifi_pipe=-1;}}
static const char *wifi_state_text(int state){switch(state){case W_NO_DEVICE:return "NO DRIVER";case W_NO_SERVICE:return "NO SERVICE";case W_IDLE:return "DISCONNECTED";case W_ASSOC:return "CONNECTING";case W_LINK:return "LINK / NO IP";case W_IP:return "CONNECTED";default:return "SERVICE ERROR";}}
