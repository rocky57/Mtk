/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef NANO_MUSIC_UI_H
#define NANO_MUSIC_UI_H
#include <stdarg.h>
/* Modern Bento Glass Music / Internet Radio / Spotify / Chromecast UI.
 * HOME renders bounded service snapshots and publishes private requests.
 * Credentials, discovery, network I/O and PCM remain in their owning workers. */
#define MUSIC_ROWS 30
#define MUSIC_CATALOG_CAP 32769
#define MUSIC_COVER_MAX 192
#define MUSIC_COVER_HDR 12

struct music_row {char type[12],key[256],title[256],subtitle[256];int flags;};
struct music_catalog {
 char generation[33],kind[24],context[256];int offset,next,total,count;
 struct music_row rows[MUSIC_ROWS];
};
static struct music_catalog music_catalog;
static int music_screen,music_tab,music_list_kind,music_list_page,music_pending,music_loading,music_search_edit;
static int music_keys,music_search_type,music_volume=-1,music_cast_volume=25,music_local_volume=60;
static unsigned music_serial;
static int music_status_local,music_list_failed;
static char music_list_retry_action[32],music_list_retry_arg[301];
static time_t music_next_poll,music_deadline;
static const char *music_run_dir="/run/pd10";
static char music_status[192]="Wybierz źródło muzyki",spotify_status[192]="",music_cast_status[192];
static char music_playback[2049],music_local_hint[160],music_query[129];
static char music_radio_title[128]="",music_radio_group[64]="",music_radio_url[512]="";
static char music_radio_local_status[192]="";
static int music_output_cast,music_cast_modal,music_cast_page;
struct music_cast_dev { char ip[32], name[96]; };
static struct music_cast_dev music_cast_devs[16];
static int music_cast_dev_count;
static char music_request_id[33],music_expected_catalog[33];
static char music_spotify_device[256],music_cast_device[256];
static char music_spotify_key[256],music_cast_key[256];
static const char *music_kinds[]={"","devices","playlists","saved","cast","playlist_tracks","album_tracks","artist_albums","search_track","search_album","search_artist","radio_presets","radio_pl","radio_top"};

/* Animation & cover-art state (integer-only, zero libm, non-blocking). */
static unsigned music_anim_phase;
static uint64_t music_anim_next_ms;
static int music_vol_anim=-1;
static int music_cover_ok,music_cover_w,music_cover_h;
static ino_t music_cover_ino;
static time_t music_cover_mtime;
static uint16_t music_cover_buf[MUSIC_COVER_MAX * MUSIC_COVER_MAX];

static void music_hint(const char *format,...){va_list ap;va_start(ap,format);vsnprintf(music_status,sizeof music_status,format,ap);va_end(ap);music_status_local=1;}
static time_t music_now(void){struct timespec t;return clock_gettime(CLOCK_MONOTONIC,&t)?0:t.tv_sec;}
static int music_path(char *out,size_t cap,const char *name){int n=snprintf(out,cap,"%s/%s",music_run_dir,name);return n>=0&&(size_t)n<cap;}
static int music_read(const char *name,char *out,size_t cap,struct stat *state){
 char path[PATH_MAX];out[0]=0;if(cap<2||!music_path(path,sizeof path,name))return 0;
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return 0;
 struct stat st;size_t used=0;int ok=0;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uintmax_t)st.st_size>=cap)goto done;
 while(used<(size_t)st.st_size){ssize_t n=read(fd,out+used,(size_t)st.st_size-used);if(n<0&&errno==EINTR)continue;if(n<=0)goto done;used+=(size_t)n;}
 char extra;ssize_t n;do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);
 if(n!=0||memchr(out,0,used))goto done;out[used]=0;
 for(size_t i=0;i<used;i++)if(((unsigned char)out[i]<32&&out[i]!='\n')||out[i]==127)out[i]=' ';
 if(state)*state=st;ok=1;
 done:close(fd);if(!ok)out[0]=0;return ok;
}
static int music_set(char *dest,size_t cap,const char *name,const char *fallback){
 char next[4097];if(!cap||cap>sizeof next)return 0;
 if(!music_read(name,next,cap,NULL)||!next[0]){
  size_t len=strnlen(fallback,cap-1);memcpy(next,fallback,len);next[len]=0;
 }
 size_t n=strnlen(next,cap);if(n==cap)return 0;
 while(n&&next[n-1]=='\n')next[--n]=0;
 int changed=strcmp(dest,next)!=0;memcpy(dest,next,n+1);return changed;
}
static int music_token(const char *s,size_t cap){size_t n=strlen(s);if(!n||n>=cap)return 0;for(size_t i=0;i<n;i++)if(!((s[i]>='a'&&s[i]<='z')||(s[i]>='A'&&s[i]<='Z')||(s[i]>='0'&&s[i]<='9')||s[i]=='_'||s[i]=='-'))return 0;return 1;}
static int music_num(const char *s,int min,int max,int *value){char *end;errno=0;long n=strtol(s,&end,10);if(!*s||*end||errno||n<min||n>max)return 0;*value=(int)n;return 1;}
static int music_parts(char *s,char **parts,int max){char *save;int n=0;for(char *p=strtok_r(s," ",&save);p;p=strtok_r(NULL," ",&save)){if(n==max)return -1;parts[n++]=p;}return n;}
static int music_hex_digit(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
static int music_unhex(const char *s,char *out,size_t cap){
 out[0]=0;if(!strcmp(s,"-"))return 1;size_t n=strlen(s);if(!n||(n&1)||n/2>=cap)return 0;
 for(size_t i=0;i<n;i+=2){int a=music_hex_digit(s[i]),b=music_hex_digit(s[i+1]);if(a<0||b<0)return 0;unsigned c=(unsigned)(a*16+b);if(c<32||c==127)return 0;out[i/2]=(char)c;}out[n/2]=0;
 const unsigned char *p=(const unsigned char*)out;
 while(*p){if(*p<128){p++;continue;}unsigned c=*p++,value,min;int count;
  if((c&0xe0)==0xc0){count=1;value=c&31;min=128;}else if((c&0xf0)==0xe0){count=2;value=c&15;min=2048;}else if((c&0xf8)==0xf0){count=3;value=c&7;min=65536;}else return 0;
  while(count--){if((*p&0xc0)!=0x80)return 0;value=(value<<6)|(*p++&63);}if(value<min||value>0x10ffff||(value>=0xd800&&value<=0xdfff)||(value>=0x80&&value<0xa0))return 0;
 }return 1;
}
static void music_hex(const char *s,char *out){const char *h="0123456789abcdef";while(*s){unsigned c=(unsigned char)*s++;*out++=h[c>>4];*out++=h[c&15];}*out=0;}
static int music_kind(const char *s){for(size_t i=1;i<sizeof music_kinds/sizeof *music_kinds;i++)if(!strcmp(s,music_kinds[i]))return (int)i;return 0;}
static int music_type(const char *s){const char *a[]={"device","cast","playlist","track","album","artist","radio"};for(size_t i=0;i<sizeof a/sizeof *a;i++)if(!strcmp(s,a[i]))return 1;return 0;}

/* Bounded binary cover-art loader:
 * Format: "PD10CVR1" (8B) + uint16_t width LE + uint16_t height LE + RGB565[w*h].
 * Strictly rejects symlinks, wrong magic, oversized dimensions, or truncated files. */
static int music_load_cover(void){
 char path[PATH_MAX];
 if(!music_path(path,sizeof path,"music-cover.rgb565")){music_cover_ok=0;return 0;}
 struct stat st;
 if(lstat(path,&st)||!S_ISREG(st.st_mode)){int was=music_cover_ok;music_cover_ok=0;music_cover_ino=0;return was;}
 if(music_cover_ok&&st.st_ino==music_cover_ino&&st.st_mtime==music_cover_mtime)return 0;
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0){music_cover_ok=0;return 0;}
 unsigned char hdr[MUSIC_COVER_HDR];
 int ok=0,w=0,h=0;
 ssize_t got=read(fd,hdr,sizeof hdr);
 if(got==MUSIC_COVER_HDR&&!memcmp(hdr,"PD10CVR1",8)){
  w=(int)hdr[8]|((int)hdr[9]<<8);
  h=(int)hdr[10]|((int)hdr[11]<<8);
  size_t expect=(size_t)w*(size_t)h*2U;
  if(w>=16&&w<=MUSIC_COVER_MAX&&h>=16&&h<=MUSIC_COVER_MAX&&
     (uintmax_t)st.st_size==(uintmax_t)(MUSIC_COVER_HDR+expect)){
   unsigned char *dst=(unsigned char*)music_cover_buf;
   size_t used=0;
   while(used<expect){
    ssize_t n=read(fd,dst+used,expect-used);
    if(n<0&&errno==EINTR)continue;
    if(n<=0)break;
    used+=(size_t)n;
   }
   if(used==expect)ok=1;
  }
 }
 close(fd);
 music_cover_ok=ok;
 music_cover_w=ok?w:0;
 music_cover_h=ok?h:0;
 music_cover_ino=ok?st.st_ino:0;
 music_cover_mtime=ok?st.st_mtime:0;
 return 1;
}

