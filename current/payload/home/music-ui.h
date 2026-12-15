/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef NANO_MUSIC_UI_H
#define NANO_MUSIC_UI_H
#include <stdarg.h>
/* HOME renders bounded service snapshots and publishes private requests.
 * Credentials, discovery, network I/O and PCM remain in their owning workers. */
#define MUSIC_ROWS 30
#define MUSIC_CATALOG_CAP 32769
struct music_row {char type[12],key[256],title[256],subtitle[256];int flags;};
struct music_catalog {
 char generation[33],kind[24],context[256];int offset,next,total,count;
 struct music_row rows[MUSIC_ROWS];
};
static struct music_catalog music_catalog;
static int music_screen,music_tab,music_list_kind,music_list_page,music_pending,music_loading,music_search_edit;
static int music_keys,music_search_type,music_volume=-1,music_cast_volume=20;
static unsigned music_serial;
static int music_status_local,music_list_failed;
static char music_list_retry_action[32],music_list_retry_arg[301];
static time_t music_next_poll,music_deadline;
static const char *music_run_dir="/run/pd10";
static char music_status[192]="Wybierz źródło muzyki",spotify_status[192]="",music_cast_status[192];
static char music_playback[2049],music_local_hint[160],music_query[129];
static char music_request_id[33],music_expected_catalog[33];
static char music_spotify_device[256],music_cast_device[256];
static char music_spotify_key[256],music_cast_key[256];
static const char *music_kinds[]={"","devices","playlists","saved","cast","playlist_tracks","album_tracks","artist_albums","search_track","search_album","search_artist"};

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
 /* music_read and the fallback both produce a bounded, terminated string.
  * Keep the explicit bound visible to ARM GCC at -Os, then copy exact bytes. */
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
 /* Reject malformed UTF-8 rather than turning a corrupted catalog into
  * clickable labels that no longer identify the service's item. */
 const unsigned char *p=(const unsigned char*)out;
 while(*p){if(*p<128){p++;continue;}unsigned c=*p++,value,min;int count;
  if((c&0xe0)==0xc0){count=1;value=c&31;min=128;}else if((c&0xf0)==0xe0){count=2;value=c&15;min=2048;}else if((c&0xf8)==0xf0){count=3;value=c&7;min=65536;}else return 0;
  while(count--){if((*p&0xc0)!=0x80)return 0;value=(value<<6)|(*p++&63);}if(value<min||value>0x10ffff||(value>=0xd800&&value<=0xdfff)||(value>=0x80&&value<0xa0))return 0;
 }return 1;
}
static void music_hex(const char *s,char *out){const char *h="0123456789abcdef";while(*s){unsigned c=(unsigned char)*s++;*out++=h[c>>4];*out++=h[c&15];}*out=0;}
static int music_kind(const char *s){for(size_t i=1;i<sizeof music_kinds/sizeof *music_kinds;i++)if(!strcmp(s,music_kinds[i]))return (int)i;return 0;}
static int music_type(const char *s){const char *a[]={"device","cast","playlist","track","album","artist"};for(size_t i=0;i<sizeof a/sizeof *a;i++)if(!strcmp(s,a[i]))return 1;return 0;}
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
 music_catalog=next;music_list_kind=music_kind(next.kind);music_list_page=0;music_loading=music_list_failed=0;return 1;
}
static int music_selection(void){
 char body[1600],sp[256]="",cast[256]="",spkey[256]="",castkey[256]="";int volume=-1,cast_volume=20;
 if(music_read("music-selection.txt",body,sizeof body,NULL)){
  char *save,*p=strtok_r(body,"\n",&save),*t[3];int valid=p&&!strcmp(p,"PD10MUSIC 2"),seen=0;
  while(valid&&(p=strtok_r(NULL,"\n",&save))){int n=music_parts(p,t,3);
   if(n==3&&!strcmp(t[0],"SPOTIFY")&&!(seen&1)&&strlen(t[1])<sizeof spkey){valid=music_unhex(t[2],sp,sizeof sp);snprintf(spkey,sizeof spkey,"%s",strcmp(t[1],"-")?t[1]:"");seen|=1;}
   else if(n==3&&!strcmp(t[0],"CAST")&&!(seen&2)&&strlen(t[1])<sizeof castkey){valid=music_unhex(t[2],cast,sizeof cast);snprintf(castkey,sizeof castkey,"%s",strcmp(t[1],"-")?t[1]:"");seen|=2;}
   else if(n==2&&!strcmp(t[0],"VOLUME")&&!(seen&4)){valid=music_num(t[1],-1,100,&volume);seen|=4;}
   else if(n==2&&!strcmp(t[0],"CASTVOLUME")&&!(seen&8)){valid=music_num(t[1],0,70,&cast_volume);seen|=8;}
   else valid=0;
  }if(!valid||(seen&7)!=7){sp[0]=cast[0]=spkey[0]=castkey[0]=0;volume=-1;}
 }
 int changed=strcmp(sp,music_spotify_device)||strcmp(cast,music_cast_device)||strcmp(spkey,music_spotify_key)||strcmp(castkey,music_cast_key)||volume!=music_volume||cast_volume!=music_cast_volume;
 snprintf(music_spotify_device,sizeof music_spotify_device,"%s",sp);snprintf(music_cast_device,sizeof music_cast_device,"%s",cast);
 snprintf(music_spotify_key,sizeof music_spotify_key,"%s",spkey);snprintf(music_cast_key,sizeof music_cast_key,"%s",castkey);music_volume=volume;music_cast_volume=cast_volume;return changed;
}
static int music_allowed(const char *action){
 const char *a[]={"spotify_play","spotify_pause","spotify_next","spotify_previous","spotify_state","spotify_devices","spotify_playlists","spotify_saved","spotify_search","spotify_volume","cast_devices","cast_mp3","cast_radio","cast_play","cast_pause","cast_stop","cast_volume","music_open","music_select","music_play","music_page"};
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
 /* HOME is the only publisher. Never remove a claimed worker request or a
  * newer request created by another HOME instance after a restart. */
 unlink(target);
}
static int refresh_music(void){
 if(!music_screen)return 0;int changed=0;char body[192];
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
 changed|=music_set(music_cast_status,sizeof music_cast_status,"cast-status.txt","");changed|=music_selection();
 if(music_tab==1&&!music_list_kind&&!music_search_edit&&!music_pending&&music_spotify_key[0]&&now&&now>=music_next_poll){if(music_command("spotify_state"))changed=1;else music_next_poll=now+20;}
 return changed;
}
static int music_local_command(const char *name){char path[PATH_MAX];int ok=music_path(path,sizeof path,name)&&audio_request(path);snprintf(music_local_hint,sizeof music_local_hint,"%s",ok?"Polecenie wysłane do odtwarzacza":"Nie udało się wysłać polecenia");return ok;}
static void music_open(void){music_screen=1;music_tab=0;music_list_kind=music_search_edit=0;music_list_page=0;music_next_poll=music_now()+20;refresh_music();}
static int music_browse(int kind){
 const char *action=kind==1?"spotify_devices":kind==2?"spotify_playlists":kind==3?"spotify_saved":"cast_devices";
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
 else if(play||!strcmp(r->type,"track"))music_send("music_play",arg,0);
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
 if(music_list_kind>=1&&music_list_kind<=4){music_browse(music_list_kind);return;}
 if(music_list_kind>=8){music_search_submit();return;}
 if(music_catalog.generation[0]){char arg[64];snprintf(arg,sizeof arg,"%s:%d",music_catalog.generation,music_catalog.offset);music_send("music_page",arg,1);}
}
static const char *music_title(void){const char *s[]={"Muzyka","Spotify / Urządzenia","Spotify / Twoje playlisty","Spotify / Polubione utwory","Google Cast / Urządzenia","Spotify / Utwory playlisty","Spotify / Utwory albumu","Spotify / Albumy wykonawcy","Spotify / Wyniki: utwory","Spotify / Wyniki: albumy","Spotify / Wyniki: wykonawcy"};return s[music_list_kind>=0&&music_list_kind<=10?music_list_kind:0];}
static void music_list_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188);
 rect(0,0,W,H,rgb(13,25,38));text_wrap_clip(32,23,music_title(),2,white,39,1,32,18,830,66);wifi_button(850,18,142,48,"WRÓĆ",0,2);
 text_wrap_clip(32,80,music_loading?"Pobieranie listy...":music_status,1,mint,96,2,32,76,992,120);
 if(!music_catalog.count)text_wrap_clip(54,162,music_loading?"Czekam na odpowiedź urządzenia lub Spotify...":"Brak pozycji. Sprawdź status i odśwież listę.",2,muted,44,3,54,150,970,490);
 for(int i=0;i<5;i++){int index=music_list_page*5+i;if(index>=music_catalog.count)break;const struct music_row *r=&music_catalog.rows[index];int y=130+i*72;
  int receiver=!strcmp(r->type,"device")||!strcmp(r->type,"cast");int selected=(receiver&&(!strcmp(r->key,music_spotify_key)||!strcmp(r->key,music_cast_key)))||(r->flags&1);
  rect(32,y,960,66,selected?rgb(30,80,74):rgb(23,43,59));
  int right=receiver||!strcmp(r->type,"track")?970:810;
  text_wrap_clip(48,y+4,r->title,2,r->flags&2?muted:white,(right-48)/20,1,48,y+2,right,y+39);
  text_wrap_clip(48,y+43,r->subtitle,1,muted,(right-48)/10,1,48,y+40,right,y+64);
  if(right==810)wifi_button(826,y+8,150,50,"GRAJ",0,1);
 }
 wifi_button(32,510,180,48,"POPRZEDNIA",0,1);wifi_button(224,510,180,48,"NASTĘPNA",0,1);
 char range[80];int start=music_catalog.offset+music_list_page*5,remaining=music_catalog.count-music_list_page*5;if(remaining>5)remaining=5;if(remaining<0)remaining=0;
 if(music_catalog.total>=0)snprintf(range,sizeof range,"%d–%d / %d",remaining?start+1:0,start+remaining,music_catalog.total);else snprintf(range,sizeof range,"%d–%d",remaining?start+1:0,start+remaining);
 text(424,525,range,1,muted);wifi_button(650,510,342,48,"ODŚWIEŻ LISTĘ",0,1);
 text(32,576,music_list_kind==1||music_list_kind==4?"Dotknij urządzenia, aby je wybrać.":"Dotknij, aby otworzyć listę lub odtworzyć utwór.",1,muted);
}
static const char *music_pl_keys[]={"ą","ć","ę","ł","ń","ó","ś","ź","ż"};
static void music_query_add(const char *s){size_t n=strlen(music_query),z=strlen(s);if(n+z<sizeof music_query)memcpy(music_query+n,s,z+1);}
static void music_search_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198);
 rect(0,0,W,H,rgb(13,25,38));text(32,20,"Szukaj w Spotify",2,white);wifi_button(850,18,142,48,"WRÓĆ",0,2);
 rect(32,88,960,64,rgb(29,60,67));text_wrap_clip(48,103,music_query[0]?music_query:"Wpisz tytuł, album lub wykonawcę",2,music_query[0]?white:muted,45,1,48,90,978,150);
 wifi_button(32,170,220,48,"UTWORY",music_search_type==0,1);wifi_button(264,170,220,48,"ALBUMY",music_search_type==1,1);wifi_button(496,170,220,48,"WYKONAWCY",music_search_type==2,1);wifi_button(728,170,264,48,"SZUKAJ",1,2);
 text_wrap_clip(32,238,music_status,1,muted,96,2,32,232,992,282);
 for(int row=0;row<4;row++){const char *keys=key_rows[music_keys<3?music_keys:0][row];int n=music_keys==3?9:(int)strlen(keys),start=(W-88*n)/2;
  if(music_keys==3&&row>0)continue;for(int i=0;i<n;i++){char s[2]={keys[i],0};wifi_button(start+i*88,300+row*46,82,41,music_keys==3?music_pl_keys[i]:s,0,2);}}
 wifi_button(32,494,132,48,"SHIFT",music_keys==1,1);wifi_button(176,494,128,48,"123 / #",music_keys==2,1);wifi_button(316,494,132,48,"PL",music_keys==3,1);wifi_button(460,494,250,48,"SPACJA",0,1);wifi_button(722,494,130,48,"USUŃ",0,1);wifi_button(864,494,128,48,"WYCZYŚĆ",0,1);
 text(32,570,"Wyszukiwanie korzysta z Twojego zapisanego konta Spotify.",1,muted);
}
static void music_search_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){music_search_edit=0;return;}
 if(hit(x,y,32,170,220,48)){music_search_type=0;return;}if(hit(x,y,264,170,220,48)){music_search_type=1;return;}if(hit(x,y,496,170,220,48)){music_search_type=2;return;}if(hit(x,y,728,170,264,48)){music_search_submit();return;}
 if(y>=300&&y<484){int row=(y-300)/46;const char *keys=key_rows[music_keys<3?music_keys:0][row];int n=music_keys==3?9:(int)strlen(keys),start=(W-88*n)/2;
  if((music_keys!=3||row==0)&&x>=start&&x<start+n*88&&(x-start)%88<82&&(y-300)%46<41){int i=(x-start)/88;char s[2]={keys[i],0};music_query_add(music_keys==3?music_pl_keys[i]:s);if(music_keys==1)music_keys=0;}return;
 }
 if(hit(x,y,32,494,132,48))music_keys=music_keys==1?0:1;
 else if(hit(x,y,176,494,128,48))music_keys=music_keys==2?0:2;
 else if(hit(x,y,316,494,132,48))music_keys=music_keys==3?0:3;
 else if(hit(x,y,460,494,250,48))music_query_add(" ");
 else if(hit(x,y,722,494,130,48)){size_t n=strlen(music_query);if(n){do{n--;}while(n&&((unsigned char)music_query[n]&0xc0)==0x80);music_query[n]=0;}}
 else if(hit(x,y,864,494,128,48))music_query[0]=0;
}
static void music_render(void){
 if(music_search_edit){music_search_render();return;}if(music_list_kind){music_list_render();return;}
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188);
 rect(0,0,W,H,rgb(13,25,38));text(32,20,"Muzyka",2,white);wifi_button(850,18,142,48,"WRÓĆ",0,2);
 wifi_button(32,84,300,48,"LOKALNE MP3",music_tab==0,1);wifi_button(344,84,312,48,"SPOTIFY CONNECT",music_tab==1,1);wifi_button(668,84,324,48,"GOOGLE CAST",music_tab==2,1);
 panel(32,146,960,374,rgb(23,43,59),235);
 if(!music_tab){
  text(54,166,"MP3 z karty SD",2,mint);text_wrap_clip(54,218,audio_label,1,white,90,2,54,214,970,258);
  wifi_button(54,278,280,56,"GRAJ / STOP",0,1);wifi_button(350,278,280,56,"NASTĘPNE MP3",0,1);wifi_button(646,278,324,56,"TESTY DŹWIĘKU",0,1);
  text_wrap_clip(54,366,audio_test_status,1,white,90,3,54,360,970,424);text_wrap_clip(54,454,music_local_hint,1,muted,90,2,54,448,970,508);
 }else if(music_tab==1){
  char receiver[300];snprintf(receiver,sizeof receiver,"Odbiornik: %s",music_spotify_device[0]?music_spotify_device:music_spotify_key[0]?music_spotify_key:"wybierz urządzenie");text_wrap_clip(54,164,receiver,1,mint,90,1,54,158,970,185);
  wifi_button(54,196,214,48,"URZĄDZENIA",0,1);wifi_button(282,196,214,48,"PLAYLISTY",0,1);wifi_button(510,196,214,48,"POLUBIONE",0,1);wifi_button(738,196,232,48,"SZUKAJ",0,1);
  text_wrap_clip(54,262,music_playback[0]?music_playback:"Wybierz urządzenie oraz muzykę z playlisty lub wyszukiwarki.",1,white,90,5,54,256,970,350);
  wifi_button(54,364,214,52,"GRAJ / WZNÓW",0,1);wifi_button(282,364,214,52,"PAUZA",0,1);wifi_button(510,364,214,52,"POPRZEDNI",0,1);wifi_button(738,364,232,52,"NASTĘPNY",0,1);
  wifi_button(54,438,150,48,"CISZEJ",0,1);wifi_button(218,438,150,48,"GŁOŚNIEJ",0,1);char volume[64];if(music_volume>=0)snprintf(volume,sizeof volume,"Głośność: %d%%",music_volume);else snprintf(volume,sizeof volume,"Głośność: brak danych");text(394,453,volume,1,muted);wifi_button(738,438,232,48,"ODŚWIEŻ",0,1);
 }else{
  char receiver[300];snprintf(receiver,sizeof receiver,"Odbiornik: %s",music_cast_device[0]?music_cast_device:music_cast_key[0]?music_cast_key:"wybierz urządzenie");text_wrap_clip(54,164,receiver,1,mint,90,1,54,158,970,187);
  wifi_button(54,200,280,48,"URZĄDZENIA",0,1);wifi_button(350,200,280,48,"WYŚLIJ MP3",0,1);wifi_button(646,200,324,48,"RADIO",0,1);
  text_wrap_clip(54,274,music_cast_status[0]?music_cast_status:"Wybierz odbiornik Google Cast w tej samej sieci Wi-Fi.",1,white,90,3,54,268,970,330);
  wifi_button(54,346,280,52,"WZNÓW",0,1);wifi_button(350,346,280,52,"PAUZA",0,1);wifi_button(646,346,324,52,"STOP",0,1);
  wifi_button(54,424,150,48,"CISZEJ",0,1);wifi_button(218,424,150,48,"GŁOŚNIEJ",0,1);text(394,440,"Spotify: wybierz kartę Spotify Connect.",1,muted);
 }
 text_wrap_clip(32,534,music_pending?"Trwa polecenie...":music_tab?music_status:music_local_hint,1,white,96,1,32,530,992,558);
 text_wrap_clip(32,572,music_tab==1?spotify_status:music_tab==2?"MP3 pochodzi z pamięci podręcznej; karta SD zachowuje jednego właściciela.":"Testy dźwięku: ton sprzętowy i PCM osobno dla kanałów.",1,muted,96,1,32,566,992,596);
}
static void music_touch(int x,int y){
 if(music_search_edit){music_search_touch(x,y);return;}
 if(hit(x,y,850,18,142,48)){if(music_list_kind){music_tab=music_list_kind==4?2:1;music_list_kind=0;music_loading=music_list_failed=0;music_expected_catalog[0]=0;}else music_screen=0;return;}
 if(music_list_kind){
  if(hit(x,y,32,510,180,48))music_page_change(-1);else if(hit(x,y,224,510,180,48))music_page_change(1);else if(hit(x,y,650,510,342,48))music_refresh_list();
  else if(x>=32&&x<992&&y>=130&&y<490&&(y-130)%72<66){int row=(y-130)/72;music_row_command(music_list_page*5+row,hit(x,y,826,130+row*72+8,150,50));}return;
 }
 if(hit(x,y,32,84,300,48)){music_tab=0;return;}if(hit(x,y,344,84,312,48)){music_tab=1;music_next_poll=music_now()+20;refresh_music();return;}if(hit(x,y,668,84,324,48)){music_tab=2;refresh_music();return;}
 if(!music_tab){if(hit(x,y,54,278,280,56))music_local_command("audio-toggle");else if(hit(x,y,350,278,280,56))music_local_command("audio-next");else if(hit(x,y,646,278,324,56)){music_screen=0;audio_settings_screen=1;}return;}
 if(music_tab==1){
  if(hit(x,y,54,196,214,48))music_browse(1);else if(hit(x,y,282,196,214,48))music_browse(2);else if(hit(x,y,510,196,214,48))music_browse(3);
  else if(hit(x,y,738,196,232,48)){music_search_edit=1;music_keys=0;}
  else if(hit(x,y,54,364,214,52))music_command("spotify_play");else if(hit(x,y,282,364,214,52))music_command("spotify_pause");else if(hit(x,y,510,364,214,52))music_command("spotify_previous");else if(hit(x,y,738,364,232,52))music_command("spotify_next");
  else if(hit(x,y,738,438,232,48))music_command("spotify_state");
  else if(hit(x,y,54,438,150,48)||hit(x,y,218,438,150,48)){if(music_volume<0){music_hint("Odśwież odtwarzanie, aby odczytać głośność");return;}int next=music_volume+(x<204?-5:5);if(next<0)next=0;if(next>100)next=100;char arg[8];snprintf(arg,sizeof arg,"%d",next);music_send("spotify_volume",arg,0);}
 }else{
  if(hit(x,y,54,200,280,48))music_browse(4);else if(hit(x,y,350,200,280,48))music_command("cast_mp3");else if(hit(x,y,646,200,324,48))music_command("cast_radio");
  else if(hit(x,y,54,346,280,52))music_command("cast_play");else if(hit(x,y,350,346,280,52))music_command("cast_pause");else if(hit(x,y,646,346,324,52))music_command("cast_stop");
  else if(hit(x,y,54,424,150,48)||hit(x,y,218,424,150,48)){int next=music_cast_volume+(x<204?-5:5);if(next<0)next=0;if(next>70)next=70;char arg[8];snprintf(arg,sizeof arg,"%d",next);if(music_send("cast_volume",arg,0))music_cast_volume=next;}
 }
}
#endif
