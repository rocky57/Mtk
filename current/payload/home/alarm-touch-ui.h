/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef NANO_ALARM_TOUCH_UI_H
#define NANO_ALARM_TOUCH_UI_H
static int alarm_settings_screen,alarm_settings_loaded,alarm_settings_dirty,alarm_settings_pending;
static unsigned long long alarm_settings_generation;
static unsigned alarm_settings_serial;
static int alarm_enabled,alarm_hour=6,alarm_minute=30,alarm_days=62,alarm_source=2,alarm_volume=25;
static int alarm_base_enabled,alarm_base_hour=6,alarm_base_minute=30,alarm_base_days=62,alarm_base_source=2,alarm_base_volume=25;
static int alarm_home_loaded,alarm_home_enabled,alarm_home_hour=6,alarm_home_minute=30,alarm_home_days=62;
static time_t alarm_settings_deadline;
static char alarm_settings_id[40],alarm_settings_status[128]="Odczyt ustawień budzika...";
static const char *alarm_days_label[]={"NIEDZ","PON","WT","ŚR","CZW","PT","SOB"};
static const char *alarm_sources[]={"Cast MP3 + lokalny","Cast radio + lokalny","Lokalny ton","Lokalny MP3 z SD"};

static int alarm_parse_snapshot(unsigned long long *generation,int *enabled,int *hour,int *minute,int *days,int *source,int *volume){
 char body[160];int end=0;
 if(!music_read("alarm-settings.txt",body,sizeof body,NULL))return 0;
 int fields=sscanf(body,"PD10ALARM 1 %llu %d %d %d %d %d %d %n",
  generation,enabled,hour,minute,days,source,volume,&end);
 if(fields!=7||strspn(body+end,"\r\n")!=strlen(body+end)||!*generation||
  (*enabled!=0&&*enabled!=1)||*hour<0||*hour>23||*minute<0||*minute>59||
  *days<1||*days>127||*source<0||*source>3||*volume<1||*volume>70)return 0;
 return 1;
}
static int alarm_home_refresh(void){
 unsigned long long generation;int enabled,hour,minute,days,source,volume;
 if(!alarm_parse_snapshot(&generation,&enabled,&hour,&minute,&days,&source,&volume))return 0;
 int changed=!alarm_home_loaded||alarm_home_enabled!=enabled||alarm_home_hour!=hour||
  alarm_home_minute!=minute||alarm_home_days!=days;
 alarm_home_loaded=1;alarm_home_enabled=enabled;alarm_home_hour=hour;
 alarm_home_minute=minute;alarm_home_days=days;
 return changed;
}
static int alarm_home_active(void){return alarm_home_loaded&&alarm_home_enabled;}
static int alarm_home_badge(char *out,size_t cap,int snoozed){
 if(!out||!cap)return 0;
 out[0]=0;
 if(!alarm_home_active())return 0;
 unsigned hh=(unsigned)alarm_home_hour%24U,mm=(unsigned)alarm_home_minute%60U;
 if(snoozed){snprintf(out,cap,"BUDZIK %02u:%02u (DRZEMKA)",hh,mm);return 1;}
 if(alarm_home_days==127){snprintf(out,cap,"BUDZIK %02u:%02u (CODZIENNIE)",hh,mm);return 1;}
 if(alarm_home_days==62){snprintf(out,cap,"BUDZIK %02u:%02u (PN-PT)",hh,mm);return 1;}
 if(alarm_home_days==65){snprintf(out,cap,"BUDZIK %02u:%02u (WEEKEND)",hh,mm);return 1;}
 static const char *short_days[]={"ND","PN","WT","ŚR","CZ","PT","SB"};
 char dlist[32]="";size_t used=0;
 for(int i=0;i<7;i++){
  if(!(alarm_home_days&(1<<i)))continue;
  int n=snprintf(dlist+used,sizeof dlist-used,"%s%s",used?",":"",short_days[i]);
  if(n>0&&(size_t)n<sizeof dlist-used)used+=(size_t)n;
 }
 snprintf(out,cap,"BUDZIK %02u:%02u (%.31s)",hh,mm,dlist);
 return 1;
}
static int alarm_snapshot_load(void){
 unsigned long long generation;int enabled,hour,minute,days,source,volume;
 if(!alarm_parse_snapshot(&generation,&enabled,&hour,&minute,&days,&source,&volume)){alarm_settings_loaded=0;return 0;}
 alarm_settings_generation=generation;alarm_enabled=enabled;alarm_hour=hour;alarm_minute=minute;
 alarm_days=days;alarm_source=source;alarm_volume=volume;alarm_base_enabled=enabled;alarm_base_hour=hour;
 alarm_base_minute=minute;alarm_base_days=days;alarm_base_source=source;alarm_base_volume=volume;
 alarm_home_loaded=1;alarm_home_enabled=enabled;alarm_home_hour=hour;alarm_home_minute=minute;alarm_home_days=days;
 alarm_settings_loaded=1;return 1;
}
static void alarm_settings_changed(void){
 alarm_settings_dirty=alarm_enabled!=alarm_base_enabled||alarm_hour!=alarm_base_hour||
  alarm_minute!=alarm_base_minute||alarm_days!=alarm_base_days||alarm_source!=alarm_base_source||
  alarm_volume!=alarm_base_volume;
 snprintf(alarm_settings_status,sizeof alarm_settings_status,"%s",
  alarm_settings_dirty?"Niezapisane ustawienia lokalne":"Ustawienia bez zmian");
}
static void alarm_settings_open(void){
 alarm_settings_screen=1;if(alarm_settings_pending)return;alarm_settings_dirty=0;
 snprintf(alarm_settings_status,sizeof alarm_settings_status,"%s",
  alarm_snapshot_load()?"Ustawienia gotowe":"Brak połączenia z usługą budzika");
}
static void alarm_settings_remove_unclaimed(void){
 char body[256],target[PATH_MAX],prefix[64];struct stat st,current;
 if(!music_read("alarm-settings-action",body,sizeof body,&st)||st.st_uid!=geteuid()||
  (st.st_mode&07777)!=0600)return;
 snprintf(prefix,sizeof prefix,"PD10ALARM 1 %s ",alarm_settings_id);
 if(strncmp(body,prefix,strlen(prefix))||!music_path(target,sizeof target,"alarm-settings-action")||
  lstat(target,&current)||current.st_dev!=st.st_dev||current.st_ino!=st.st_ino)return;
 (void)unlink(target);
}
static int alarm_settings_poll(void){
 int changed=alarm_home_refresh();
 if(!alarm_settings_pending)return changed;
 if(music_now()>=alarm_settings_deadline){alarm_settings_remove_unclaimed();alarm_settings_pending=0;snprintf(alarm_settings_status,sizeof alarm_settings_status,
  "Brak odpowiedzi usługi; zmiany pozostają lokalne");return 1;}
 char response[96],expected[64];if(!music_read("alarm-settings-response.txt",response,sizeof response,NULL))return changed;
 snprintf(expected,sizeof expected,"PD10ALARM 1 %s ",alarm_settings_id);
 if(strncmp(response,expected,strlen(expected)))return changed;
 response[strcspn(response,"\r\n")]=0;const char *state=response+strlen(expected);
 alarm_settings_pending=0;
 if(!strcmp(state,"SAVED")){alarm_settings_dirty=0;snprintf(alarm_settings_status,sizeof alarm_settings_status,
  "%s",alarm_snapshot_load()?"Zapisano ustawienia":"Zapisano; odczyt stanu nieudany");}
 else if(!strcmp(state,"UNCERTAIN")){alarm_settings_dirty=0;snprintf(alarm_settings_status,sizeof alarm_settings_status,
  "%s",alarm_snapshot_load()?"Zapisano, trwałość niepewna":"Trwałość zapisu niepewna");}
 else if(!strcmp(state,"STALE")){int loaded=alarm_snapshot_load();if(loaded)alarm_settings_dirty=0;snprintf(alarm_settings_status,sizeof alarm_settings_status,
  "%s",loaded?"Zmiana ustawień; załadowano aktualne":"Ustawienia zmieniły się; odśwież");}
 else snprintf(alarm_settings_status,sizeof alarm_settings_status,"Nie zapisano ustawień budzika");
 return 1;
}
static int alarm_settings_send(void){
 if(!alarm_settings_loaded||alarm_settings_pending||!alarm_settings_dirty)return 0;
 char target[PATH_MAX],temporary[PATH_MAX],body[192];struct stat st;struct timespec now;
 if(!music_path(target,sizeof target,"alarm-settings-action")||
  !music_path(temporary,sizeof temporary,".alarm-settings-action.XXXXXX")||
  !lstat(target,&st)||errno!=ENOENT||clock_gettime(CLOCK_MONOTONIC,&now))return 0;
 int n=snprintf(body,sizeof body,"PD10ALARM 1 alarm_%08x%08x%08x %llu %d %d %d %d %d %d\n",
  (unsigned)now.tv_sec,(unsigned)now.tv_nsec,(unsigned)getpid()^++alarm_settings_serial,
  alarm_settings_generation,alarm_enabled,alarm_hour,alarm_minute,alarm_days,alarm_source,alarm_volume);
 if(n<0||(size_t)n>=sizeof body)return 0;
 int fd=mkstemp(temporary);if(fd<0)return 0;int ok=fchmod(fd,0600)==0;size_t off=0;
 while(ok&&off<(size_t)n){ssize_t z=write(fd,body+off,(size_t)n-off);
  if(z<0&&errno==EINTR)continue;if(z<=0){ok=0;break;}off+=(size_t)z;}
 if(close(fd))ok=0;if(!ok||rename(temporary,target)){unlink(temporary);return 0;}
 char *id=strstr(body,"alarm_");if(!id)return 0;
 size_t id_len=strcspn(id," ");if(id_len>=sizeof alarm_settings_id)return 0;
 memcpy(alarm_settings_id,id,id_len);alarm_settings_id[id_len]=0;
 alarm_settings_pending=1;alarm_settings_deadline=now.tv_sec+15;
 snprintf(alarm_settings_status,sizeof alarm_settings_status,"Zapisuję ustawienia...");
 return 1;
}
static void alarm_settings_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198);
 bento_sub_bg();text(32,20,"Budzik / ustawienia",2,white);
 wifi_button(640,18,196,48,"DATA I CZAS",0,1);
 wifi_button(850,18,142,48,"WRÓĆ",0,2);
 text_wrap_clip(32,78,alarm_settings_status,1,muted,96,2,32,72,992,112);
 wifi_button(32,126,210,52,alarm_enabled?"BUDZIK: WŁĄCZONY":"BUDZIK: WYŁĄCZONY",alarm_enabled,1);
 text(274,147,"GODZINA",1,muted);wifi_button(250,174,68,54,"-",0,2);
 char value[24];snprintf(value,sizeof value,"%02d",alarm_hour);rect(324,174,84,54,rgb(29,48,64));text(344,187,value,2,white);
 wifi_button(414,174,68,54,"+",0,2);text(530,147,"MINUTA",1,muted);wifi_button(506,174,68,54,"-",0,2);
 snprintf(value,sizeof value,"%02d",alarm_minute);rect(580,174,84,54,rgb(29,48,64));text(600,187,value,2,white);
 wifi_button(670,174,68,54,"+",0,2);
 for(int i=0;i<7;i++)wifi_button(32+i*136,260,126,52,alarm_days_label[i],(alarm_days&(1<<i))!=0,1);
 text(32,334,"ŹRÓDŁO DŹWIĘKU",1,muted);wifi_button(32,358,630,56,alarm_sources[alarm_source],0,1);
 wifi_button(680,358,138,56,"POPRZEDNIE",0,1);wifi_button(832,358,160,56,"NASTĘPNE",0,1);
 text(32,434,"GŁOŚNOŚĆ (1-70)",1,muted);wifi_button(250,456,90,52,"-",0,2);
 snprintf(value,sizeof value,"%d",alarm_volume);rect(350,456,120,52,rgb(29,48,64));text(395,468,value,2,white);
 wifi_button(480,456,90,52,"+",0,2);
 wifi_button(32,520,300,52,"ANULUJ",0,1);
 wifi_button(354,520,638,52,alarm_settings_pending?"ZAPIS W TOKU":alarm_settings_dirty?"ZAPISZ USTAWIENIA":"USTAWIENIA ZAPISANE",
  alarm_settings_dirty&&!alarm_settings_pending,1);
}
static void alarm_settings_touch(int x,int y){
 if(hit(x,y,640,18,196,48)){alarm_settings_screen=0;if(!alarm_settings_pending)alarm_settings_dirty=0;clock_open(time(NULL));return;}
 if(hit(x,y,850,18,142,48)){alarm_settings_screen=0;if(!alarm_settings_pending)alarm_settings_dirty=0;return;}
 if(hit(x,y,32,520,300,52)){alarm_settings_screen=0;if(!alarm_settings_pending)alarm_settings_dirty=0;return;}
 if(alarm_settings_pending||!alarm_settings_loaded)return;
 int changed=0;
 if(hit(x,y,32,126,210,52)){alarm_enabled=!alarm_enabled;changed=1;}
 else if(hit(x,y,250,174,68,54)){alarm_hour=(alarm_hour+23)%24;changed=1;}
 else if(hit(x,y,414,174,68,54)){alarm_hour=(alarm_hour+1)%24;changed=1;}
 else if(hit(x,y,506,174,68,54)){alarm_minute=(alarm_minute+59)%60;changed=1;}
 else if(hit(x,y,670,174,68,54)){alarm_minute=(alarm_minute+1)%60;changed=1;}
 else if(y>=260&&y<312&&x>=32&&x<32+7*136&&(x-32)%136<126){int day=(x-32)/136;int next=alarm_days^(1<<day);if(next){alarm_days=next;changed=1;}else snprintf(alarm_settings_status,sizeof alarm_settings_status,"Wybierz co najmniej jeden dzień");}
 else if(hit(x,y,680,358,138,56)){alarm_source=(alarm_source+3)%4;changed=1;}
 else if(hit(x,y,832,358,160,56)){alarm_source=(alarm_source+1)%4;changed=1;}
 else if(hit(x,y,250,456,90,52)){if(alarm_volume>1){alarm_volume--;changed=1;}}
 else if(hit(x,y,480,456,90,52)){if(alarm_volume<70){alarm_volume++;changed=1;}}
 else if(hit(x,y,354,520,638,52)){if(!alarm_settings_send())snprintf(alarm_settings_status,sizeof alarm_settings_status,"Nie można wysłać ustawień");return;}
 if(changed)alarm_settings_changed();
}
#endif