static int music_read_radio_current(void){
 char b[768];
 if(!music_read("radio-current.txt",b,sizeof b,NULL)||!b[0])return 0;
 char *l1=b,*l2=strchr(l1,'\n'),*l3=NULL;
 if(l2){*l2++=0;l3=strchr(l2,'\n');if(l3){*l3++=0;char *nl=strchr(l3,'\n');if(nl)*nl=0;}}
 int ch=strcmp(music_radio_title,l1)!=0;
 snprintf(music_radio_title,sizeof music_radio_title,"%.*s",(int)(sizeof music_radio_title-1),l1);
 snprintf(music_radio_group,sizeof music_radio_group,"%.*s",(int)(sizeof music_radio_group-1),l2?l2:"Radio internetowe");
 snprintf(music_radio_url,sizeof music_radio_url,"%.*s",(int)(sizeof music_radio_url-1),l3?l3:"");
 return ch;
}

static int music_parse_catalog(char *body,struct music_catalog *out){
 struct music_catalog next={0};char *save,*p=strtok_r(body,"\n",&save),*t[8];
 if(!p||music_parts(p,t,8)!=8||strcmp(t[0],"PD10MUSIC")||strcmp(t[1],"2")||!music_token(t[2],33)||!music_kind(t[3])||
  !music_num(t[4],0,1000000,&next.offset)||!music_num(t[5],-1,1000000,&next.next)||!music_num(t[6],-1,1000000,&next.total)||!music_unhex(t[7],next.context,sizeof next.context))return 0;
 if(next.next>=0&&next.next<=next.offset)return 0;
 snprintf(next.generation,sizeof next.generation,"%s",t[2]);snprintf(next.kind,sizeof next.kind,"%s",t[3]);
 while((p=strtok_r(NULL,"\n",&save))){
  if(next.count>=MUSIC_ROWS||music_parts(p,t,6)!=6||strcmp(t[0],"ITEM")||!music_type(t[1])||strlen(t[2])>=sizeof next.rows[0].key)return 0;
  for(const char *q=t[2];*q;q++)if((unsigned char)*q<33||(unsigned char)*q>126)return 0;
  struct music_row *r=&next.rows[next.count++];snprintf(r->type,sizeof r->type,"%s",t[1]);snprintf(r->key,sizeof r->key,"%s",t[2]);
  if(!music_num(t[3],0,7,&r->flags)||!music_unhex(t[4],r->title,sizeof r->title)||!r->title[0]||!music_unhex(t[5],r->subtitle,sizeof r->subtitle))return 0;
 }*out=next;return 1;
}
static int music_read_catalog(void){
 static char body[MUSIC_CATALOG_CAP];struct music_catalog next;
 if(!music_read("music-catalog.txt",body,sizeof body,NULL)||!music_parse_catalog(body,&next)||strcmp(next.generation,music_expected_catalog))return 0;
 music_catalog=next;if(!music_cast_modal)music_list_kind=music_kind(next.kind);else music_cast_page=0;music_list_page=0;music_loading=music_list_failed=0;return 1;
}
static int music_selection(void){
 char body[1600],sp[256]="",cast[256]="",spkey[256]="",castkey[256]="";int volume=-1,cast_volume=25,local_volume=music_local_volume;
 if(music_read("music-selection.txt",body,sizeof body,NULL)){
  char *save,*p=strtok_r(body,"\n",&save),*t[3];int valid=p&&!strcmp(p,"PD10MUSIC 2"),seen=0;
  while(valid&&(p=strtok_r(NULL,"\n",&save))){int n=music_parts(p,t,3);
   if(n==3&&!strcmp(t[0],"SPOTIFY")&&!(seen&1)&&strlen(t[1])<sizeof spkey){valid=music_unhex(t[2],sp,sizeof sp);snprintf(spkey,sizeof spkey,"%s",strcmp(t[1],"-")?t[1]:"");seen|=1;}
   else if(n==3&&!strcmp(t[0],"CAST")&&!(seen&2)&&strlen(t[1])<sizeof castkey){valid=music_unhex(t[2],cast,sizeof cast);snprintf(castkey,sizeof castkey,"%s",strcmp(t[1],"-")?t[1]:"");seen|=2;}
   else if(n==2&&!strcmp(t[0],"VOLUME")&&!(seen&4)){valid=music_num(t[1],-1,100,&volume);seen|=4;}
   else if(n==2&&!strcmp(t[0],"CASTVOLUME")&&!(seen&8)){valid=music_num(t[1],0,70,&cast_volume);seen|=8;}
   else if(n==2&&!strcmp(t[0],"LOCALVOLUME")&&!(seen&16)){valid=music_num(t[1],0,100,&local_volume);seen|=16;}
   else valid=0;
  }if(!valid||(seen&7)!=7){sp[0]=cast[0]=spkey[0]=castkey[0]=0;volume=-1;}
 }
 int changed=strcmp(sp,music_spotify_device)||strcmp(cast,music_cast_device)||strcmp(spkey,music_spotify_key)||strcmp(castkey,music_cast_key)||volume!=music_volume||cast_volume!=music_cast_volume||local_volume!=music_local_volume;
 snprintf(music_spotify_device,sizeof music_spotify_device,"%s",sp);snprintf(music_cast_device,sizeof music_cast_device,"%s",cast);
 snprintf(music_spotify_key,sizeof music_spotify_key,"%s",spkey);snprintf(music_cast_key,sizeof music_cast_key,"%s",castkey);music_volume=volume;music_cast_volume=cast_volume;music_local_volume=local_volume;return changed;
}
static int music_allowed(const char *action){
 const char *a[]={"spotify_play","spotify_pause","spotify_next","spotify_previous","spotify_state","spotify_devices","spotify_playlists","spotify_saved","spotify_search","spotify_volume","cast_devices","cast_select","cast_mp3","cast_radio","cast_play","cast_pause","cast_stop","cast_volume","local_volume","music_open","music_select","music_play","music_play_cast","music_page","radio_presets","radio_pl","radio_top","radio_play_local","radio_stop_local"};
 for(size_t i=0;i<sizeof a/sizeof *a;i++)if(!strcmp(action,a[i]))return 1;return 0;
}
static int music_send(const char *action,const char *arg,int listing){
 if(!music_allowed(action)||!arg||strlen(arg)>300){music_hint("Nieprawidłowe polecenie muzyki");return 0;}
 for(const char *p=arg;*p;p++)if((unsigned char)*p<33||(unsigned char)*p>126)return 0;
 if(music_pending){music_hint("Trwa poprzednie polecenie. Poczekaj na wynik.");return 0;}
 char target[PATH_MAX],tmp[PATH_MAX],body[512],id[33];struct stat st;struct timespec ts;
 if(!music_path(target,sizeof target,"music-action")||!music_path(tmp,sizeof tmp,".music-action.XXXXXX"))goto failed;
 if(!lstat(target,&st)){music_hint("Poprzednie polecenie czeka na usługę");return 0;}if(errno!=ENOENT||clock_gettime(CLOCK_MONOTONIC,&ts))goto failed;
 snprintf(id,sizeof id,"%08x%08x%08x",(unsigned)ts.tv_sec,(unsigned)ts.tv_nsec,(unsigned)getpid()^++music_serial);
 int len=snprintf(body,sizeof body,"PD10MUSIC 2 %s %s %s\n",id,action,arg);if(len<0||(size_t)len>=sizeof body)goto failed;
 int fd=mkstemp(tmp);if(fd<0)goto failed;int ok=fchmod(fd,0600)==0;size_t off=0;
 while(ok&&off<(size_t)len){ssize_t n=write(fd,body+off,(size_t)len-off);if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}off+=(size_t)n;}
 if(close(fd))ok=0;if(!ok||rename(tmp,target)){unlink(tmp);goto failed;}
 snprintf(music_request_id,sizeof music_request_id,"%s",id);music_pending=1;music_deadline=ts.tv_sec+110;music_next_poll=ts.tv_sec+20;
 if(listing){music_list_failed=0;snprintf(music_list_retry_action,sizeof music_list_retry_action,"%s",action);snprintf(music_list_retry_arg,sizeof music_list_retry_arg,"%s",arg);snprintf(music_expected_catalog,sizeof music_expected_catalog,"%s",id);music_loading=1;music_catalog.count=0;music_list_page=0;}
 music_hint("Polecenie wysłane. Czekam na wynik...");return 1;
 failed:music_hint("Nie udało się wysłać polecenia do usługi");return 0;
}
static int music_command(const char *action){return music_send(action,"-",0);}
static void music_remove_unclaimed(void){
 char body[512],target[PATH_MAX],prefix[64];struct stat st,now;
 if(!music_read("music-action",body,sizeof body,&st)||st.st_uid!=geteuid()||(st.st_mode&07777)!=0600)return;
 snprintf(prefix,sizeof prefix,"PD10MUSIC 2 %s ",music_request_id);
 if(strncmp(body,prefix,strlen(prefix))||!music_path(target,sizeof target,"music-action")||lstat(target,&now)||now.st_dev!=st.st_dev||now.st_ino!=st.st_ino)return;
 unlink(target);
}
static int refresh_music(void){
 int changed=0;
 if(!music_screen){
  if(!music_status_local)changed|=music_set(music_status,sizeof music_status,"music-status.txt","Wybierz muzykę lub urządzenie");
  changed|=music_set(music_playback,sizeof music_playback,"spotify-playback.txt","");
  changed|=music_set(music_cast_status,sizeof music_cast_status,"cast-status.txt","");
  changed|=music_set(music_radio_local_status,sizeof music_radio_local_status,"radio-local-status.txt","");
  changed|=music_read_radio_current();
  return changed;
 }
 char body[192];
 if(!music_status_local)changed|=music_set(music_status,sizeof music_status,"music-status.txt",music_pending?"Czekam na usługę...":"Wybierz muzykę lub urządzenie");
 if(music_pending&&music_read("music-response.txt",body,sizeof body,NULL)){
  body[strcspn(body,"\n")]=0;char *t[4];
  if(music_parts(body,t,4)==4&&!strcmp(t[0],"PD10MUSIC")&&!strcmp(t[1],"2")&&!strcmp(t[2],music_request_id)){
   if(!strcmp(t[3],"DONE")||!strcmp(t[3],"FAILED")){
    music_pending=0;music_status_local=0;changed=1;changed|=music_set(music_status,sizeof music_status,"music-status.txt","Brak wyniku usługi");
    if(music_loading){if(strcmp(t[3],"DONE")||!music_read_catalog()){music_catalog.count=0;music_loading=0;music_list_failed=1;if(!strcmp(t[3],"DONE"))music_hint("Brak poprawnej listy. Odśwież wynik.");}}
   }
  }
 }
 time_t now=music_now();if(music_pending&&now&&now>=music_deadline){music_remove_unclaimed();music_pending=music_loading=0;music_list_failed=1;music_catalog.count=0;music_hint("Brak odpowiedzi usługi. Sprawdź połączenie i spróbuj ponownie.");changed=1;}
 changed|=music_set(spotify_status,sizeof spotify_status,"spotify-status.txt","");
 changed|=music_set(music_playback,sizeof music_playback,"spotify-playback.txt","");
 changed|=music_set(music_cast_status,sizeof music_cast_status,"cast-status.txt","");
 changed|=music_set(music_radio_local_status,sizeof music_radio_local_status,"radio-local-status.txt","");
 changed|=music_selection();
 changed|=music_read_radio_current();
 changed|=music_load_cover();
 if(music_tab==1&&!music_list_kind&&!music_search_edit&&!music_pending&&music_spotify_key[0]&&now&&now>=music_next_poll){if(music_command("spotify_state"))changed=1;else music_next_poll=now+20;}
 return changed;
}
static int music_radio_active(void);
static int music_spotify_active(void);
static void music_load_cast_devs(void){
 int n=0;
 if(!strcmp(music_catalog.kind,"cast")&&music_catalog.count>0){
  for(int i=0;i<music_catalog.count&&n<16;i++){
   const struct music_row *r=&music_catalog.rows[i];
   if(!r->key[0])continue;
   snprintf(music_cast_devs[n].ip,sizeof music_cast_devs[n].ip,"%.31s",r->key);
   snprintf(music_cast_devs[n].name,sizeof music_cast_devs[n].name,"%.95s",r->title[0]?r->title:r->key);
   n++;
  }
 }
 if(n==0){
  char buf[4096];
  if(music_read("cast-devices.txt",buf,sizeof buf,NULL)&&buf[0]){
   char *sv=NULL;
   for(char *line=strtok_r(buf,"\n",&sv);line&&n<16;line=strtok_r(NULL,"\n",&sv)){
    char *sp=strchr(line,' ');
    if(!sp)sp=strchr(line,'\t');
    if(sp){*sp++=0;while(*sp==' '||*sp=='\t')sp++;}
    if(!line[0])continue;
    const char *sfx="._googlecast._tcp.local";
    if(sp&&*sp){char *end=strstr(sp,sfx);if(end)*end=0;}
    snprintf(music_cast_devs[n].ip,sizeof music_cast_devs[n].ip,"%.31s",line);
    snprintf(music_cast_devs[n].name,sizeof music_cast_devs[n].name,"%.95s",(sp&&*sp)?sp:line);
    n++;
   }
  }
 }
 music_cast_dev_count=n;
}
static int music_local_command(const char *name){char path[PATH_MAX];int ok=music_path(path,sizeof path,name)&&audio_request(path);snprintf(music_local_hint,sizeof music_local_hint,"%s",ok?"Polecenie wysłane do odtwarzacza":"Nie udało się wysłać polecenia");return ok;}
static void music_open(void){
 music_screen=1;
 music_list_kind=music_search_edit=music_cast_modal=0;
 music_list_page=music_cast_page=0;
 music_next_poll=music_now()+20;
 refresh_music();
 /* Open directly on the currently active source tab (Radio -> RADIO, Spotify -> SPOTIFY, else MP3). */
 if(music_radio_active())music_tab=3;
 else if(music_spotify_active())music_tab=1;
 else music_tab=0;
}
static int music_browse(int kind){
 const char *action=kind==1?"spotify_devices":kind==2?"spotify_playlists":kind==3?"spotify_saved":kind==4?"cast_devices":kind==11?"radio_presets":kind==12?"radio_pl":"radio_top";
 if(!music_send(action,kind==2||kind==3?"0":"-",1))return 0;music_list_kind=kind;music_search_edit=0;return 1;
}
static int music_search_submit(void){
 size_t n=strlen(music_query);while(n&&music_query[n-1]==' ')music_query[--n]=0;const char *q=music_query;while(*q==' ')q++;
 if(!*q){music_hint("Wpisz tytuł lub wykonawcę");return 0;}
 char hex[257],arg[280];music_hex(q,hex);snprintf(arg,sizeof arg,"%s:%s",music_search_type==1?"album":music_search_type==2?"artist":"track",hex);
 if(!music_send("spotify_search",arg,1))return 0;music_list_kind=8+music_search_type;music_search_edit=0;return 1;
}
static void music_row_command(int index,int play){
 if(music_loading||music_pending||index<0||index>=music_catalog.count)return;struct music_row *r=&music_catalog.rows[index];
 if(r->flags&2){music_hint("Ta pozycja nie jest dostępna do odtwarzania");return;}
 char arg[64];snprintf(arg,sizeof arg,"%s:%d",music_catalog.generation,index);
 if(!strcmp(r->type,"device")||!strcmp(r->type,"cast"))music_send("music_select",arg,0);
 else if(play||!strcmp(r->type,"track")||!strcmp(r->type,"radio")){
  if(!strcmp(r->type,"radio")){
   snprintf(music_radio_title,sizeof music_radio_title,"%.*s",(int)(sizeof music_radio_title-1),r->title);
   snprintf(music_radio_group,sizeof music_radio_group,"%.*s",(int)(sizeof music_radio_group-1),r->subtitle);
   snprintf(music_radio_url,sizeof music_radio_url,"%.*s",(int)(sizeof music_radio_url-1),r->key);
   if(music_send(music_output_cast?"music_play_cast":"music_play",arg,0)){
    music_list_kind=0;music_tab=3;
   }
   return;
  }
  music_send("music_play",arg,0);
 }
 else music_send("music_open",arg,1);
}
static void music_page_change(int direction){
 if(music_pending||music_loading)return;
 if(direction>0&&(music_list_page+1)*5<music_catalog.count){music_list_page++;return;}
 if(direction<0&&music_list_page>0){music_list_page--;return;}
 int offset=direction>0?music_catalog.next:music_catalog.offset>=(!strcmp(music_catalog.kind,"devices")?30:10)?music_catalog.offset-(!strcmp(music_catalog.kind,"devices")?30:10):-1;
 if(offset<0)return;char arg[64];snprintf(arg,sizeof arg,"%s:%d",music_catalog.generation,offset);music_send("music_page",arg,1);
}
static void music_refresh_list(void){
 if(music_list_failed&&music_list_retry_action[0]){char action[32],arg[301];memcpy(action,music_list_retry_action,sizeof action);memcpy(arg,music_list_retry_arg,sizeof arg);music_send(action,arg,1);return;}
 if((music_list_kind>=1&&music_list_kind<=4)||(music_list_kind>=11&&music_list_kind<=13)){music_browse(music_list_kind);return;}
 if(music_list_kind>=8){music_search_submit();return;}
 if(music_catalog.generation[0]){char arg[64];snprintf(arg,sizeof arg,"%s:%d",music_catalog.generation,music_catalog.offset);music_send("music_page",arg,1);}
}

