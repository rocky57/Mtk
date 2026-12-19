/* SPDX-License-Identifier: GPL-2.0-only */
/* Native touchscreen UI for Samba/SMB network log upload settings.
 * Communicates with nano-net via private 0600 mailbox /run/pd10/smb-settings-action
 * and never logs or persists SMB passwords in UI status or snapshots. */
#ifndef NANO_SMB_LOG_UI_H
#define NANO_SMB_LOG_UI_H

#define SMB_UI_DEFAULT_SHARE "\\\\pliki.local\\Dane\\PD10\\Logs"

static int smb_log_screen,smb_ui_loaded,smb_ui_dirty,smb_ui_pending,smb_ui_pending_upload;
static int smb_ui_edit,smb_field,smb_keys,smb_reveal;
static unsigned long long smb_ui_generation;
static unsigned smb_ui_serial;
static int smb_ui_enabled=1,smb_ui_base_enabled=1,smb_ui_has_pass=0;
/* smb_pass_mode: 0=keep existing, 1=save new smb_ui_pass, 2=clear saved password */
static int smb_pass_mode=0;
static char smb_ui_share[256]=SMB_UI_DEFAULT_SHARE,smb_ui_base_share[256]=SMB_UI_DEFAULT_SHARE;
static char smb_ui_user[65]="",smb_ui_base_user[65]="";
static char smb_ui_pass[129]="";
static char smb_edit_share[256]="",smb_edit_user[65]="",smb_edit_pass[129]="";
static time_t smb_ui_deadline;
static char smb_ui_id[40],smb_ui_status[128]="Odczyt ustawień logów SMB...";
static char smb_live_status[256]="SMB LOGS IDLE: waiting for service";

