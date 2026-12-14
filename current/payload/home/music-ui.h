/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef NANO_MUSIC_UI_H
#define NANO_MUSIC_UI_H
/* HOME only publishes bounded requests. The existing media/Nano workers own
 * PCM, Spotify credentials and network I/O; no SD or network access occurs here. */
static int music_screen, music_tab, music_list_kind, music_list_page, music_pending;
static const char *music_run_dir="/run/pd10";
static char music_status[192]="No command sent", spotify_status[192]="Configure Spotify in the LAN panel";
static char music_playback[2049], music_list[4097], music_local_hint[160];
static struct stat music_ack_state;
static int music_seen_ack;

static int music_path(char *out,size_t cap,const char *name){
 int n=snprintf(out,cap,"%s/%s",music_run_dir,name);
 return n>=0&&(size_t)n<cap;
}
static int music_read(const char *name,char *out,size_t cap,struct stat *state){
 char path[PATH_MAX];out[0]=0;
 if(cap<2||!music_path(path,sizeof path,name))return 0;
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return 0;
 struct stat st;size_t used=0;int ok=0;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uintmax_t)st.st_size>=cap)goto done;
 while(used<(size_t)st.st_size){
  ssize_t n=read(fd,out+used,(size_t)st.st_size-used);
  if(n<0&&errno==EINTR)continue;
  if(n<=0)goto done;used+=(size_t)n;
 }
 char extra;ssize_t n;
 do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);
 if(n!=0||memchr(out,0,used))goto done;
 out[used]=0;
 for(size_t i=0;i<used;i++)if(((unsigned char)out[i]<32&&out[i]!='\n')||out[i]==127)out[i]=' ';
 if(state)*state=st;ok=1;
 done:close(fd);if(!ok)out[0]=0;return ok;
}
static int music_ack_changed(const struct stat *st){
 return !music_seen_ack||st->st_ino!=music_ack_state.st_ino||
  st->st_mtim.tv_sec!=music_ack_state.st_mtim.tv_sec||st->st_mtim.tv_nsec!=music_ack_state.st_mtim.tv_nsec;
}
static int music_set(char *dest,size_t cap,const char *name,const char *fallback){
 char next[4097];if(cap>sizeof next)return 0;
 if(!music_read(name,next,cap,NULL)||!next[0])snprintf(next,cap,"%s",fallback);
 size_t n=strlen(next);while(n&&next[n-1]=='\n')next[--n]=0;
 int changed=strcmp(dest,next)!=0;snprintf(dest,cap,"%s",next);return changed;
}
static int music_list_count(void){
 const char *p=music_list;int count=0;
 while(*p){const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);if(end>p)count++;p=*end?end+1:end;}
 return count;
}
static const char *music_list_file(void){
 return music_list_kind==1?"spotify-devices.txt":music_list_kind==2?"spotify-playlists.txt":"spotify-saved.txt";
}
static const char *music_list_action(void){
 return music_list_kind==1?"spotify_devices":music_list_kind==2?"spotify_playlists":"spotify_saved";
}
static int refresh_music(void){
 if(!music_screen)return 0;
 char next[192];struct stat st;int changed=0;
 if(music_read("music-status.txt",next,sizeof next,&st)){
  size_t n=strlen(next);while(n&&next[n-1]=='\n')next[--n]=0;
  if(music_ack_changed(&st)){music_pending=0;changed=1;}
  music_ack_state=st;music_seen_ack=1;
  if(strcmp(music_status,next)){snprintf(music_status,sizeof music_status,"%s",next);changed=1;}
 }else if(!music_pending)changed|=music_set(music_status,sizeof music_status,"music-status.txt","No command result available");
 changed|=music_set(spotify_status,sizeof spotify_status,"spotify-status.txt","Configure Spotify in the LAN panel");
 /* A missing playback file means no current result. Never leave a stale track
  * on screen after the service removes it (e.g. HTTP 204 or disconnect). */
 changed|=music_set(music_playback,sizeof music_playback,"spotify-playback.txt","");
 if(music_list_kind){
  changed|=music_set(music_list,sizeof music_list,music_list_file(),"");
  int pages=(music_list_count()+4)/5;if(pages<1)pages=1;
  if(music_list_page>=pages){music_list_page=pages-1;changed=1;}
 }
 return changed;
}
static int music_command(const char *action){
 static const char *allowed[]={"spotify_play","spotify_pause","spotify_next","spotify_previous",
  "spotify_state","spotify_devices","spotify_playlists","spotify_saved"};
 int valid=0;for(size_t i=0;i<sizeof allowed/sizeof *allowed;i++)if(!strcmp(action,allowed[i]))valid=1;
 if(!valid){snprintf(music_status,sizeof music_status,"Unsupported music command");music_pending=0;return 0;}
 char target[PATH_MAX],tmp[PATH_MAX],body[40];struct stat st;char previous[192];
 if(!music_path(target,sizeof target,"music-action")||!music_path(tmp,sizeof tmp,".music-action.XXXXXX"))goto failed;
 /* HOME is the only publisher. Keep an unconsumed request intact instead of
  * silently replacing one when the user taps twice before the service polls. */
 if(!lstat(target,&st)){snprintf(music_status,sizeof music_status,"Previous command is waiting for the service");music_pending=1;return 0;}
 if(errno!=ENOENT)goto failed;
 music_seen_ack=music_read("music-status.txt",previous,sizeof previous,&music_ack_state);
 int fd=mkstemp(tmp);if(fd<0)goto failed;
 int ok=fchmod(fd,0600)==0;int len=snprintf(body,sizeof body,"%s\n",action);size_t off=0;
 if(len<0||(size_t)len>=sizeof body)ok=0;
 while(ok&&off<(size_t)len){ssize_t n=write(fd,body+off,(size_t)len-off);if(n<0&&errno==EINTR)continue;if(n<=0){ok=0;break;}off+=(size_t)n;}
 if(close(fd))ok=0;
 if(!ok||rename(tmp,target)){unlink(tmp);goto failed;}
 music_pending=1;return 1;
 failed:music_pending=0;snprintf(music_status,sizeof music_status,"Cannot send command to Nano service");return 0;
}
static int music_local_command(const char *name){
 char path[PATH_MAX];int ok=music_path(path,sizeof path,name)&&audio_request(path);
 snprintf(music_local_hint,sizeof music_local_hint,"%s",ok?"Request sent; waiting for the media service":"Could not send request to the media service");return ok;
}
static void music_open(void){music_screen=1;music_tab=0;music_list_kind=0;music_list_page=0;refresh_music();}
static void music_list_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188);
 rect(0,0,W,H,rgb(13,25,38));
 text(32,20,music_list_kind==1?"Spotify / Devices":music_list_kind==2?"Spotify / Playlists":"Spotify / Saved tracks",2,white);
 wifi_button(850,18,142,48,"BACK",0,2);
 text_wrap_clip(32,80,music_pending?"Request queued; waiting for Nano service":music_status,1,mint,96,2,32,76,992,120);
 panel(32,128,960,386,rgb(23,43,59),235);
 int count=music_list_count(),pages=(count+4)/5;if(pages<1)pages=1;
 if(!count)text_wrap_clip(54,162,"No list available. Refresh after setting up the account in the LAN panel.",1,muted,90,3,54,150,970,490);
 const char *p=music_list;int index=0,shown=0;
 while(*p&&shown<5){
  const char *end=strchr(p,'\n');if(!end)end=p+strlen(p);
  if(end>p){
   if(index>=music_list_page*5){
    char row[512];size_t n=(size_t)(end-p);if(n>=sizeof row)n=sizeof row-1;
    memcpy(row,p,n);row[n]=0;
    int y=148+shown*70;text_wrap_clip(54,y,row,1,white,90,3,54,y,970,y+56);shown++;
   }index++;
  }p=*end?end+1:end;
 }
 wifi_button(32,534,180,48,"PREV PAGE",0,1);wifi_button(224,534,180,48,"NEXT PAGE",0,1);
 char page[40];snprintf(page,sizeof page,"Page %d / %d",music_list_page+1,pages);text(430,549,page,1,muted);
 wifi_button(650,534,342,48,"REFRESH LIST",0,1);
}
static void music_render(void){
 if(music_list_kind){music_list_render();return;}
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188);
 rect(0,0,W,H,rgb(13,25,38));text(32,20,"Music",2,white);wifi_button(850,18,142,48,"BACK",0,2);
 wifi_button(32,88,300,48,"LOCAL MP3",!music_tab,1);wifi_button(344,88,300,48,"SPOTIFY CONNECT",music_tab,1);
 if(music_tab)wifi_button(676,88,316,48,"REFRESH PLAYBACK",0,1);
 panel(32,156,960,362,rgb(23,43,59),235);
 if(!music_tab){
  text(54,178,"Local MP3 from SD",2,mint);
  text_wrap_clip(54,228,audio_label,1,white,90,2,54,222,970,272);
  wifi_button(54,294,280,56,"PLAY / STOP",0,1);wifi_button(350,294,280,56,"NEXT MP3",0,1);wifi_button(646,294,324,56,"TEST SOUND",0,1);
  text(54,372,"Speaker test",1,mint);
  text_wrap_clip(54,398,audio_test_status,1,white,90,3,54,392,970,452);
  text_wrap_clip(54,472,music_local_hint,1,muted,90,2,54,464,970,510);
 }else{
  text(54,174,"Spotify Connect",2,mint);
  text(424,183,"Selected receiver in the LAN panel",1,muted);
  text_wrap_clip(54,212,music_pending?"Request queued; waiting for Nano service":music_status,1,white,90,1,54,206,970,231);
  text_wrap_clip(54,236,spotify_status,1,muted,90,1,54,232,970,259);
  wifi_button(54,266,212,52,"PLAY SELECTION",0,1);wifi_button(282,266,212,52,"PAUSE",0,1);
  wifi_button(510,266,212,52,"PREVIOUS",0,1);wifi_button(738,266,232,52,"NEXT",0,1);
  wifi_button(54,330,280,48,"DEVICES",0,1);wifi_button(350,330,280,48,"PLAYLISTS",0,1);wifi_button(646,330,324,48,"SAVED TRACKS",0,1);
  text_wrap_clip(54,398,music_playback[0]?music_playback:"No playback status. Tap REFRESH PLAYBACK.",1,white,90,6,54,392,970,508);
 }
 text_wrap_clip(32,540,net_url,1,white,96,1,32,534,992,560);
 text(32,572,music_tab?"Set up the account, device and selection in the LAN panel.":"Playback and speaker test use the existing audio service.",1,muted);
}
static void music_touch(int x,int y){
 if(hit(x,y,850,18,142,48)){
  if(music_list_kind){music_list_kind=0;music_tab=1;}else music_screen=0;return;
 }
 if(music_list_kind){
  if(hit(x,y,32,534,180,48)&&music_list_page>0)music_list_page--;
  else if(hit(x,y,224,534,180,48)&&(music_list_page+1)*5<music_list_count())music_list_page++;
  else if(hit(x,y,650,534,342,48))music_command(music_list_action());
  return;
 }
 if(hit(x,y,32,88,300,48)){music_tab=0;return;}
 if(hit(x,y,344,88,300,48)){music_tab=1;refresh_music();return;}
 if(!music_tab){
  if(hit(x,y,54,294,280,56))music_local_command("audio-toggle");
  else if(hit(x,y,350,294,280,56))music_local_command("audio-next");
  else if(hit(x,y,646,294,324,56))music_local_command("audio-test-request");
  return;
 }
 if(hit(x,y,676,88,316,48))music_command("spotify_state");
 else if(hit(x,y,54,266,212,52))music_command("spotify_play");
 else if(hit(x,y,282,266,212,52))music_command("spotify_pause");
 else if(hit(x,y,510,266,212,52))music_command("spotify_previous");
 else if(hit(x,y,738,266,232,52))music_command("spotify_next");
 else{
  int kind=hit(x,y,54,330,280,48)?1:hit(x,y,350,330,280,48)?2:hit(x,y,646,330,324,48)?3:0;
  if(kind){music_list_kind=kind;music_list_page=0;music_list[0]=0;music_command(music_list_action());refresh_music();}
 }
}
#endif