/* Shared playback state helper for live animations (MP3 + Radio + Spotify + Cast). */
#define PD10_MUSIC_ANY_PLAYING 1
static int music_radio_active(void){
 return (strstr(music_radio_local_status,"STREAMING")||strstr(music_radio_local_status,"Odtwarzanie")||
         strstr(music_radio_local_status,"Playing")||strstr(music_radio_local_status,"Łączenie")||
         strstr(music_status,"Radio playing")||strstr(music_status,"Local radio started")||
         (music_radio_title[0]&&(strstr(music_cast_status,"radio")||strstr(music_cast_status,"acknowledged"))));
}
static int music_spotify_active(void){
 return (strstr(music_playback,"State: playing")||strstr(music_playback,"Playing")||
         strstr(music_status,"Playing"));
}
static int music_any_playing(void){
 int mp3_on=(strstr(audio_label,"PLAY")||strstr(audio_label,"Play")||strstr(audio_label,"GRA")||
             strstr(music_local_hint,"Wysłano")||strstr(music_local_hint,"Odtwarzanie"));
 int radio_on=music_radio_active();
 int spot_on=music_spotify_active();
 int cast_on=(strstr(music_cast_status,"acknowledged")||strstr(music_cast_status,"streaming")||
              strstr(music_cast_status,"playing"));
 return mp3_on||radio_on||spot_on||cast_on;
}
static int music_is_playing(void){
 return music_any_playing();
}
static const char *music_active_source_badge(void){
 if(music_radio_active())return music_output_cast?"CAST RADIO":"RADIO • LIVE";
 if(music_spotify_active())return "SPOTIFY • LIVE";
 if(strstr(audio_label,"PLAY")||strstr(audio_label,"Play")||strstr(audio_label,"GRA"))return "MP3 • LIVE";
 if(strstr(music_cast_status,"acknowledged")||strstr(music_cast_status,"playing"))return "CAST • LIVE";
 return "MUZYKA";
}
static void music_widget_summary(char *out,size_t cap){
 if(!out||cap<2)return;
 if(strstr(music_radio_local_status,"STREAMING")||strstr(music_radio_local_status,"Odtwarzanie")||strstr(music_radio_local_status,"Playing")||strstr(music_radio_local_status,"Łączenie")||strstr(music_status,"Radio playing")||strstr(music_status,"Local radio started")){
  snprintf(out,cap,"RADIO: %.48s",music_radio_title[0]?music_radio_title:"Radio internetowe");
  return;
 }
 if(strstr(music_playback,"State: playing")||strstr(music_playback,"Playing")){
  snprintf(out,cap,"SPOTIFY: %.48s",music_playback);
  return;
 }
 if(strstr(audio_label,"PLAY")||strstr(audio_label,"Play")||strstr(audio_label,"GRA")){
  snprintf(out,cap,"%.56s",audio_label);
  return;
 }
 if(music_radio_title[0]&&strstr(music_cast_status,"acknowledged")){
  snprintf(out,cap,"CAST RADIO: %.44s",music_radio_title);
  return;
 }
 snprintf(out,cap,"%.56s",music_status[0]?music_status:audio_label);
}
static int music_ui_animating(void){
 return music_screen&&!music_search_edit&&!music_list_kind&&(music_is_playing()||music_pending);
}
static int music_ui_tick(uint64_t now_ms,int allow){
 if(!allow||!music_screen||music_search_edit||music_list_kind)return 0;
 int target_v=music_tab==1?(music_volume>=0?music_volume:0):
              (music_tab==2||music_output_cast)?(music_cast_volume*100/70):music_local_volume;
 int vol_dirty=0;
 if(music_vol_anim<0)music_vol_anim=target_v;
 else if(music_vol_anim!=target_v){music_vol_anim=bento_ease_out(music_vol_anim,target_v,35);vol_dirty=1;}
 if(!music_is_playing()&&!music_pending&&!vol_dirty)return 0;
 if(now_ms<music_anim_next_ms)return 0;
 music_anim_phase=(music_anim_phase+1U)&255U;
 music_anim_next_ms=now_ms+100ULL;
 return 1;
}