static void smb_ui_clear_secrets(void){
 wifi_clear(smb_ui_pass,sizeof smb_ui_pass);
 wifi_clear(smb_edit_pass,sizeof smb_edit_pass);
 smb_reveal=0;
}
static int smb_ui_snapshot_load(void){
 char body[512];unsigned long long generation=0;int enabled=0,has_pass=0,end=0;
 if(!music_read("smb-settings.txt",body,sizeof body,NULL)){smb_ui_loaded=0;return 0;}
 char *nl1=strchr(body,'\n');
 if(!nl1){smb_ui_loaded=0;return 0;}
 *nl1=0;
 if(sscanf(body,"PD10SMB 2 %llu %d %d%n",&generation,&enabled,&has_pass,&end)!=3||body[end]||
  !generation||(enabled!=0&&enabled!=1)||(has_pass!=0&&has_pass!=1)){smb_ui_loaded=0;return 0;}
 char *share=nl1+1;
 char *nl2=strchr(share,'\n');
 if(!nl2){smb_ui_loaded=0;return 0;}
 *nl2=0;
 char *user=nl2+1;
 char *nl3=strchr(user,'\n');
 if(nl3){if(nl3[1]){smb_ui_loaded=0;return 0;}*nl3=0;}
 size_t slen=strlen(share),ulen=strlen(user);
 if(slen>=sizeof smb_ui_share||ulen>=sizeof smb_ui_user){smb_ui_loaded=0;return 0;}
 smb_ui_generation=generation;
 smb_ui_enabled=smb_ui_base_enabled=enabled;
 smb_ui_has_pass=has_pass;
 memcpy(smb_ui_share,share,slen+1);
 memcpy(smb_ui_base_share,share,slen+1);
 memcpy(smb_ui_user,user,ulen+1);
 memcpy(smb_ui_base_user,user,ulen+1);
 smb_pass_mode=0;
 smb_ui_clear_secrets();
 smb_ui_loaded=1;
 return 1;
}
static void smb_ui_changed(void){
 smb_ui_dirty=smb_ui_enabled!=smb_ui_base_enabled||
  strcmp(smb_ui_share,smb_ui_base_share)!=0||
  strcmp(smb_ui_user,smb_ui_base_user)!=0||
  smb_pass_mode!=0;
 snprintf(smb_ui_status,sizeof smb_ui_status,"%s",
  smb_ui_dirty?"Niezapisane ustawienia SMB":"Ustawienia SMB bez zmian");
}
static void smb_log_open(void){
 smb_log_screen=1;smb_ui_edit=0;smb_keys=0;smb_reveal=0;
 if(smb_ui_pending)return;
 smb_ui_dirty=0;smb_pass_mode=0;smb_ui_clear_secrets();
 snprintf(smb_ui_status,sizeof smb_ui_status,"%s",
  smb_ui_snapshot_load()?"Ustawienia SMB gotowe":"Brak połączenia z usługą nano-net");
}
static void smb_log_close(void){
 smb_log_screen=0;smb_ui_edit=0;smb_keys=0;
 if(!smb_ui_pending){smb_ui_dirty=0;smb_pass_mode=0;smb_ui_clear_secrets();}
 else {wifi_clear(smb_edit_pass,sizeof smb_edit_pass);smb_reveal=0;}
}
static void smb_ui_remove_unclaimed(void){
 char body[768],target[PATH_MAX],prefix[64];struct stat st,current;
 if(!music_read("smb-settings-action",body,sizeof body,&st)||st.st_uid!=geteuid()||
  (st.st_mode&07777)!=0600){wifi_clear(body,sizeof body);return;}
 snprintf(prefix,sizeof prefix,"PD10SMB 2 %.39s ",smb_ui_id);
 int match=!strncmp(body,prefix,strlen(prefix));
 wifi_clear(body,sizeof body);
 if(!match||!music_path(target,sizeof target,"smb-settings-action")||
  lstat(target,&current)||current.st_dev!=st.st_dev||current.st_ino!=st.st_ino)return;
 (void)unlink(target);
}
static int smb_ui_poll(void){
 int changed=0;
 char live[256]="";
 if(music_read("smb-log-status.txt",live,sizeof live,NULL)){
  live[strcspn(live,"\r\n")]=0;
  if(live[0]&&strcmp(live,smb_live_status)){snprintf(smb_live_status,sizeof smb_live_status,"%s",live);changed=1;}
 }
 if(smb_log_screen&&!smb_ui_loaded&&!smb_ui_pending&&smb_ui_snapshot_load()){
  snprintf(smb_ui_status,sizeof smb_ui_status,"Ustawienia SMB gotowe");
  changed=1;
 }
 if(!smb_ui_pending)return changed;
 if(music_now()>=smb_ui_deadline){
  smb_ui_remove_unclaimed();smb_ui_pending=0;smb_ui_pending_upload=0;
  snprintf(smb_ui_status,sizeof smb_ui_status,"Brak odpowiedzi usługi; zmiany pozostają lokalne");
  return 1;
 }
 char response[96],expected[64];
 if(!music_read("smb-settings-response.txt",response,sizeof response,NULL))return changed;
 snprintf(expected,sizeof expected,"PD10SMB 2 %.39s ",smb_ui_id);
 if(strncmp(response,expected,strlen(expected)))return changed;
 response[strcspn(response,"\r\n")]=0;
 const char *state=response+strlen(expected);
 int was_upload=smb_ui_pending_upload;
 smb_ui_pending=0;smb_ui_pending_upload=0;
 if(was_upload){
  if(!strcmp(state,"QUEUED"))snprintf(smb_ui_status,sizeof smb_ui_status,"Uruchomiono wysyłkę logów na udział SMB...");
  else if(!strcmp(state,"OFFLINE"))snprintf(smb_ui_status,sizeof smb_ui_status,"Brak Wi-Fi; logi wyślą się po połączeniu");
  else if(!strcmp(state,"BUSY"))snprintf(smb_ui_status,sizeof smb_ui_status,"Wysyłka logów już trwa...");
  else snprintf(smb_ui_status,sizeof smb_ui_status,"Nie udało się uruchomić wysyłki SMB");
  return 1;
 }
 if(!strcmp(state,"SAVED")){
  smb_ui_dirty=0;smb_pass_mode=0;smb_ui_clear_secrets();
  snprintf(smb_ui_status,sizeof smb_ui_status,"%s",
   smb_ui_snapshot_load()?"Zapisano ustawienia SMB":"Zapisano; odczyt stanu nieudany");
 }else if(!strcmp(state,"UNCERTAIN")){
  smb_ui_dirty=0;smb_pass_mode=0;smb_ui_clear_secrets();
  snprintf(smb_ui_status,sizeof smb_ui_status,"%s",
   smb_ui_snapshot_load()?"Zapisano SMB, trwałość niepewna":"Trwałość zapisu SMB niepewna");
 }else if(!strcmp(state,"STALE")){
  int loaded=smb_ui_snapshot_load();if(loaded)smb_ui_dirty=0;
  snprintf(smb_ui_status,sizeof smb_ui_status,"%s",
   loaded?"Zmiana ustawień; załadowano aktualne":"Ustawienia zmieniły się; odśwież");
 }else{
  snprintf(smb_ui_status,sizeof smb_ui_status,"Nieprawidłowy udział SMB lub błąd zapisu");
 }
 return 1;
}
static int smb_ui_write_mailbox(const char *body,size_t len,const char *id,int is_upload){
 char target[PATH_MAX],temporary[PATH_MAX];struct stat st;
 if(!music_path(target,sizeof target,"smb-settings-action")||
  !music_path(temporary,sizeof temporary,".smb-settings-action.XXXXXX")||
  !lstat(target,&st)||errno!=ENOENT)return 0;
 int fd=mkstemp(temporary);if(fd<0)return 0;
 int ok=fchmod(fd,0600)==0;size_t off=0;
 while(ok&&off<len){
  ssize_t z=write(fd,body+off,len-off);
  if(z<0&&errno==EINTR)continue;
  if(z<=0){ok=0;break;}
  off+=(size_t)z;
 }
 if(close(fd))ok=0;
 if(!ok||rename(temporary,target)){unlink(temporary);return 0;}
 snprintf(smb_ui_id,sizeof smb_ui_id,"%s",id);
 smb_ui_pending=1;smb_ui_pending_upload=is_upload;smb_ui_deadline=music_now()+15;
 return 1;
}
static int smb_ui_send_save(void){
 if(!smb_ui_loaded||smb_ui_pending||!smb_ui_dirty)return 0;
 struct timespec now;
 if(clock_gettime(CLOCK_MONOTONIC,&now))return 0;
 char id[40],body[768];
 snprintf(id,sizeof id,"smb_%08x%08x%08x",(unsigned)now.tv_sec,(unsigned)now.tv_nsec,(unsigned)getpid()^++smb_ui_serial);
 const char *pass_field=smb_pass_mode==1?smb_ui_pass:"";
 int n=snprintf(body,sizeof body,"PD10SMB 2 %.39s SAVE %llu %d %d\n%.255s\n%.64s\n%.128s\n",
  id,smb_ui_generation,smb_ui_enabled,smb_pass_mode,smb_ui_share,smb_ui_user,pass_field);
 int ok=n>0&&(size_t)n<sizeof body&&smb_ui_write_mailbox(body,(size_t)n,id,0);
 wifi_clear(body,sizeof body);
 if(ok)snprintf(smb_ui_status,sizeof smb_ui_status,"Zapisuję ustawienia SMB...");
 return ok;
}
static int smb_ui_send_upload(void){
 if(smb_ui_pending)return 0;
 struct timespec now;
 if(clock_gettime(CLOCK_MONOTONIC,&now))return 0;
 char id[40],body[96];
 snprintf(id,sizeof id,"smbu_%08x%08x%08x",(unsigned)now.tv_sec,(unsigned)now.tv_nsec,(unsigned)getpid()^++smb_ui_serial);
 int n=snprintf(body,sizeof body,"PD10SMB 2 %.39s UPLOAD\n",id);
 int ok=n>0&&(size_t)n<sizeof body&&smb_ui_write_mailbox(body,(size_t)n,id,1);
 if(ok)snprintf(smb_ui_status,sizeof smb_ui_status,"Zlecam natychmiastową wysyłkę logów...");
 return ok;
}
static void smb_ui_open_editor(int focus_field){
 snprintf(smb_edit_share,sizeof smb_edit_share,"%s",smb_ui_share);
 snprintf(smb_edit_user,sizeof smb_edit_user,"%s",smb_ui_user);
 if(smb_pass_mode==1)snprintf(smb_edit_pass,sizeof smb_edit_pass,"%s",smb_ui_pass);
 else wifi_clear(smb_edit_pass,sizeof smb_edit_pass);
 smb_field=(focus_field>=0&&focus_field<=2)?focus_field:0;
 smb_keys=0;smb_reveal=0;smb_ui_edit=1;
}
static void smb_ui_keyboard_render(void){
 uint16_t white=rgb(231,241,247),bg=rgb(37,60,78);
 for(int row=0;row<4;row++){
  const char *keys=key_rows[smb_keys][row];int n=(int)strlen(keys),start=(W-88*n)/2;
  for(int i=0;i<n;i++){int x=start+i*88,y=310+row*46;char s[2]={keys[i],0};rect(x,y,82,41,bg);text(x+31,y+4,s,2,white);}
 }
 wifi_button(32,501,138,47,smb_keys==1?"SHIFT ON":"SHIFT",smb_keys==1,1);
 wifi_button(180,501,124,47,smb_keys==2?"ABC":"123 / #",smb_keys==2,1);
 wifi_button(314,501,374,47,"SPACE",0,1);
 wifi_button(698,501,146,47,"BACKSPACE",0,1);
 wifi_button(854,501,138,47,"CLEAR",0,1);
}
static void smb_ui_keyboard_input(int x,int y){
 char *field=smb_field==0?smb_edit_share:smb_field==1?smb_edit_user:smb_edit_pass;
 size_t max=smb_field==0?250:smb_field==1?64:128;
 size_t n=strlen(field);int ch=0;
 if(y>=310&&y<494){
  int row=(y-310)/46;const char *keys=key_rows[smb_keys][row];int len=(int)strlen(keys),start=(W-88*len)/2;
  if(x>=start&&x<start+len*88&&(x-start)%88<82&&(y-310)%46<41)ch=(unsigned char)keys[(x-start)/88];
 }else if(y>=501&&y<548){
  if(x>=32&&x<170){smb_keys=smb_keys==1?0:1;return;}
  if(x>=180&&x<304){smb_keys=smb_keys==2?0:2;return;}
  if(x>=314&&x<688)ch=' ';
  else if(x>=698&&x<844){if(n)field[n-1]=0;return;}
  else if(x>=854&&x<992){wifi_clear(field,max+1);return;}
 }
 if(ch&&n<max){field[n]=(char)ch;field[n+1]=0;if(smb_keys==1)smb_keys=0;}
}
static const char *smb_tail_view(const char *s,size_t max_chars){
 size_t len=strlen(s);
 return len>max_chars?s+(len-max_chars):s;
}
static void smb_log_render(void){
 uint16_t white=rgb(235,246,251),muted=rgb(157,181,198),mint=rgb(120,226,188),warn=rgb(243,181,123),dark=rgb(18,34,48),field=rgb(29,48,64),active_field=rgb(39,77,83);
 rect(0,0,W,H,rgb(13,25,38));
 if(smb_ui_edit){
  rect(0,0,W,72,dark);text(32,18,"Edycja udziału SMB",2,white);
  wifi_button(850,14,142,46,"WRÓĆ",0,2);
  rect(32,82,960,44,smb_field==0?active_field:field);
  char share_line[128];snprintf(share_line,sizeof share_line,"Udział: %.82s",smb_edit_share[0]?smb_tail_view(smb_edit_share,82):"(wpisz np. \\\\pliki.local\\Dane\\PD10\\Logs)");
  text_clip(44,95,share_line,1,smb_edit_share[0]?white:muted,34,82,988,126);
  rect(32,136,468,44,smb_field==1?active_field:field);
  char user_line[96];snprintf(user_line,sizeof user_line,"Użytkownik: %.32s",smb_edit_user[0]?smb_tail_view(smb_edit_user,32):"(Gość)");
  text_clip(44,149,user_line,1,smb_edit_user[0]?white:muted,34,136,496,180);
  rect(516,136,324,44,smb_field==2?active_field:field);
  char mask[129],pass_line[96];size_t pn=strlen(smb_edit_pass);memset(mask,'*',pn);mask[pn]=0;
  snprintf(pass_line,sizeof pass_line,"Hasło: %.22s",pn?(smb_reveal?smb_tail_view(smb_edit_pass,22):smb_tail_view(mask,22)):(smb_ui_has_pass?"(zachowaj zapisane)":"(brak)"));
  text_clip(528,149,pass_line,1,pn?white:muted,518,136,836,180);
  wifi_clear(mask,sizeof mask);wifi_clear(pass_line,sizeof pass_line);
  wifi_button(852,136,140,44,smb_reveal?"UKRYJ":"POKAŻ",smb_reveal,1);
  wifi_button(32,192,180,46,"WSTAW \\\\",0,1);
  wifi_button(224,192,232,46,"DOMYŚLNY UDZIAŁ",0,1);
  wifi_button(468,192,256,46,"ZATWIERDŹ POLA",1,1);
  wifi_button(736,192,256,46,"ANULUJ",0,1);
  text(32,252,smb_field==0?"Aktywne: Udział SMB (użyj 123/# dla \\ oraz :)":smb_field==1?"Aktywne: Użytkownik SMB (puste = Gość)":"Aktywne: Nowe hasło SMB (puste = zachowaj obecne)",1,mint);
  smb_ui_keyboard_render();
  text(32,566,"Po zatwierdzeniu naciśnij ZAPISZ USTAWIENIA SMB na ekranie głównym.",1,muted);
  return;
 }
 rect(0,0,W,76,dark);text(32,20,"Logi sieciowe (Samba / SMB)",2,white);
 wifi_button(850,16,142,46,"WRÓĆ",0,2);
 uint16_t live_color=!strncmp(smb_live_status,"SMB LOGS OK",11)?mint:(!strncmp(smb_live_status,"SMB LOGS ERROR",14)||!strncmp(smb_live_status,"SMB LOGS RETRY",14))?warn:muted;
 text_wrap_clip(32,88,smb_live_status,1,live_color,94,2,32,84,992,134);
 rect(32,144,960,154,dark);
 text(50,156,"UDZIAŁ SMB:",1,mint);
 text_wrap_clip(50,178,smb_ui_share[0]?smb_ui_share:"(nie ustawiono)",1,white,90,2,50,174,974,218);
 char uline[128];snprintf(uline,sizeof uline,"UŻYTKOWNIK: %.64s",smb_ui_user[0]?smb_ui_user:"(Gość / bez logowania)");
 text_clip(50,226,uline,1,white,50,222,506,252);
 const char *pstate=smb_pass_mode==1?"(nowe hasło do zapisu)":smb_pass_mode==2?"(do usunięcia)":smb_ui_has_pass?"(zapisane 0600 w /etc)":"(brak)";
 char pline[64];snprintf(pline,sizeof pline,"HASŁO: %s",pstate);
 text_clip(520,226,pline,1,smb_pass_mode==2?warn:white,520,222,974,252);
 text(50,264,"Wysyła te same logi co na kartę SD (bez haseł i tokenów) do boot-<id>.",1,muted);
 wifi_button(32,314,304,54,smb_ui_enabled?"AUTO-WYSYŁKA: WŁ.":"AUTO-WYSYŁKA: WYŁ.",smb_ui_enabled,1);
 wifi_button(356,314,304,54,"EDYTUJ UDZIAŁ / HASŁO",0,1);
 wifi_button(680,314,312,54,"WYŚLIJ LOGI TERAZ",!smb_ui_pending&&smb_ui_share[0],1);
 wifi_button(32,384,466,52,"DOMYŚLNY: pliki.local\\Dane\\PD10\\Logs",0,1);
 wifi_button(518,384,228,52,"USUŃ HASŁO SMB",smb_pass_mode==2,1);
 wifi_button(766,384,226,52,"ODŚWIEŻ STAN",0,1);
 text_wrap_clip(32,456,smb_ui_status,1,smb_ui_dirty?warn:muted,94,2,32,450,992,504);
 wifi_button(32,516,300,54,"ANULUJ",0,1);
 wifi_button(354,516,638,54,smb_ui_pending?"OPERACJA W TOKU...":smb_ui_dirty?"ZAPISZ USTAWIENIA SMB":"USTAWIENIA ZAPISANE",smb_ui_dirty&&!smb_ui_pending,1);
}
static void smb_log_touch(int x,int y){
 if(smb_ui_edit){
  if(hit(x,y,850,14,142,46)||hit(x,y,736,192,256,46)){
   wifi_clear(smb_edit_pass,sizeof smb_edit_pass);smb_ui_edit=0;smb_keys=0;smb_reveal=0;return;
  }
  if(hit(x,y,32,82,960,44)){smb_field=0;return;}
  if(hit(x,y,32,136,468,44)){smb_field=1;return;}
  if(hit(x,y,516,136,324,44)){smb_field=2;return;}
  if(hit(x,y,852,136,140,44)){smb_reveal=!smb_reveal;return;}
  if(hit(x,y,32,192,180,46)){
   size_t sl=strlen(smb_edit_share);
   if(smb_field==0&&sl+2<sizeof smb_edit_share){smb_edit_share[sl]='\\';smb_edit_share[sl+1]='\\';smb_edit_share[sl+2]=0;}
   return;
  }
  if(hit(x,y,224,192,232,46)){
   snprintf(smb_edit_share,sizeof smb_edit_share,"%s",SMB_UI_DEFAULT_SHARE);smb_field=0;return;
  }
  if(hit(x,y,468,192,256,46)){
   snprintf(smb_ui_share,sizeof smb_ui_share,"%s",smb_edit_share);
   snprintf(smb_ui_user,sizeof smb_ui_user,"%s",smb_edit_user);
   if(smb_edit_pass[0]){snprintf(smb_ui_pass,sizeof smb_ui_pass,"%s",smb_edit_pass);smb_pass_mode=1;}
   wifi_clear(smb_edit_pass,sizeof smb_edit_pass);
   smb_ui_edit=0;smb_keys=0;smb_reveal=0;smb_ui_changed();return;
  }
  smb_ui_keyboard_input(x,y);
  return;
 }
 if(hit(x,y,850,16,142,46)||hit(x,y,32,516,300,54)){smb_log_close();return;}
 if(smb_ui_pending)return;
 if(hit(x,y,766,384,226,52)){
  smb_ui_dirty=0;smb_pass_mode=0;smb_ui_clear_secrets();
  snprintf(smb_ui_status,sizeof smb_ui_status,"%s",smb_ui_snapshot_load()?"Odświeżono ustawienia SMB":"Brak połączenia z usługą nano-net");
  return;
 }
 if(hit(x,y,680,314,312,54)){
  if(smb_ui_dirty){snprintf(smb_ui_status,sizeof smb_ui_status,"Najpierw naciśnij ZAPISZ USTAWIENIA SMB");return;}
  if(!smb_ui_send_upload())snprintf(smb_ui_status,sizeof smb_ui_status,"Nie można zlecić wysyłki SMB");
  return;
 }
 if(!smb_ui_loaded){
  if(smb_ui_snapshot_load())snprintf(smb_ui_status,sizeof smb_ui_status,"Ustawienia SMB gotowe");
  else {snprintf(smb_ui_status,sizeof smb_ui_status,"Czekam na usługę nano-net (naciśnij ODŚWIEŻ STAN)");return;}
 }
 if(hit(x,y,32,148,960,72)){smb_ui_open_editor(0);return;}
 if(hit(x,y,32,220,480,44)){smb_ui_open_editor(1);return;}
 if(hit(x,y,512,220,480,44)){smb_ui_open_editor(2);return;}
 if(hit(x,y,32,314,304,54)){smb_ui_enabled=!smb_ui_enabled;smb_ui_changed();return;}
 if(hit(x,y,356,314,304,54)){smb_ui_open_editor(0);return;}
 if(hit(x,y,32,384,466,52)){snprintf(smb_ui_share,sizeof smb_ui_share,"%s",SMB_UI_DEFAULT_SHARE);smb_ui_changed();return;}
 if(hit(x,y,518,384,228,52)){
  wifi_clear(smb_ui_pass,sizeof smb_ui_pass);
  smb_pass_mode=smb_ui_has_pass?2:0;smb_ui_changed();return;
 }
 if(hit(x,y,354,516,638,54)){
  if(smb_ui_dirty&&!smb_ui_send_save())snprintf(smb_ui_status,sizeof smb_ui_status,"Nie można wysłać żądania zapisu SMB");
 }
}
#endif
