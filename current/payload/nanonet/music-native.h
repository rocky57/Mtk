/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_MUSIC_NATIVE_H
#define PD10_MUSIC_NATIVE_H
#include "music-json.h"
#define MUSIC_ROWS 30
#define MUSIC_CATALOG_CAP 32768
#define MUSIC_JSON_CAP (256U*1024U)
struct music_item {
 char type[16],key[192],title[192],subtitle[128];unsigned flags;
};
struct music_catalog {
 char generation[33],kind[24],context[256];int offset,next,total,count;
 struct music_item rows[MUSIC_ROWS];
};
struct music_request {
 int active,listing,cast,playback,offset,value,save_device,save_cast,save_uri;
 char id[33],action[24],kind[24],context[256],media[1024];
 struct music_item item;
};
static struct music_catalog music_catalog_current;
static struct music_request music_job;
static char music_spotify_name[192],music_cast_name[192];
static char music_volume_device[129];
static int music_spotify_volume=-1,music_supports_volume=-1;
static int spotify_start_worker(int listener,const char*action,const char*callback);
static void cancel_cast(void);

static int music_word(const char *s,size_t cap){
 size_t n=strlen(s);if(!n||n>cap)return 0;
 for(;*s;s++)if(!((*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||
                  (*s>='0'&&*s<='9')||*s=='_'||*s=='-'))return 0;
 return 1;
}
static int music_text_ok(const char *s,size_t cap){
 if(strlen(s)>=cap)return 0;
 while(*s){
  if((unsigned char)*s<32||(unsigned char)*s==127)return 0;
  size_t n=utf8_span((const unsigned char*)s);if(!n)return 0;
  if(n==2&&(unsigned char)s[0]==0xc2&&(unsigned char)s[1]<0xa0)return 0;s+=n;
 }
 return 1;
}
static int music_unhex(const char *s,char *out,size_t cap){
 if(!strcmp(s,"-")){out[0]=0;return 1;}
 size_t n=strlen(s);if(!n||(n&1)||n/2>=cap)return 0;
 for(size_t i=0;i<n;i+=2){
  int a=mj_hex((unsigned char)s[i]),b=mj_hex((unsigned char)s[i+1]);
  if(a<0||b<0||(!a&&!b))return 0;out[i/2]=(char)(a*16+b);
 }
 out[n/2]=0;return music_text_ok(out,cap);
}
static void music_hex(char *out,const char *s){
 if(!*s){strcpy(out,"-");return;}hex(out,(const unsigned char*)s,strlen(s));
}
static int music_resource(const char *s,const char *type){
 char prefix[32];int n=snprintf(prefix,sizeof prefix,"spotify:%s:",type);
 if(n<0||(size_t)n>=sizeof prefix||strncmp(s,prefix,(size_t)n))return 0;
 const char *id=s+n;return *id&&strlen(id)<=128&&music_word(id,128);
}
static int music_type(const char *s){
 const char *types[]={"device","cast","playlist","track","album","artist","radio"};
 for(size_t i=0;i<sizeof types/sizeof *types;i++)if(!strcmp(s,types[i]))return 1;
 return 0;
}
static int music_kind(const char *s){
 const char *kinds[]={"devices","cast","playlists","saved","playlist_tracks",
  "album_tracks","artist_albums","search_track","search_album","search_artist",
  "radio_presets","radio_pl","radio_top"};
 for(size_t i=0;i<sizeof kinds/sizeof *kinds;i++)if(!strcmp(s,kinds[i]))return 1;
 return 0;
}
static int music_key_ok(const struct music_item *item){
 if(!music_type(item->type)||item->flags>7||!music_text_ok(item->title,sizeof item->title)||
    !music_text_ok(item->subtitle,sizeof item->subtitle))return 0;
 if(!strcmp(item->key,"-"))return (item->flags&2)!=0;
 if(!strcmp(item->type,"device"))return spotify_id_ok(item->key,128)&&*item->key;
 if(!strcmp(item->type,"cast"))return ipv4(item->key);
 if(!strcmp(item->type,"radio"))return radio_url_ok(item->key);
 return music_resource(item->key,item->type);
}
static int music_private_read(const char *name,char *out,size_t cap){
 char p[PATH_MAX];struct stat st;
 if(!path(p,sizeof p,run_dir,name)||lstat(p,&st)||!S_ISREG(st.st_mode)||
    st.st_uid!=geteuid()||(st.st_mode&07777)!=0600)return -1;
 int n=read_bounded(run_dir,name,out,cap);
 return n<0||memchr(out,0,(size_t)n)?-1:n;
}
static int music_response(const char *id,const char *state){
 char b[96];snprintf(b,sizeof b,"PD10MUSIC 2 %s %s\n",id,state);
 return atomic(run_dir,"music-response.txt",b);
}
static int music_selection(void){
 char name[385],cast[385],b[1280];
 music_hex(name,music_spotify_name[0]?music_spotify_name:cfg.spotify_device);
 music_hex(cast,music_cast_name[0]?music_cast_name:cfg.cast);
 snprintf(b,sizeof b,"PD10MUSIC 2\nSPOTIFY %s %s\nCAST %s %s\nVOLUME %d\nCASTVOLUME %d\nLOCALVOLUME %d\n",
  cfg.spotify_device[0]?cfg.spotify_device:"-",name,cfg.cast[0]?cfg.cast:"-",cast,
  music_spotify_volume,cfg.cast_music_volume,cfg.local_volume);
 return atomic(run_dir,"music-selection.txt",b);
}
static int music_catalog_write(const struct music_catalog *catalog){
 char *b=malloc(MUSIC_CATALOG_CAP),context[513],title[385],detail[257];
 if(!b)return -1;music_hex(context,catalog->context);
 int n=snprintf(b,MUSIC_CATALOG_CAP,"PD10MUSIC 2 %s %s %d %d %d %s\n",
  catalog->generation,catalog->kind,catalog->offset,catalog->next,catalog->total,context);
 if(n<0||n>=MUSIC_CATALOG_CAP){free(b);return -1;}size_t used=(size_t)n;
 for(int i=0;i<catalog->count;i++){
  const struct music_item *item=&catalog->rows[i];music_hex(title,item->title);music_hex(detail,item->subtitle);
  n=snprintf(b+used,MUSIC_CATALOG_CAP-used,"ITEM %s %s %u %s %s\n",
   item->type,item->key,item->flags,title,detail);
  if(n<0||(size_t)n>=MUSIC_CATALOG_CAP-used){free(b);return -1;}used+=(size_t)n;
 }
 int rc=atomic(run_dir,"music-catalog.txt",b);free(b);return rc;
}
static int music_catalog_read(struct music_catalog *catalog,const char *expected){
 char *b=malloc(MUSIC_CATALOG_CAP);if(!b)return 0;
 int n=music_private_read("music-catalog.txt",b,MUSIC_CATALOG_CAP),valid=0;
 if(n<=0)goto done;char *cursor,*row=strtok_r(b,"\n",&cursor),context[513];int used=0;
 memset(catalog,0,sizeof *catalog);
 if(!row||sscanf(row,"PD10MUSIC 2 %32s %23s %d %d %d %512s%n",catalog->generation,
   catalog->kind,&catalog->offset,&catalog->next,&catalog->total,context,&used)!=6||row[used]||
   !music_word(catalog->generation,32)||strcmp(catalog->generation,expected)||!music_kind(catalog->kind)||
   catalog->offset<0||catalog->offset>100000||catalog->next < -1||catalog->next>100000||
   (catalog->next>=0&&catalog->next<=catalog->offset)||catalog->total < -1||
   !music_unhex(context,catalog->context,sizeof catalog->context))goto done;
 while((row=strtok_r(NULL,"\n",&cursor))){
  if(catalog->count>=MUSIC_ROWS)goto done;struct music_item *item=&catalog->rows[catalog->count];
  char title[385],detail[257];used=0;
  if(sscanf(row,"ITEM %15s %191s %u %384s %256s%n",item->type,item->key,&item->flags,title,detail,&used)!=5||
     row[used]||!music_unhex(title,item->title,sizeof item->title)||
     !music_unhex(detail,item->subtitle,sizeof item->subtitle)||!music_key_ok(item))goto done;
  catalog->count++;
 }
 valid=1;
 done:free(b);return valid;
}
static void music_artist(struct mj_view object,char *out,size_t cap){
 struct mj_view artists,artist;const char *cursor=NULL;out[0]=0;
 if(mj_member(object,"artists",&artists)&&mj_next(artists,&cursor,&artist))
  (void)mj_get_text(artist,"name",out,cap);
}
static int music_json_item(struct mj_view object,const char *expected,struct music_item *item){
 memset(item,0,sizeof *item);if(*object.begin!='{')return 0;
 snprintf(item->type,sizeof item->type,"%.15s",expected);
 if(!mj_get_text(object,"name",item->title,sizeof item->title))return 0;
 if(!item->title[0])snprintf(item->title,sizeof item->title,"Untitled");
 if(!strcmp(expected,"device")){
  int active=0,restricted=0,support=0,volume=-1;char type[48]="Spotify Connect";
  (void)mj_get_bool(object,"is_active",&active);(void)mj_get_bool(object,"is_restricted",&restricted);
  (void)mj_get_bool(object,"supports_volume",&support);(void)mj_get_int(object,"volume_percent",&volume);
  (void)mj_get_text(object,"type",type,sizeof type);
  if(mj_get_text(object,"id",item->key,sizeof item->key)!=1||!*item->key||!spotify_id_ok(item->key,128)){
   strcpy(item->key,"-");restricted=1;
  }
  item->flags=(active||!strcmp(item->key,cfg.spotify_device)?1U:0U)|(restricted?2U:0U)|(support?4U:0U);
  if(volume>=0&&volume<=100)snprintf(item->subtitle,sizeof item->subtitle,"%s / %d%%%s",type,volume,restricted?" / restricted":"");
  else snprintf(item->subtitle,sizeof item->subtitle,"%s%s",type,restricted?" / restricted":"");
  return 1;
 }
 char type[16]="";int local=0,playable=1;
 if(mj_get_text(object,"type",type,sizeof type)&&strcmp(type,expected))return 0;
 if(mj_get_text(object,"uri",item->key,sizeof item->key)!=1||!music_resource(item->key,expected)){
  /* Local/unavailable tracks can be displayed but never submitted to Connect. */
  if(strcmp(expected,"track"))return 0;strcpy(item->key,"-");item->flags|=2;
 }
 (void)mj_get_bool(object,"is_local",&local);(void)mj_get_bool(object,"is_playable",&playable);
 if(local||!playable)item->flags|=2;
 if(!strcmp(expected,"playlist")){
  struct mj_view owner;
  if(mj_member(object,"owner",&owner))(void)mj_get_text(owner,"display_name",item->subtitle,sizeof item->subtitle);
 }else if(!strcmp(expected,"artist"))snprintf(item->subtitle,sizeof item->subtitle,"Artist / tap to browse albums");
 else music_artist(object,item->subtitle,sizeof item->subtitle);
 if(item->flags&2)snprintf(item->subtitle,sizeof item->subtitle,"Unavailable or local-only track");
 return music_key_ok(item);
}
static int music_spotify_list(void){
 const struct music_request *job=&music_job;
 char uri[1536],encoded[800];const char *type=NULL;int wrapped=0,devices=!strcmp(job->kind,"devices");
 if(devices)snprintf(uri,sizeof uri,"/v1/me/player/devices");
 else if(!strcmp(job->kind,"playlists")){snprintf(uri,sizeof uri,"/v1/me/playlists?limit=10&offset=%d",job->offset);type="playlist";}
 else if(!strcmp(job->kind,"saved")){snprintf(uri,sizeof uri,"/v1/me/tracks?limit=10&offset=%d",job->offset);type="track";wrapped=1;}
 else if(!strcmp(job->kind,"playlist_tracks")&&music_resource(job->context,"playlist")){
  snprintf(uri,sizeof uri,"/v1/playlists/%.128s/items?limit=10&offset=%d",job->context+17,job->offset);type="track";wrapped=1;
 }else if(!strcmp(job->kind,"album_tracks")&&music_resource(job->context,"album")){
  snprintf(uri,sizeof uri,"/v1/albums/%.128s/tracks?limit=10&offset=%d",job->context+14,job->offset);type="track";
 }else if(!strcmp(job->kind,"artist_albums")&&music_resource(job->context,"artist")){
  snprintf(uri,sizeof uri,"/v1/artists/%.128s/albums?limit=10&offset=%d",job->context+15,job->offset);type="album";
 }else if(!strncmp(job->kind,"search_",7)&&job->offset<=990&&spotify_encode(encoded,sizeof encoded,job->context)){
  type=job->kind+7;if(strcmp(type,"track")&&strcmp(type,"album")&&strcmp(type,"artist"))return -1;
  snprintf(uri,sizeof uri,"/v1/search?type=%.6s&limit=10&offset=%d&q=%s",type,job->offset,encoded);
 }else return -1;
 char *json=malloc(MUSIC_JSON_CAP);if(!json){spotify_message("Music catalog allocation failed.");return -1;}
 int code=0,n=spotify_api("GET",uri,"",json,MUSIC_JSON_CAP,&code),rc=-1;
 if(n<0||code!=200){
  if(code==404&&!strcmp(job->kind,"playlist_tracks"))spotify_message("Playlist items unavailable: check access; Spotify-owned playlists may return 404.");
  goto done;
 }
 struct mj_view document,page,array,next;
 if(!mj_document(json,(size_t)n,&document))goto invalid;page=document;
 if(!strncmp(job->kind,"search_",7)){
  char key[24];snprintf(key,sizeof key,"%.6ss",type);if(!mj_member(document,key,&page))goto invalid;
 }
 if(!mj_member(page,devices?"devices":"items",&array)||*array.begin!='[')goto invalid;
 struct music_catalog catalog={.offset=job->offset,.next=-1,.total=-1};
 snprintf(catalog.generation,sizeof catalog.generation,"%.32s",job->id);snprintf(catalog.kind,sizeof catalog.kind,"%.23s",job->kind);
 snprintf(catalog.context,sizeof catalog.context,"%.255s",job->context);
 if(!devices)(void)mj_get_int(page,"total",&catalog.total);
 const char *cursor=NULL;struct mj_view object;int seen=0;
 while(mj_next(array,&cursor,&object)){
  int index=seen++;if(devices&&(index<job->offset||index>=job->offset+MUSIC_ROWS))continue;
  if(catalog.count>=MUSIC_ROWS)goto invalid;
  if(wrapped){
   struct mj_view child;
   if(mj_member(object,"item",&child))object=child;
   else if(mj_member(object,"track",&child))object=child;else continue;
  }
  if(music_json_item(object,devices?"device":type,&catalog.rows[catalog.count]))catalog.count++;
 }
 if(devices){catalog.total=seen;if(job->offset+MUSIC_ROWS<seen)catalog.next=job->offset+MUSIC_ROWS;}
 else if(mj_member(page,"next",&next)&&!mj_equal(next,"null")){
  if(*next.begin!='"')goto invalid;
  if(job->offset<=99990&&(!strncmp(job->kind,"search_",7)?job->offset<990:1))catalog.next=job->offset+10;
 }else if(catalog.total>job->offset+10&&job->offset<99990&&
          (strncmp(job->kind,"search_",7)||job->offset<990))catalog.next=job->offset+10;
 if(music_catalog_write(&catalog)){spotify_message("Music catalog could not be published.");goto done;}
 spotify_message(catalog.count?"Spotify catalog ready on the tablet.":"Spotify returned no items for this page.");rc=0;goto done;
 invalid:spotify_message("Spotify returned an invalid or unsupported catalog; refresh to retry.");
 done:free(json);return rc;
}
static int music_cast_list(void){
 if(!test_mode&&discover_to("music-cast-discovery.txt")){
  spotify_message("Google Cast discovery failed; check Wi-Fi.");return -1;
 }
 char text[8192];int n=read_bounded(run_dir,test_mode?"cast-devices.txt":"music-cast-discovery.txt",text,sizeof text);
 if(n<0){if(!test_mode){spotify_message("Google Cast discovery result unavailable.");return -1;}text[0]=0;}
 struct music_catalog catalog={.next=-1,.total=0};snprintf(catalog.generation,sizeof catalog.generation,"%s",music_job.id);strcpy(catalog.kind,"cast");
 char *save;for(char *row=strtok_r(text,"\n",&save);row&&catalog.count<MUSIC_ROWS;row=strtok_r(NULL,"\n",&save)){
  char *name=strchr(row,' ');if(!name)continue;*name++=0;
  if(!local_ip(row)||!music_text_ok(name,512))continue;int duplicate=0;
  for(int i=0;i<catalog.count;i++)if(!strcmp(catalog.rows[i].key,row))duplicate=1;
  if(duplicate)continue;struct music_item *item=&catalog.rows[catalog.count];
  strcpy(item->type,"cast");snprintf(item->key,sizeof item->key,"%s",row);
  const char *suffix="._googlecast._tcp.local";char *end=strstr(name,suffix);if(end)*end=0;
  /* DNS labels are ASCII; names stay bounded and safe even with long labels. */
  snprintf(item->title,sizeof item->title,"%.191s",*name?name:row);
  snprintf(item->subtitle,sizeof item->subtitle,"Google Cast / %s / local MP3 or radio",row);
  item->flags=!strcmp(row,cfg.cast)?5:4;catalog.count++;
 }
 catalog.total=catalog.count;
 if(music_catalog_write(&catalog)){spotify_message("Cast catalog could not be published.");return -1;}
 spotify_message(catalog.count?"Google Cast receivers ready; select one on the tablet.":"No Google Cast receiver found on this Wi-Fi.");return 0;
}
static int music_player_file(const char *id,const char *name,int volume,int supported){
 char encoded[385],b[640];music_hex(encoded,name);
 snprintf(b,sizeof b,"PD10PLAYER 1 %s %d %d %s\n",*id?id:"-",volume,supported,encoded);
 return atomic(run_dir,"music-player.txt",b);
}
static int music_spotify_state(void){
 char *json=malloc(MUSIC_JSON_CAP);if(!json)return -1;
 int code=0,n=spotify_api("GET","/v1/me/player","",json,MUSIC_JSON_CAP,&code),rc=-1;
 if(n<0)goto done;
 if(code==204||!n){
  char file[PATH_MAX];if(path(file,sizeof file,run_dir,"spotify-playback.txt"))unlink(file);
  (void)music_player_file("","",-1,-1);spotify_message("Spotify Connect: no active playback.");rc=0;goto done;
 }
 struct mj_view document,device,item,context;char track[256]="No active Spotify playback",artist[192]="",name[192]="",id[129]="",kind[40]="",b[1400],vol[24];
 int volume=-1,supported=-1,playing=0;
 if(code!=200||!mj_document(json,(size_t)n,&document)){spotify_message("Spotify playback response invalid.");goto done;}
 (void)mj_get_bool(document,"is_playing",&playing);
 if(mj_member(document,"device",&device)&&*device.begin=='{'){
  (void)mj_get_text(device,"name",name,sizeof name);(void)mj_get_int(device,"volume_percent",&volume);
  (void)mj_get_bool(device,"supports_volume",&supported);
  if(mj_get_text(device,"id",id,sizeof id)!=1||!spotify_id_ok(id,128))id[0]=0;
 }
 if(mj_member(document,"item",&item)&&*item.begin=='{'){
  (void)mj_get_text(item,"name",track,sizeof track);music_artist(item,artist,sizeof artist);
 }
 if(mj_member(document,"context",&context))(void)mj_get_text(context,"type",kind,sizeof kind);
 if(volume<0||volume>100)volume=-1;if(volume>=0)snprintf(vol,sizeof vol,"%d%%",volume);else strcpy(vol,"unknown");
 snprintf(b,sizeof b,"Source: Spotify Connect\nState: %s\nTrack: %s\nArtist: %s\nDevice: %s\nVolume: %s\nContext: %s\n",
  playing?"playing":"paused",track,*artist?artist:"unknown",*name?name:"unknown",vol,*kind?kind:"unknown");
 if(atomic(run_dir,"spotify-playback.txt",b)||music_player_file(id,name,volume,supported)){
  spotify_message("Spotify playback status could not be published.");goto done;
 }
 spotify_message("Spotify playback state updated.");rc=0;
 done:free(json);return rc;
}
static void music_player_import(void){
 char b[640],id[129],name[385],decoded[192];int volume,supported,used=0;
 if(music_private_read("music-player.txt",b,sizeof b)<=0||
    sscanf(b,"PD10PLAYER 1 %128s %d %d %384s%n",id,&volume,&supported,name,&used)!=4||
    strcmp(b+used,"\n")||volume < -1||volume>100||supported < -1||supported>1||
    !music_unhex(name,decoded,sizeof decoded))return;
 if(!strcmp(id,cfg.spotify_device)&&*cfg.spotify_device){
  snprintf(music_spotify_name,sizeof music_spotify_name,"%s",decoded);music_spotify_volume=volume;
  if(supported>=0){music_supports_volume=supported;snprintf(music_volume_device,sizeof music_volume_device,"%s",id);}
  else if(strcmp(music_volume_device,cfg.spotify_device))music_supports_volume=-1;
 }else{
  music_spotify_volume=-1;
  /* A different active device cannot describe the chosen device's volume.
   * Keep a capability only if that exact ID was selected from device metadata. */
  if(strcmp(music_volume_device,cfg.spotify_device))music_supports_volume=-1;
 }
}
static int music_spotify_command(void){
 const struct music_request *job=&music_job;char uri[640],body[768]="",out[8192],device[400];int code=0;
 const char *action=job->action,*method="PUT";
 if(!strcmp(action,"spotify_state"))return music_spotify_state();
 if(!strcmp(action,"music_select")){
  snprintf(body,sizeof body,"{\"device_ids\":[\"%s\"],\"play\":false}",job->item.key);strcpy(uri,"/v1/me/player");
 }else{
  if(!cfg.spotify_device[0]){spotify_message("Choose a Spotify Connect receiver on the tablet first.");return -1;}
  if(!spotify_encode(device,sizeof device,cfg.spotify_device))return -1;
  if(!strcmp(action,"music_play")||!strcmp(action,"spotify_play")){
   snprintf(uri,sizeof uri,"/v1/me/player/play?device_id=%s",device);
   if(!strcmp(action,"music_play")){
    if(!strcmp(job->item.type,"track")){
     if(music_resource(job->context,"playlist")||music_resource(job->context,"album"))
      snprintf(body,sizeof body,"{\"context_uri\":\"%.255s\",\"offset\":{\"uri\":\"%.191s\"}}",job->context,job->item.key);
     else snprintf(body,sizeof body,"{\"uris\":[\"%s\"]}",job->item.key);
    }else snprintf(body,sizeof body,"{\"context_uri\":\"%s\"}",job->item.key);
   }
  }else if(!strcmp(action,"spotify_pause"))snprintf(uri,sizeof uri,"/v1/me/player/pause?device_id=%s",device);
  else if(!strcmp(action,"spotify_next")||!strcmp(action,"spotify_previous")){
   method="POST";snprintf(uri,sizeof uri,"/v1/me/player/%s?device_id=%s",!strcmp(action,"spotify_next")?"next":"previous",device);
  }else if(!strcmp(action,"spotify_volume")){
   if(music_supports_volume==0){spotify_message("This Spotify device does not support volume control.");return -1;}
   snprintf(uri,sizeof uri,"/v1/me/player/volume?volume_percent=%d&device_id=%s",job->value,device);
  }else return -1;
 }
 int n=spotify_api(method,uri,body,out,sizeof out,&code);
 if(n<0&&!test_mode&&!strcmp(action,"spotify_play")&&!body[0]&&cfg.spotify_uri[0]&&(code==403||code==404)){
  if(!strncmp(cfg.spotify_uri,"spotify:track:",14))
   snprintf(body,sizeof body,"{\"uris\":[\"%s\"]}",cfg.spotify_uri);
  else
   snprintf(body,sizeof body,"{\"context_uri\":\"%s\"}",cfg.spotify_uri);
  code=0;
  n=spotify_api(method,uri,body,out,sizeof out,&code);
 }
 if(n<0)return -1;
 /* The transfer/play command is acknowledged independently of a subsequent
  * status read. An empty/transient player response must not undo the choice. */
 if(music_spotify_state())spotify_message("Spotify command acknowledged; playback details are temporarily unavailable.");
 else spotify_message("Spotify Connect command acknowledged; playback status refreshed.");
 return 0;
}
static int music_radio_list(void){
 struct music_catalog catalog={.next=-1,.total=0};
 snprintf(catalog.generation,sizeof catalog.generation,"%s",music_job.id);
 snprintf(catalog.kind,sizeof catalog.kind,"%.23s",music_job.kind);
 struct radio_station parsed[RADIO_M3U_MAX_STATIONS];
 int count=0,from_remote=0;
 if(!strcmp(music_job.kind,"radio_pl")||!strcmp(music_job.kind,"radio_top")){
  const char *uri=!strcmp(music_job.kind,"radio_pl")?radio_browser_pl_uri:radio_browser_top_uri;
  char *m3u=malloc(65536);
  if(m3u){
   int n=https_get(radio_browser_host,uri,m3u,65535);
   if(n>0){
    count=radio_parse_m3u(m3u,(size_t)n,parsed,RADIO_M3U_MAX_STATIONS);
    if(count>0)from_remote=1;
   }
   free(m3u);
  }
 }
 if(!from_remote){
  count=RADIO_PRESET_COUNT<RADIO_M3U_MAX_STATIONS?RADIO_PRESET_COUNT:RADIO_M3U_MAX_STATIONS;
  for(int i=0;i<count;i++)parsed[i]=radio_presets[i];
 }
 for(int i=0;i<count&&catalog.count<MUSIC_ROWS;i++){
  if(!radio_url_ok(parsed[i].url)||strlen(parsed[i].url)>=sizeof catalog.rows[0].key)continue;
  struct music_item *item=&catalog.rows[catalog.count];
  memset(item,0,sizeof *item);
  strcpy(item->type,"radio");
  snprintf(item->key,sizeof item->key,"%.*s",(int)(sizeof item->key-1),parsed[i].url);
  snprintf(item->title,sizeof item->title,"%.191s",parsed[i].name);
  snprintf(item->subtitle,sizeof item->subtitle,"%.127s",parsed[i].group);
  item->flags=!strcmp(parsed[i].url,cfg.radio)?1U:0U;
  if(music_key_ok(item))catalog.count++;
 }
 catalog.total=catalog.count;
 if(music_catalog_write(&catalog)){spotify_message("Radio catalog could not be published.");return -1;}
 spotify_message(from_remote?"Radio M3U fetched from Radio Browser.":"Curated radio stations ready.");
 return 0;
}
static int music_native_execute(void){
 if(music_job.listing){
  if(!strncmp(music_job.kind,"radio_",6))return music_radio_list();
  return music_job.cast?music_cast_list():music_spotify_list();
 }
 if(!music_job.cast)return music_spotify_command();
 if(!strcmp(music_job.action,"music_select"))return 0;
 const char *action=!strcmp(music_job.action,"cast_mp3")||!strcmp(music_job.action,"cast_radio")||!strcmp(music_job.action,"music_play_cast")?"load":
  !strcmp(music_job.action,"cast_play")?"play":!strcmp(music_job.action,"cast_pause")?"pause":
  !strcmp(music_job.action,"cast_volume")?"volume":"stop";
 int volume=!strcmp(action,"volume")?music_job.value:cfg.cast_music_volume;
 int live=!strcmp(music_job.action,"cast_radio")||!strcmp(music_job.action,"music_play_cast");
 char rtitle[128]="PD10 Radio",rsub[128]="Internet Radio";
 if(live){
  if(music_job.item.title[0]){
   snprintf(rtitle,sizeof rtitle,"%.127s",music_job.item.title);
   if(music_job.item.subtitle[0])snprintf(rsub,sizeof rsub,"%.127s",music_job.item.subtitle);
  }else{
   char rbuf[384];
   if(read_bounded(run_dir,"radio-current.txt",rbuf,sizeof rbuf)>0){
    char *nl=strchr(rbuf,'\n');if(nl){*nl=0;if(rbuf[0])snprintf(rtitle,sizeof rtitle,"%.127s",rbuf);}
   }
  }
 }
 int rc=cast_cmd_meta(action,music_job.media,volume,0,live,live?rtitle:"PD10 MP3",live?rsub:"Local Library",NULL);
 atomic(run_dir,"cast-status.txt",rc?"CAST command failed\n":"CAST command acknowledged\n");
 spotify_message(rc?"Google Cast command failed; check the selected receiver.":"Google Cast command acknowledged; audibility unverified.");return rc;
}
static int music_native_finish(int success){
 if(!music_job.active)return success;
 if(success&&music_job.listing){
  struct music_catalog *catalog=malloc(sizeof *catalog);
  if(!catalog||!music_catalog_read(catalog,music_job.id)){success=0;spotify_message("Music catalog readback failed; refresh to retry.");}
  else music_catalog_current=*catalog;free(catalog);
 }
 if(success&&(music_job.save_device||music_job.save_cast||music_job.save_uri||!strcmp(music_job.action,"cast_volume")||(!strcmp(music_job.action,"music_play")&&!strcmp(music_job.item.type,"radio")))){
  struct config previous=cfg;
  if(music_job.save_device)snprintf(cfg.spotify_device,sizeof cfg.spotify_device,"%.128s",music_job.item.key);
  if(music_job.save_cast)snprintf(cfg.cast,sizeof cfg.cast,"%.15s",music_job.item.key);
  if(music_job.save_uri)snprintf(cfg.spotify_uri,sizeof cfg.spotify_uri,"%s",music_job.item.key);
  if(!strcmp(music_job.action,"music_play")&&!strcmp(music_job.item.type,"radio"))snprintf(cfg.radio,sizeof cfg.radio,"%s",music_job.item.key);
  if(!strcmp(music_job.action,"cast_volume"))cfg.cast_music_volume=music_job.value;
  int saved=config_save();
  if(saved){
   if(saved==-1)cfg=previous;success=0;
   spotify_message(saved==-1?"Music command acknowledged, but settings could not be saved.":"Music settings written, but storage sync failed; durability is uncertain.");
  }else{
   if(music_job.save_device){snprintf(music_spotify_name,sizeof music_spotify_name,"%s",music_job.item.title);music_spotify_volume=-1;music_supports_volume=(music_job.item.flags&4)!=0;snprintf(music_volume_device,sizeof music_volume_device,"%s",cfg.spotify_device);}
   if(music_job.save_cast)snprintf(music_cast_name,sizeof music_cast_name,"%s",music_job.item.title);
  }
 }
 if(success&&!strcmp(music_job.action,"spotify_volume"))music_spotify_volume=music_job.value;
 music_player_import();
 if(music_selection()){success=0;spotify_message("Music selection status could not be published.");}
 return success;
}
static void music_native_clear(void){
 const char *files[]={"music-catalog.txt","music-player.txt","spotify-playback.txt","spotify-devices.txt","spotify-playlists.txt","spotify-saved.txt","spotify-search.txt"};
 char p[PATH_MAX];for(size_t i=0;i<sizeof files/sizeof *files;i++)if(path(p,sizeof p,run_dir,files[i]))unlink(p);
 memset(&music_catalog_current,0,sizeof music_catalog_current);music_spotify_name[0]=music_volume_device[0]=0;music_spotify_volume=music_supports_volume=-1;
 (void)music_selection();
}
static int music_reference(const char *arg,int page,struct music_request *job){
 char generation[33],number_text[16];int used=0,index;
 if(sscanf(arg,"%32[^:]:%15s%n",generation,number_text,&used)!=2||arg[used]||
    !music_word(generation,32)||strcmp(generation,music_catalog_current.generation)||
    !number(number_text,0,page?100000:MUSIC_ROWS-1,&index))return 0;
 if(page){
  int step=!strcmp(music_catalog_current.kind,"devices")?MUSIC_ROWS:10;
  if(index!=music_catalog_current.next&&index!=music_catalog_current.offset&&index!=music_catalog_current.offset-step&&index!=0)return 0;
  if(!strcmp(music_catalog_current.kind,"cast"))return 0;
  job->listing=1;job->offset=index;snprintf(job->kind,sizeof job->kind,"%s",music_catalog_current.kind);
  snprintf(job->context,sizeof job->context,"%s",music_catalog_current.context);return 1;
 }
 if(index>=music_catalog_current.count)return 0;job->item=music_catalog_current.rows[index];
 snprintf(job->context,sizeof job->context,"%s",music_catalog_current.context);return music_key_ok(&job->item);
}
static int music_prepare(struct music_request *job,const char *action,const char *arg){
 snprintf(job->action,sizeof job->action,"%s",action);
 if(!strcmp(action,"spotify_devices")||!strcmp(action,"cast_devices")){
  if(strcmp(arg,"-"))return 0;job->listing=1;job->cast=!strcmp(action,"cast_devices");
  strcpy(job->kind,job->cast?"cast":"devices");return 1;
 }
 if(!strcmp(action,"radio_presets")||!strcmp(action,"radio_pl")||!strcmp(action,"radio_top")){
  if(strcmp(arg,"-"))return 0;job->listing=1;job->cast=1;
  snprintf(job->kind,sizeof job->kind,"%s",action);return 1;
 }
 if(!strcmp(action,"radio_play_local")||!strcmp(action,"radio_stop_local")){
  if(strcmp(arg,"-"))return 0;job->cast=1;job->playback=!strcmp(action,"radio_play_local");return 1;
 }
 if(!strcmp(action,"local_volume")){
  job->cast=1;job->playback=0;return number(arg,0,100,&job->value);
 }
 if(!strcmp(action,"cast_select")){
  if(!local_ip(arg))return 0;
  job->cast=1;job->save_cast=1;
  strcpy(job->item.type,"cast");
  snprintf(job->item.key,sizeof job->item.key,"%.15s",arg);
  snprintf(job->item.title,sizeof job->item.title,"%.15s",arg);
  return 1;
 }
 if(!strcmp(action,"spotify_playlists")||!strcmp(action,"spotify_saved")){
  if(!number(arg,0,100000,&job->offset))return 0;job->listing=1;
  strcpy(job->kind,!strcmp(action,"spotify_playlists")?"playlists":"saved");return 1;
 }
 if(!strcmp(action,"spotify_search")){
  char type[16],query[257];int used=0;
  if(sscanf(arg,"%15[^:]:%256s%n",type,query,&used)!=2||arg[used]||
     (strcmp(type,"track")&&strcmp(type,"album")&&strcmp(type,"artist"))||
     !music_unhex(query,job->context,129)||!job->context[0])return 0;
  snprintf(job->kind,sizeof job->kind,"search_%s",type);job->listing=1;return 1;
 }
 if(!strcmp(action,"music_page"))return music_reference(arg,1,job);
 if(!strcmp(action,"music_open")||!strcmp(action,"music_select")||!strcmp(action,"music_play")||!strcmp(action,"music_play_cast")){
  if(!music_reference(arg,0,job))return 0;
  if(job->item.flags&2)return 0;
  if(!strcmp(action,"music_open")){
   if(!strcmp(job->item.type,"playlist"))strcpy(job->kind,"playlist_tracks");
   else if(!strcmp(job->item.type,"album"))strcpy(job->kind,"album_tracks");
   else if(!strcmp(job->item.type,"artist"))strcpy(job->kind,"artist_albums");else return 0;
   strcpy(job->context,job->item.key);job->listing=1;return 1;
  }
  job->playback=1;
  if(!strcmp(action,"music_select")){
   if(!strcmp(job->item.type,"device"))job->save_device=1;
   else if(!strcmp(job->item.type,"cast")&&local_ip(job->item.key))job->cast=job->save_cast=1;else return 0;
  }else if(!strcmp(action,"music_play_cast")){
   if(!strcmp(job->item.type,"radio")&&radio_url_ok(job->item.key)){job->cast=1;return 1;}
   return 0;
  }else{
   if(!strcmp(job->item.type,"radio")){job->cast=1;return radio_url_ok(job->item.key);}
   if(!music_resource(job->item.key,job->item.type))return 0;job->save_uri=1;
  }
  return 1;
 }
 if(!strcmp(action,"spotify_volume")||!strcmp(action,"cast_volume")){
  job->cast=!strcmp(action,"cast_volume");job->playback=1;return number(arg,0,job->cast?70:100,&job->value);
 }
 if(strcmp(arg,"-"))return 0;
 const char *allowed[]={"spotify_play","spotify_pause","spotify_next","spotify_previous","spotify_state",
  "cast_mp3","cast_radio","cast_play","cast_pause","cast_stop"};
 for(size_t i=0;i<sizeof allowed/sizeof *allowed;i++)if(!strcmp(action,allowed[i])){
  job->playback=strcmp(action,"spotify_state")!=0;job->cast=!strncmp(action,"cast_",5);return 1;
 }
 return 0;
}
static void music_native_request(char *text,int listener){
 char id[33],action[24],arg[300];int used=0;
 if(sscanf(text,"PD10MUSIC 2 %32s %23s %299s%n",id,action,arg,&used)!=3||text[used]||
    !music_word(id,32)||!music_word(action,23)){
  music_message("Invalid music request format.\n");return;
 }
 struct music_request job={0};snprintf(job.id,sizeof job.id,"%s",id);
 if(!music_prepare(&job,action,arg)){
  music_message("Invalid music selection, stale list or unavailable item. Refresh the list.\n");music_response(id,"FAILED");return;
 }
 const char *error=NULL;
 if(spotify_job>0)error="Music service busy; wait for its result and tap again.\n";
 else if(alarm_active&&job.playback)error="Alarm has priority; dismiss it before changing playback.\n";
 else if(!myip[0]&&strncmp(job.kind,"radio_presets",13))error="Connect Wi-Fi before using network music.\n";
 else if(!job.cast){
  struct spotify_tokens token={0};int linked=cfg.spotify_client[0]&&spotify_token_load(&token)&&!strcmp(token.client,cfg.spotify_client);memset(&token,0,sizeof token);
  if(!linked)error="Authorize Spotify in the web panel first; playback then works from the tablet.\n";
  else {
   char retry[48];if(music_private_read("spotify-retry-after.txt",retry,sizeof retry)>0){
    char *end;errno=0;long long until=strtoll(retry,&end,10),now=(long long)mono_time();
    if(!errno&&end!=retry&&!strcmp(end,"\n")&&until>now&&until-now<=86400)
     error="Spotify rate limited this app; wait for its Retry-After interval before retrying.\n";
   }
  }
 }
 if(error){music_message(error);music_response(id,"FAILED");return;}
 if(!strcmp(action,"local_volume")){
  cfg.local_volume=job.value;
  local_volume_publish();
  (void)config_save();
  (void)music_selection();
  char vmsg[64];snprintf(vmsg,sizeof vmsg,"Głośność głośnika PD10: %d%%\n",cfg.local_volume);
  music_message(vmsg);
  music_response(id,"DONE");
  return;
 }
 if(!strcmp(action,"cast_select")){
  snprintf(cfg.cast,sizeof cfg.cast,"%.15s",job.item.key);
  char cname[192]="";
  char dtxt[4096];
  if(read_bounded(run_dir,"cast-devices.txt",dtxt,sizeof dtxt)>0){
   char *sv=NULL;
   for(char *row=strtok_r(dtxt,"\n",&sv);row;row=strtok_r(NULL,"\n",&sv)){
    char *sp=strchr(row,' ');
    if(!sp)continue;
    *sp++=0;
    if(!strcmp(row,cfg.cast)&&*sp){
     const char *sfx="._googlecast._tcp.local";char *end=strstr(sp,sfx);if(end)*end=0;
     snprintf(cname,sizeof cname,"%.191s",sp);
     break;
    }
   }
  }
  snprintf(music_cast_name,sizeof music_cast_name,"%s",cname[0]?cname:cfg.cast);
  (void)config_save();
  (void)music_selection();
  music_message("Wybrano odbiornik Google Cast.\n");
  music_response(id,"DONE");
  return;
 }
 if(!strcmp(action,"radio_stop_local")){
  radio_local_stop();
  music_message("Local radio stopped.\n");
  music_response(id,"DONE");
  return;
 }
 if(!strcmp(action,"radio_play_local")){
  if(alarm_active){music_message("Alarm has priority; dismiss it first.\n");music_response(id,"FAILED");return;}
  if(!myip[0]){music_message("Connect Wi-Fi before playing internet radio.\n");music_response(id,"FAILED");return;}
  if(!radio_url_ok(cfg.radio)){music_message("Select a radio station first.\n");music_response(id,"FAILED");return;}
  int rc=radio_local_start(listener,cfg.radio,cfg.local_volume);
  music_message(rc?"Could not start local radio stream.\n":"Radio playing on PD10 speaker.\n");
  music_response(id,rc?"FAILED":"DONE");
  return;
 }
 /* Start local internet radio directly in the parent so nano-net owns
  * radio_local_job for STOP, station switching, Cast switch, and alarm preemption. */
 if(!strcmp(action,"music_play")&&!strcmp(job.item.type,"radio")){
  char info[640];
  snprintf(info,sizeof info,"%.191s\n%.127s\n%.191s\n",job.item.title,job.item.subtitle,job.item.key);
  (void)atomic(run_dir,"radio-current.txt",info);
  snprintf(cfg.radio,sizeof cfg.radio,"%s",job.item.key);
  (void)config_save();
  int rc=radio_local_start(listener,cfg.radio,cfg.local_volume);
  music_message(rc?"Could not start local radio stream.\n":"Radio playing on PD10 speaker.\n");
  spotify_message(rc?"Could not start local radio stream.":"Radio playing on PD10 speaker.");
  music_response(id,rc?"FAILED":"DONE");
  return;
 }
 if(!strcmp(action,"music_play_cast")&&!strcmp(job.item.type,"radio")){
  char info[640];
  snprintf(info,sizeof info,"%.191s\n%.127s\n%.191s\n",job.item.title,job.item.subtitle,job.item.key);
  (void)atomic(run_dir,"radio-current.txt",info);
  snprintf(cfg.radio,sizeof cfg.radio,"%s",job.item.key);
  (void)config_save();
  snprintf(job.media,sizeof job.media,"%s",job.item.key);
 }
 if(job.cast&&job.playback&&!job.save_cast){
  if(!local_ip(cfg.cast)||!cfg.cast[0]){music_message("Choose a Google Cast receiver on this Wi-Fi first.\n");music_response(id,"FAILED");return;}
  if(cast_job>0){music_message("Google Cast busy; wait for its result.\n");music_response(id,"FAILED");return;}
  if(!strcmp(action,"cast_radio")||!strcmp(action,"music_play_cast"))radio_local_stop();
  if(!strcmp(action,"cast_mp3")){
   unsigned char random[16];if(random_bytes(random,sizeof random)){music_message("Cast request could not be prepared.\n");music_response(id,"FAILED");return;}
   hex(media_token,random,sizeof random);served_track=cfg.track;
  }
  if((!strcmp(action,"cast_mp3")||!strcmp(action,"cast_radio"))&&!media_url(job.media,sizeof job.media,!strcmp(action,"cast_radio"))){
   music_message("Cast source is not ready: select a cached SD MP3 or configured radio.\n");music_response(id,"FAILED");return;
  }
 }
 char player[PATH_MAX];if(path(player,sizeof player,run_dir,"music-player.txt"))unlink(player);
 job.active=1;music_job=job;
 if(music_response(id,"RUNNING")||spotify_start_worker(listener,"native_music",NULL)){
  music_message("Music request could not start.\n");music_response(id,"FAILED");memset(&music_job,0,sizeof music_job);
 }
}
static void music_native_cancel(const char *message){
 if(!music_job.active||spotify_job<=0)return;
 kill(spotify_job,SIGKILL);while(waitpid(spotify_job,NULL,0)<0&&errno==EINTR){}spotify_job=0;
 music_message(message);spotify_message(message);
 music_response(music_job.id,"FAILED");memset(&music_job,0,sizeof music_job);atomic(run_dir,"spotify-worker.txt","FAILED\n");
}
static void music_alarm_preempt(void){
 radio_local_stop();
 if(music_job.playback)music_native_cancel("Music request stopped: alarm has priority.\n");
}
#endif