/* Deterministic color palette hash from title for procedural album artwork. */
static unsigned music_hash(const char *s){
 unsigned h=2166136261U;
 for(;s&&*s;s++)h=(h^(unsigned char)*s)*16777619U;
 return h;
}

static void music_pill_btn(int x,int y,int w,int h,const char *label,int active,int accent){
 uint16_t fill=active?(accent==2?rgb(16,185,129):accent==3?rgb(139,92,246):rgb(14,165,233)):rgb(20,33,54);
 uint16_t border=active?rgb(186,230,253):rgb(148,163,184);
 bento_glass(x,y,w,h,h/2,fill,active?210U:165U,border,active?210U:72U);
 if(w>h)bento_hline(x+h/2,y+1,w-h,rgb(255,255,255),active?90U:28U);
 uint16_t fg=active?rgb(255,255,255):rgb(226,238,248);
 int cols=text_cols(label);
 int tx=x+(w-cols*10)/2;if(tx<x+8)tx=x+8;
 int ty=y+(h-16)/2;
 text_wrap_clip(tx,ty,label,1,fg,(w-16)/10,1,x+6,y+4,x+w-6,y+h-4);
}

static void music_draw_cover_art(int x,int y,int size,const char *seed,const char *badge,int playing,int tab){
 /* Soft elevation shadow under album art */
 bento_shadow_rr(x,y,size,size,22,6,60U);
 if(music_cover_ok&&music_cover_w>0&&music_cover_h>0){
#ifdef PD10_GPU_DL_H
  if(gpu_dl_active()){
   uint32_t cgen=(uint32_t)(music_cover_ino^((uint32_t)music_cover_mtime<<16)^((uint32_t)music_cover_w<<8)^(uint32_t)music_cover_h);
   if(!cgen)cgen=1U;
   gpu_dl_publish_image(GPU_IMG_MUSIC_COVER,music_cover_w,music_cover_h,music_cover_buf,cgen);
   gpu_dl_image_clip(GPU_IMG_MUSIC_COVER,x,y,size,size,22,0xffffffffU,x,y,x+size,y+size);
  }else
#endif
  for(int j=0;j<size;j++){
   int sy=j*music_cover_h/size;
   for(int i=0;i<size;i++){
    if(!bento_in_rr(i,j,size,size,22))continue;
    int sx=i*music_cover_w/size;
    pixels[(y+j)*W+(x+i)]=music_cover_buf[sy*music_cover_w+sx];
   }
  }
  bento_stroke_rr(x,y,size,size,22,rgb(255,255,255),70U);
  bento_hline(x+22,y+1,size-44,rgb(255,255,255),110U);
 }else{
  static const uint16_t pal_a[6]={0x0a7f,0x581f,0x05f2,0xfb40,0x03df,0xd812};
  static const uint16_t pal_b[6]={0x1088,0x08d4,0x0190,0x4012,0x2816,0x106a};
  unsigned h=music_hash(seed&&*seed?seed:"PD10 Music");
  uint16_t c1=tab==3?rgb(14,165,233):tab==1?rgb(16,185,129):tab==2?rgb(139,92,246):pal_a[h%6U];
  uint16_t c2=pal_b[(h>>4)%6U];
  bento_fill_rr_grad(x,y,size,size,22,c1,c2,245U);
  /* Vinyl disc / glowing concentric rings inside cover art */
  int cx=x+size/2,cy=y+size/2-6;
  int outer=size/3+6;
  bento_dot_clip(cx,cy,outer+6,rgb(255,255,255),26U,x,y,x+size,y+size);
  bento_dot_clip(cx,cy,outer,rgb(10,14,24),210U,x,y,x+size,y+size);
  bento_dot_clip(cx,cy,outer-12,rgb(30,41,59),140U,x,y,x+size,y+size);
  bento_dot_clip(cx,cy,outer-22,c1,220U,x,y,x+size,y+size);
  bento_dot_clip(cx,cy,10,rgb(12,18,30),255U,x,y,x+size,y+size);
  /* Animated specular arc dot orbiting the vinyl when playing */
  if(playing){
   static const int dx[16]={28,26,20,11,0,-11,-20,-26,-28,-26,-20,-11,0,11,20,26};
   static const int dy[16]={0,11,20,26,28,26,20,11,0,-11,-20,-26,-28,-26,-20,-11};
   unsigned idx=(music_anim_phase>>1)&15U;
   bento_dot_clip(cx+dx[idx],cy+dy[idx],5,rgb(255,255,255),210U,x,y,x+size,y+size);
   bento_dot_clip(cx-dx[idx],cy-dy[idx],3,rgb(186,230,253),150U,x,y,x+size,y+size);
  }
  bento_stroke_rr(x,y,size,size,22,rgb(255,255,255),80U);
  bento_hline(x+22,y+1,size-44,rgb(255,255,255),115U);
 }
 /* Bottom glass badge pill */
 if(badge&&*badge){
  bento_glass(x+14,y+size-36,size-28,24,12,rgb(9,14,26),195U,rgb(148,163,184),65U);
  int cols=text_cols(badge);
  int tx=x+(size-cols*10)/2;if(tx<x+18)tx=x+18;
  text_wrap_clip(tx,y+size-32,badge,1,rgb(226,238,248),14,1,x+18,y+size-35,x+size-18,y+size-14);
 }
}

static void music_draw_equalizer(int x,int y,int w,int h,int playing,int tab){
 static const unsigned wave[16]={22,42,68,88,76,96,64,38,54,82,92,60,34,74,86,48};
 int bars=14,gap=6;
 int bw=(w-(bars-1)*gap)/bars;if(bw<4)bw=4;
 uint16_t top=tab==1?rgb(52,211,153):tab==2?rgb(167,139,250):rgb(56,189,248);
 uint16_t bot=tab==1?rgb(16,185,129):tab==2?rgb(99,102,241):rgb(14,116,144);
 for(int i=0;i<bars;i++){
  int pct=playing?(int)wave[(music_anim_phase+(unsigned)i*3U)&15U]:10;
  int bh=h*pct/100;if(bh<4)bh=4;
  int bx=x+i*(bw+gap);
  int by=y+h-bh;
  bento_fill_rr_grad(bx,by,bw,bh,bw/2,top,bot,playing?235U:90U);
  if(playing&&by>y+3)bento_fill_rr(bx,by-4,bw,3,1,rgb(240,249,255),180U);
 }
}

static void music_draw_volume_bar(int x,int y,int w,int h,int vol,int tab){
 if(vol<0)vol=0;if(vol>100)vol=100;
 bento_glass(x,y,w,h,h/2,rgb(15,23,42),190U,rgb(148,163,184),60U);
 int fw=(w-4)*vol/100;if(fw<h-4&&vol>0)fw=h-4;
 uint16_t fill=tab==1?rgb(52,211,153):tab==2?rgb(167,139,250):rgb(56,189,248);
 if(fw>0)bento_fill_rr(x+2,y+2,fw,h-4,(h-4)/2,fill,235U);
 if(fw>=h/2)bento_dot(x+2+fw-(h-4)/2,y+h/2,h/2+2,rgb(248,250,252));
}

static const char *music_title(void){
 const char *s[]={"Muzyka","Spotify / Urządzenia","Spotify / Twoje playlisty","Spotify / Polubione utwory","Google Cast / Urządzenia","Spotify / Utwory playlisty","Spotify / Utwory albumu","Spotify / Albumy wykonawcy","Spotify / Wyniki: utwory","Spotify / Wyniki: albumy","Spotify / Wyniki: wykonawcy","Radio / Polecane stacje","Radio / Polska (M3U)","Radio / Świat TOP (M3U)"};
 return s[music_list_kind>=0&&music_list_kind<=13?music_list_kind:0];
}

static void music_list_render(void){
 uint16_t white=rgb(241,245,249),muted=rgb(148,163,184),mint=rgb(52,211,153),sky=rgb(56,189,248);
 bento_sub_bg();
 text_wrap_clip(32,22,music_title(),2,white,38,1,32,16,830,66);
 music_pill_btn(850,16,142,46,"WRÓĆ",0,0);
 const char *list_msg=music_loading?"Pobieranie listy...":
  ((music_list_kind>=1&&music_list_kind<=10&&music_list_kind!=4)&&spotify_status[0])?spotify_status:music_status;
 text_wrap_clip(32,82,list_msg,1,mint,94,1,32,78,992,110);
 if(!music_catalog.count){
  bento_glass_elevated(32,126,960,360,22,rgb(22,36,58),rgb(14,24,40),215U,rgb(148,163,184),70U,rgb(255,255,255),40U);
  text_wrap_clip(64,268,music_loading?"Czekam na odpowiedź urządzenia lub Radio Browser...":"Brak pozycji. Odśwież listę lub sprawdź Wi-Fi.",2,muted,42,2,64,250,960,360);
 }
 for(int i=0;i<5;i++){
  int index=music_list_page*5+i;if(index>=music_catalog.count)break;
  const struct music_row *r=&music_catalog.rows[index];int y=118+i*74;
  int receiver=!strcmp(r->type,"device")||!strcmp(r->type,"cast");
  int is_radio=!strcmp(r->type,"radio");
  int selected=(receiver&&(!strcmp(r->key,music_spotify_key)||!strcmp(r->key,music_cast_key)))||(r->flags&1);
  bento_glass(32,y,960,66,16,
              selected?rgb(16,76,72):rgb(20,34,54),selected?230U:195U,
              selected?mint:rgb(148,163,184),selected?170U:62U);
  /* Color avatar dot derived from row title */
  uint16_t dot_c=is_radio?sky:receiver?rgb(167,139,250):mint;
  bento_dot(62,y+33,14,dot_c);
  bento_dot(62,y+33,5,rgb(12,18,30));
  int right=(receiver||!strcmp(r->type,"track")||is_radio)?972:810;
  text_wrap_clip(90,y+8,r->title,2,r->flags&2?muted:white,(right-90)/20,1,90,y+4,right,y+40);
  text_wrap_clip(90,y+43,r->subtitle,1,muted,(right-90)/10,1,90,y+40,right,y+62);
  if(right==810)music_pill_btn(826,y+10,150,46,"GRAJ",1,2);
 }
 music_pill_btn(32,506,180,46,"POPRZEDNIA",0,0);
 music_pill_btn(224,506,180,46,"NASTĘPNA",0,0);
 char range[80];int start=music_catalog.offset+music_list_page*5,remaining=music_catalog.count-music_list_page*5;if(remaining>5)remaining=5;if(remaining<0)remaining=0;
 if(music_catalog.total>=0)snprintf(range,sizeof range,"%d–%d / %d",remaining?start+1:0,start+remaining,music_catalog.total);else snprintf(range,sizeof range,"%d–%d",remaining?start+1:0,start+remaining);
 text(424,521,range,1,muted);
 music_pill_btn(650,506,342,46,"ODŚWIEŻ LISTĘ",1,0);
 text(32,572,music_list_kind>=11?(music_output_cast?"Dotknij stacji, aby wysłać ją na Chromecast.":"Dotknij stacji, aby włączyć ją na głośniku PD10."):music_list_kind==1||music_list_kind==4?"Dotknij urządzenia, aby je wybrać.":"Dotknij, aby otworzyć listę lub odtworzyć utwór.",1,muted);
}

static const char *music_pl_keys[]={"ą","ć","ę","ł","ń","ó","ś","ź","ż"};
static void music_query_add(const char *s){size_t n=strlen(music_query),z=strlen(s);if(n+z<sizeof music_query)memcpy(music_query+n,s,z+1);}
static void music_search_render(void){
 uint16_t white=rgb(241,245,249),muted=rgb(148,163,184);
 bento_sub_bg();text(32,20,"Szukaj w Spotify",2,white);music_pill_btn(850,16,142,46,"WRÓĆ",0,0);
 bento_glass(32,88,960,62,18,rgb(20,38,56),215U,rgb(56,189,248),110U);
 text_wrap_clip(52,102,music_query[0]?music_query:"Wpisz tytuł, album lub wykonawcę",2,music_query[0]?white:muted,44,1,48,90,976,148);
 music_pill_btn(32,168,220,46,"UTWORY",music_search_type==0,0);
 music_pill_btn(264,168,220,46,"ALBUMY",music_search_type==1,0);
 music_pill_btn(496,168,220,46,"WYKONAWCY",music_search_type==2,0);
 music_pill_btn(728,168,264,46,"SZUKAJ",1,2);
 text_wrap_clip(32,236,music_status,1,muted,96,2,32,230,992,280);
 for(int row=0;row<4;row++){const char *keys=key_rows[music_keys<3?music_keys:0][row];int n=music_keys==3?9:(int)strlen(keys),start=(W-88*n)/2;
  if(music_keys==3&&row>0)continue;for(int i=0;i<n;i++){char s[2]={keys[i],0};wifi_button(start+i*88,300+row*46,82,41,music_keys==3?music_pl_keys[i]:s,0,2);}}
 music_pill_btn(32,494,132,46,"SHIFT",music_keys==1,0);
 music_pill_btn(176,494,128,46,"123 / #",music_keys==2,0);
 music_pill_btn(316,494,132,46,"PL",music_keys==3,0);
 music_pill_btn(460,494,250,46,"SPACJA",0,0);
 music_pill_btn(722,494,130,46,"USUŃ",0,0);
 music_pill_btn(864,494,128,46,"WYCZYŚĆ",0,0);
 text(32,570,"Wyszukiwanie korzysta z Twojego zapisanego konta Spotify.",1,muted);
}
static void music_search_touch(int x,int y){
 if(hit(x,y,850,16,142,46)){music_search_edit=0;return;}
 if(hit(x,y,32,168,220,46)){music_search_type=0;return;}
 if(hit(x,y,264,168,220,46)){music_search_type=1;return;}
 if(hit(x,y,496,168,220,46)){music_search_type=2;return;}
 if(hit(x,y,728,168,264,46)){music_search_submit();return;}
 if(y>=300&&y<484){int row=(y-300)/46;const char *keys=key_rows[music_keys<3?music_keys:0][row];int n=music_keys==3?9:(int)strlen(keys),start=(W-88*n)/2;
  if((music_keys!=3||row==0)&&x>=start&&x<start+n*88&&(x-start)%88<82&&(y-300)%46<41){int i=(x-start)/88;char s[2]={keys[i],0};music_query_add(music_keys==3?music_pl_keys[i]:s);if(music_keys==1)music_keys=0;}return;
 }
 if(hit(x,y,32,494,132,46))music_keys=music_keys==1?0:1;
 else if(hit(x,y,176,494,128,46))music_keys=music_keys==2?0:2;
 else if(hit(x,y,316,494,132,46))music_keys=music_keys==3?0:3;
 else if(hit(x,y,460,494,250,46))music_query_add(" ");
 else if(hit(x,y,722,494,130,46)){size_t n=strlen(music_query);if(n){do{n--;}while(n&&((unsigned char)music_query[n]&0xc0)==0x80);music_query[n]=0;}}
 else if(hit(x,y,864,494,128,46))music_query[0]=0;
}

static void music_cast_modal_render(void){
 uint16_t white=rgb(241,245,249),muted=rgb(148,163,184),mint=rgb(52,211,153),sky=rgb(56,189,248);
 music_load_cast_devs();
 bento_fill_rr(0,0,W,H,0,rgb(4,8,18),162U);
 bento_glass_elevated(112,72,800,456,22,rgb(20,34,56),rgb(12,20,36),244U,rgb(148,163,184),115U,rgb(255,255,255),50U);
 text(136,92,"Wybierz wyjście audio",2,white);
 music_pill_btn(630,88,140,40,"ODŚWIEŻ",0,0);
 music_pill_btn(782,88,110,40,"ZAMKNIJ",0,0);
 /* Local speaker option */
 int spk_sel=!music_output_cast;
 bento_glass(136,144,752,48,14,spk_sel?rgb(16,76,72):rgb(24,38,60),225U,spk_sel?mint:rgb(148,163,184),spk_sel?170U:64U);
 bento_dot(162,168,10,spk_sel?mint:muted);
 text(186,158,"GŁOŚNIK PD10 (odtwarzanie lokalne)",1,spk_sel?mint:white);
 /* Column headers: Room / Chromecast friendly name in first column, IP in second */
 text(152,202,"POMIESZCZENIE / CHROMECAST",1,muted);
 text(640,202,"ADRES IP",1,muted);
 if(music_loading&&music_cast_dev_count==0){
  text(152,250,"Szukam urządzeń Google Cast w sieci Wi-Fi...",1,sky);
 }else if(music_cast_dev_count==0){
  text(152,250,"Brak urządzeń Google Cast. Kliknij ODŚWIEŻ.",1,muted);
 }else{
  for(int i=0;i<4;i++){
   int idx=music_cast_page*4+i;if(idx>=music_cast_dev_count)break;
   const struct music_cast_dev *d=&music_cast_devs[idx];
   int ry=224+i*54;
   int sel=music_output_cast&&!strcmp(d->ip,music_cast_key);
   bento_glass(136,ry,752,48,14,sel?rgb(16,76,72):rgb(22,36,56),215U,sel?mint:rgb(148,163,184),sel?170U:60U);
   text_wrap_clip(152,ry+14,d->name,1,sel?mint:white,42,1,148,ry+6,625,ry+42);
   text_wrap_clip(640,ry+14,d->ip,1,muted,20,1,636,ry+6,876,ry+42);
  }
 }
 if(music_cast_dev_count>4){
  music_pill_btn(136,464,150,42,"POPRZEDNIA",0,0);
  music_pill_btn(300,464,150,42,"NASTĘPNA",0,0);
 }
 text_wrap_clip(470,476,music_status[0]?music_status:"Kliknij urządzenie, aby połączyć.",1,muted,42,1,466,466,896,512);
}
static void music_cast_modal_touch(int x,int y){
 if(hit(x,y,782,88,110,40)||x<112||x>=912||y<72||y>=528){music_cast_modal=0;music_loading=0;return;}
 if(hit(x,y,630,88,140,40)){music_cast_page=0;music_send("cast_devices","-",1);return;}
 if(hit(x,y,136,144,752,48)){music_output_cast=0;music_cast_modal=0;music_loading=0;music_vol_anim=music_local_volume;music_hint("Wyjście: głośnik PD10");return;}
 music_load_cast_devs();
 if(music_cast_dev_count>4&&hit(x,y,136,464,150,42)){if(music_cast_page>0)music_cast_page--;return;}
 if(music_cast_dev_count>4&&hit(x,y,300,464,150,42)){if((music_cast_page+1)*4<music_cast_dev_count)music_cast_page++;return;}
 for(int i=0;i<4;i++){
  int idx=music_cast_page*4+i;if(idx>=music_cast_dev_count)break;
  if(hit(x,y,136,224+i*54,752,48)){
   const struct music_cast_dev *d=&music_cast_devs[idx];
   snprintf(music_cast_device,sizeof music_cast_device,"%s",d->name[0]?d->name:d->ip);
   snprintf(music_cast_key,sizeof music_cast_key,"%s",d->ip);
   music_output_cast=1;music_cast_modal=0;music_loading=0;
   music_vol_anim=music_cast_volume*100/70;
   if(!strcmp(music_catalog.kind,"cast")&&music_catalog.generation[0]&&idx<music_catalog.count&&!strcmp(music_catalog.rows[idx].key,d->ip)){
    char arg[64];snprintf(arg,sizeof arg,"%s:%d",music_catalog.generation,idx);
    music_send("music_select",arg,0);
   }else{
    music_send("cast_select",d->ip,0);
   }
   return;
  }
 }
}

static void music_render(void){
 if(music_search_edit){music_search_render();return;}
 if(music_list_kind){music_list_render();return;}
 uint16_t white=rgb(241,245,249),muted=rgb(148,163,184),mint=rgb(52,211,153),sky=rgb(56,189,248),violet=rgb(167,139,250);
 int playing=music_is_playing();
 bento_sub_bg();

 /* Header bar: title + ONE shared audio output switcher (GŁOŚNIK / CAST) + Back */
 text(32,20,"Muzyka",2,white);
 char cast_pill[64];
 if(music_tab==1){
  if(music_spotify_device[0])snprintf(cast_pill,sizeof cast_pill,"SPOTIFY: %.14s",music_spotify_device);
  else snprintf(cast_pill,sizeof cast_pill,"WYBIERZ SPOTIFY");
  music_pill_btn(580,16,256,46,cast_pill,music_spotify_device[0]!=0,2);
 }else{
  if(music_output_cast&&music_cast_device[0])snprintf(cast_pill,sizeof cast_pill,"CAST: %.16s",music_cast_device);
  else if(music_output_cast)snprintf(cast_pill,sizeof cast_pill,"WYBIERZ CAST");
  else snprintf(cast_pill,sizeof cast_pill,"WYJŚCIE: GŁOŚNIK");
  music_pill_btn(580,16,256,46,cast_pill,music_output_cast,3);
 }
 music_pill_btn(850,16,142,46,"WRÓĆ",0,0);

 /* Segmented glass tab bar: 3 clean source tabs (MP3 | RADIO | SPOTIFY) */
 bento_glass(32,84,960,50,25,rgb(15,23,42),185U,rgb(148,163,184),60U);
 music_pill_btn(38,89,312,40,"MP3",music_tab==0,0);
 music_pill_btn(356,89,312,40,"RADIO",music_tab==3,0);
 music_pill_btn(674,89,312,40,"SPOTIFY",music_tab==1,2);

 /* Hero Now-Playing Bento Glass Card */
 bento_glass_elevated(32,148,960,374,24,rgb(24,38,60),rgb(14,22,38),220U,rgb(148,163,184),78U,rgb(255,255,255),48U);

 const char *cover_seed=music_tab==3?(music_radio_title[0]?music_radio_title:"Radio Internetowe"):
                        music_tab==1?(music_playback[0]?music_playback:"Spotify Connect"):
                        music_tab==2?(music_cast_device[0]?music_cast_device:"Google Cast"):
                        audio_label;
 const char *cover_badge=music_tab==3?(playing?"LIVE RADIO":"RADIO M3U"):
                         music_tab==1?"SPOTIFY":
                         music_tab==2?"CHROMECAST":"SD MP3";
 music_draw_cover_art(62,182,200,cover_seed,cover_badge,playing,music_tab);

 /* Live visualizer under cover art */
 music_draw_equalizer(62,402,200,48,playing,music_tab);
 char vis_cap[64];
 snprintf(vis_cap,sizeof vis_cap,"%s",playing?"● ODTWARZANIE LIVE":"Gotowe do odtwarzania");
 text_wrap_clip(62,462,vis_cap,1,playing?mint:muted,20,1,62,458,262,482);

 /* Right hero content column (x=294..962) */
 if(music_tab==0){
  /* Local MP3 */
  text(294,174,music_output_cast?"LOKALNE MP3 • WYJŚCIE: CHROMECAST":"LOKALNE MP3 • GŁOŚNIK PD10",1,music_output_cast?violet:sky);
  text_wrap_clip(294,200,audio_label[0]?audio_label:"Brak aktywnego utworu MP3",2,white,32,2,294,196,962,272);
  text_wrap_clip(294,278,music_output_cast&&music_cast_status[0]?music_cast_status:audio_test_status,1,muted,64,1,294,274,962,302);
  music_pill_btn(294,312,326,52,music_output_cast?"GRAJ NA CAST":"GRAJ / STOP",1,music_output_cast?3:0);
  music_pill_btn(636,312,326,52,"NASTĘPNE",0,0);
  /* Active output volume bar (PD10 speaker vs Cast) */
  int mv=music_output_cast?(music_cast_volume*100/70):music_local_volume;
  int dv=music_vol_anim>=0?music_vol_anim:mv;
  music_pill_btn(294,378,60,40,"-",0,0);
  music_draw_volume_bar(364,388,244,20,dv,music_output_cast?2:0);
  music_pill_btn(618,378,60,40,"+",0,0);
  char vbuf[48];
  if(music_output_cast)snprintf(vbuf,sizeof vbuf,"Cast: %d%%",music_cast_volume);
  else snprintf(vbuf,sizeof vbuf,"Głośnik: %d%%",music_local_volume);
  text(694,391,vbuf,1,music_output_cast?violet:mint);
  music_pill_btn(294,432,326,44,"TESTY DŹWIĘKU",0,0);
  music_pill_btn(636,432,326,44,"WYBIERZ CAST",0,3);
 }else if(music_tab==3){
  /* Internet Radio + M3U playlists */
  char rhdr[96];
  if(music_output_cast)snprintf(rhdr,sizeof rhdr,"RADIO • CAST: %.32s",music_cast_device[0]?music_cast_device:music_cast_key[0]?music_cast_key:"wybierz odbiornik");
  else snprintf(rhdr,sizeof rhdr,"RADIO INTERNETOWE • GŁOŚNIK PD10");
  text_wrap_clip(294,174,rhdr,1,music_output_cast?violet:sky,64,1,294,170,962,196);
  text_wrap_clip(294,202,music_radio_title[0]?music_radio_title:"Wybierz stację radiową",2,white,32,1,294,198,962,240);
  const char *rsub=music_output_cast?(music_cast_status[0]?music_cast_status:(music_radio_group[0]?music_radio_group:"Polska, światowe M3U"))
                                    :(music_radio_local_status[0]?music_radio_local_status:(music_radio_group[0]?music_radio_group:"Polska, światowe M3U"));
  text_wrap_clip(294,246,rsub,1,mint,62,1,294,242,962,268);
  music_pill_btn(294,286,212,50,"STACJE PL",1,0);
  music_pill_btn(522,286,212,50,"M3U POLSKA",0,2);
  music_pill_btn(750,286,212,50,"M3U ŚWIAT",0,3);
  music_pill_btn(294,356,326,52,music_output_cast?"GRAJ NA CAST":"GRAJ NA GŁOŚNIKU",1,music_output_cast?3:2);
  music_pill_btn(636,356,326,52,"STOP",0,0);
  /* Dynamic volume bar matching current output: Głośnik PD10 (0-100%) vs Cast (0-70%) */
  int rpct=music_output_cast?(music_cast_volume*100/70):music_local_volume;
  int dv=music_vol_anim>=0?music_vol_anim:rpct;
  music_pill_btn(294,428,64,44,"-",0,0);
  music_draw_volume_bar(370,439,240,22,dv,music_output_cast?2:0);
  music_pill_btn(622,428,64,44,"+",0,0);
  char vbuf[48];
  if(music_output_cast)snprintf(vbuf,sizeof vbuf,"Cast: %d%%",music_cast_volume);
  else snprintf(vbuf,sizeof vbuf,"Głośnik: %d%%",music_local_volume);
  text(704,442,vbuf,1,music_output_cast?violet:mint);
 }else if(music_tab==1){
  /* Spotify Connect */
  char receiver[300];snprintf(receiver,sizeof receiver,"SPOTIFY CONNECT • %.255s",music_spotify_device[0]?music_spotify_device:music_spotify_key[0]?music_spotify_key:"wybierz urządzenie");
  text_wrap_clip(294,174,receiver,1,mint,66,1,294,170,962,196);
  music_pill_btn(294,206,156,44,"URZĄDZENIA",0,2);
  music_pill_btn(462,206,156,44,"PLAYLISTY",0,0);
  music_pill_btn(630,206,156,44,"POLUBIONE",0,0);
  music_pill_btn(798,206,164,44,"SZUKAJ",0,0);
  const char *sp_body=music_playback[0]?music_playback:(spotify_status[0]?spotify_status:"Wybierz urządzenie Spotify Connect oraz playlistę lub wyszukiwarkę.");
  text_wrap_clip(294,264,sp_body,1,music_playback[0]?white:rgb(253,224,71),66,3,294,260,962,332);
  music_pill_btn(294,344,156,52,"GRAJ",1,2);
  music_pill_btn(462,344,156,52,"PAUZA",0,0);
  music_pill_btn(630,344,156,52,"POPRZ.",0,0);
  music_pill_btn(798,344,164,52,"NAST.",0,0);
  int sv=music_vol_anim>=0?music_vol_anim:(music_volume>=0?music_volume:0);
  music_pill_btn(294,424,64,44,"-",0,0);
  music_draw_volume_bar(370,435,240,22,sv,1);
  music_pill_btn(622,424,64,44,"+",0,0);
  char vbuf[48];if(music_volume>=0)snprintf(vbuf,sizeof vbuf,"Spot: %d%%",music_volume);else snprintf(vbuf,sizeof vbuf,"Spot: --");
  text(700,438,vbuf,1,mint);
  music_pill_btn(798,424,164,44,"ODŚWIEŻ",0,0);
 }else{
  /* Google Cast / Chromecast */
  char receiver[300];snprintf(receiver,sizeof receiver,"GOOGLE CAST • %.255s",music_cast_device[0]?music_cast_device:music_cast_key[0]?music_cast_key:"wybierz odbiornik");
  text_wrap_clip(294,174,receiver,1,violet,66,1,294,170,962,196);
  music_pill_btn(294,208,212,48,"ODBIORNIKI",1,3);
  music_pill_btn(522,208,212,48,"WYŚLIJ MP3",0,0);
  music_pill_btn(750,208,212,48,"WYŚLIJ RADIO",0,2);
  text_wrap_clip(294,274,music_cast_status[0]?music_cast_status:"Wybierz Chromecast w tej samej sieci Wi-Fi.",1,white,64,3,294,270,962,332);
  music_pill_btn(294,348,212,52,"WZNÓW",1,3);
  music_pill_btn(522,348,212,52,"PAUZA",0,0);
  music_pill_btn(750,348,212,52,"STOP",0,0);
  int cv=music_vol_anim>=0?music_vol_anim:(music_cast_volume*100/70);
  music_pill_btn(294,424,64,44,"-",0,0);
  music_draw_volume_bar(370,435,280,22,cv,2);
  music_pill_btn(662,424,64,44,"+",0,0);
  char vbuf[48];snprintf(vbuf,sizeof vbuf,"Cast: %d%%",music_cast_volume);
  text(746,438,vbuf,1,muted);
 }

 /* Footer status bar — show specific service detail (never hide spotify-status.txt!) */
 const char *foot=music_pending?"Trwa polecenie...":
  music_tab==1?(spotify_status[0]?spotify_status:music_status):
  music_tab==3?(music_output_cast?(music_cast_status[0]?music_cast_status:music_status):(music_radio_local_status[0]?music_radio_local_status:music_status)):
  music_tab==2?(music_cast_status[0]?music_cast_status:music_status):
  (music_local_hint[0]?music_local_hint:music_status);
 text_wrap_clip(32,536,foot,1,white,96,1,32,532,992,558);
 text_wrap_clip(32,568,music_tab==1?"Spotify Connect steruje głośnikiem zewnętrznym (wybierz aktywne urządzenie w URZĄDZENIA).":music_tab==2?"MP3 i radio streamowane z metadanymi na Google Cast.":music_tab==3?(music_output_cast?"Tryb CAST: suwak reguluje głośność Chromecasta (0–70%).":"Tryb GŁOŚNIK: suwak reguluje głośność tabletu PD10 na żywo (0–100%)."):"Dotknij WYJŚCIE u góry, aby przełączyć Głośnik PD10 <-> Chromecast.",1,muted,96,1,32,564,992,592);
 if(music_cast_modal)music_cast_modal_render();
}

static void music_touch(int x,int y){
 if(music_cast_modal){music_cast_modal_touch(x,y);return;}
 if(music_search_edit){music_search_touch(x,y);return;}
 if(hit(x,y,850,16,142,46)){
  if(music_list_kind){
   music_tab=(music_list_kind>=11)?3:(music_list_kind==4?2:1);
   music_list_kind=0;music_loading=music_list_failed=0;music_expected_catalog[0]=0;
  }else music_screen=0;
  return;
 }
 /* Header ONE shared audio output switcher: Spotify devices on Spotify tab, else Cast/Speaker modal */
 if(!music_list_kind&&hit(x,y,580,16,256,46)){
  if(music_tab==1){music_browse(1);return;}
  music_cast_modal=1;music_cast_page=0;
  music_load_cast_devs();
  if(!music_pending&&music_cast_dev_count==0)music_send("cast_devices","-",1);
  return;
 }
 if(music_list_kind){
  if(hit(x,y,32,506,180,46))music_page_change(-1);
  else if(hit(x,y,224,506,180,46))music_page_change(1);
  else if(hit(x,y,650,506,342,46))music_refresh_list();
  else if(x>=32&&x<992&&y>=118&&y<488&&(y-118)%74<66){
   int row=(y-118)/74;
   music_row_command(music_list_page*5+row,hit(x,y,826,118+row*74+10,150,46));
  }
  return;
 }
 /* Segmented tab bar: 3 clean source tabs (MP3 | RADIO | SPOTIFY) */
 if(hit(x,y,38,89,312,40)){music_tab=0;music_vol_anim=-1;return;}
 if(hit(x,y,356,89,312,40)){music_tab=3;music_vol_anim=-1;refresh_music();return;}
 if(hit(x,y,674,89,312,40)){music_tab=1;music_vol_anim=-1;music_next_poll=music_now()+20;refresh_music();return;}

 if(music_tab==0){
  if(hit(x,y,294,312,326,52)){
   if(music_output_cast)music_command("cast_mp3");
   else music_local_command("audio-toggle");
  }
  else if(hit(x,y,636,312,326,52))music_local_command("audio-next");
  else if(hit(x,y,294,378,60,40)||hit(x,y,618,378,60,40)||hit(x,y,364,378,244,40)){
   char arg[8];
   if(music_output_cast){
    int next=hit(x,y,364,378,244,40)?((x-364)*70/244):(music_cast_volume+(x<400?-5:5));
    if(next<0)next=0;if(next>70)next=70;
    snprintf(arg,sizeof arg,"%d",next);
    if(music_send("cast_volume",arg,0)){music_cast_volume=next;music_vol_anim=next*100/70;}
   }else{
    int next=hit(x,y,364,378,244,40)?((x-364)*100/244):(music_local_volume+(x<400?-5:5));
    if(next<0)next=0;if(next>100)next=100;
    snprintf(arg,sizeof arg,"%d",next);
    if(music_send("local_volume",arg,0)){music_local_volume=next;music_vol_anim=next;}
   }
  }
  else if(hit(x,y,294,432,326,44)){music_screen=0;audio_settings_screen=1;}
  else if(hit(x,y,636,432,326,44)){music_cast_modal=1;music_cast_page=0;music_load_cast_devs();if(!music_pending&&music_cast_dev_count==0)music_send("cast_devices","-",1);}
  return;
 }
 if(music_tab==3){
  if(hit(x,y,294,286,212,50))music_browse(11);
  else if(hit(x,y,522,286,212,50))music_browse(12);
  else if(hit(x,y,750,286,212,50))music_browse(13);
  else if(hit(x,y,294,356,326,52)){
   if(music_output_cast)music_command("cast_radio");
   else music_command("radio_play_local");
  }
  else if(hit(x,y,636,356,326,52)){
   if(music_output_cast)music_command("cast_stop");
   else music_command("radio_stop_local");
  }
  else if(hit(x,y,294,428,64,44)||hit(x,y,622,428,64,44)||hit(x,y,370,428,240,44)){
   char arg[8];
   if(music_output_cast){
    int next=hit(x,y,370,428,240,44)?((x-370)*70/240):(music_cast_volume+(x<400?-5:5));
    if(next<0)next=0;if(next>70)next=70;
    snprintf(arg,sizeof arg,"%d",next);
    if(music_send("cast_volume",arg,0)){music_cast_volume=next;music_vol_anim=next*100/70;}
   }else{
    int next=hit(x,y,370,428,240,44)?((x-370)*100/240):(music_local_volume+(x<400?-5:5));
    if(next<0)next=0;if(next>100)next=100;
    snprintf(arg,sizeof arg,"%d",next);
    if(music_send("local_volume",arg,0)){music_local_volume=next;music_vol_anim=next;}
   }
  }
  return;
 }
 if(music_tab==1){
  if(hit(x,y,294,206,156,44))music_browse(1);
  else if(hit(x,y,462,206,156,44))music_browse(2);
  else if(hit(x,y,630,206,156,44))music_browse(3);
  else if(hit(x,y,798,206,164,44)){music_search_edit=1;music_keys=0;}
  else if(hit(x,y,294,344,156,52))music_command("spotify_play");
  else if(hit(x,y,462,344,156,52))music_command("spotify_pause");
  else if(hit(x,y,630,344,156,52))music_command("spotify_previous");
  else if(hit(x,y,798,344,164,52))music_command("spotify_next");
  else if(hit(x,y,798,424,164,44))music_command("spotify_state");
  else if(hit(x,y,294,424,64,44)||hit(x,y,622,424,64,44)||hit(x,y,370,424,240,44)){
   if(music_volume<0){music_hint("Odśwież odtwarzanie, aby odczytać głośność");return;}
   int next=hit(x,y,370,424,240,44)?((x-370)*100/240):(music_volume+(x<400?-5:5));
   if(next<0)next=0;if(next>100)next=100;
   char arg[8];snprintf(arg,sizeof arg,"%d",next);music_send("spotify_volume",arg,0);
  }
  return;
 }
 /* music_tab==2 (Google Cast) */
 if(hit(x,y,294,208,212,48))music_browse(4);
 else if(hit(x,y,522,208,212,48))music_command("cast_mp3");
 else if(hit(x,y,750,208,212,48))music_command("cast_radio");
 else if(hit(x,y,294,348,212,52))music_command("cast_play");
 else if(hit(x,y,522,348,212,52))music_command("cast_pause");
 else if(hit(x,y,750,348,212,52))music_command("cast_stop");
 else if(hit(x,y,294,424,64,44)||hit(x,y,662,424,64,44)){
  int next=music_cast_volume+(x<400?-5:5);if(next<0)next=0;if(next>70)next=70;
  char arg[8];snprintf(arg,sizeof arg,"%d",next);
  if(music_send("cast_volume",arg,0))music_cast_volume=next;
 }
}
#endif
