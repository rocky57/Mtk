#!/usr/bin/env python3
"""Exercise the production YouTube worker with fake HTTPS, no network or credentials."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parent
src = (root / "nano-net.c").read_text()
a = src.index("static int yt_oauth_save(")
b = src.index("static void yt_poll_requests(", a)
worker = src[a:b].replace("https_yt_prefix(", "fake_post(").replace("https_get(", "fake_get(")
worker = worker.replace("sleep((unsigned)interval)", "fake_sleep((unsigned)interval)")
mock = r'''
#include <assert.h>
static int scenario, refreshes, players, guests, sleeps, polls;
static const char *video="{\"playabilityStatus\":{\"status\":\"OK\"},"
 "\"streamingData\":{\"formats\":[{\"url\":\"https://cdn.example/demo.mp4\"}]}}";
static const char *login="{\"playabilityStatus\" : { \"status\" : \"LOGIN_REQUIRED\", \"reason\":\"Sign in\" }}";
static const char *reload="{\"playabilityStatus\":{\"status\":\"UNPLAYABLE\",\"reason\":\"The page needs to be reloaded.\"}}";
static void fake_sleep(unsigned delay){assert(delay==(sleeps<2?5U:10U));sleeps++;}
static int fake_get(const char *h,const char *url,char *out,size_t cap){
 (void)h;(void)url;(void)out;(void)cap;return -1;
}
static int fake_post(const char *host,const char *uri,const char *ua,const char *hdr,const char *body,
                     char *out,size_t cap,char *diag,size_t dc){
 (void)ua;
 if(!strcmp(uri,"/tv")){
  assert(!hdr&&!body&&!strcmp(host,"www.youtube.com"));
  if(scenario==8)return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.20260401.02.00\"}");
  return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.1.bad\"}");
 }
 if(!strcmp(uri,"/device/code")){
  assert(!strcmp(host,"oauth2.googleapis.com"));
  return snprintf(out,cap,"{\"device_code\":\"x+y\",\"user_code\":\"ABCD\",\"interval\":5}");
 }
 if(!strcmp(uri,"/token")||!strcmp(uri,"/o/oauth2/token")){
  if(scenario==6){
   assert(strstr(body,"device_code=x%2By"));
   polls++;
   if(polls<3){snprintf(diag,dc,"HTTP 400 (%s)",polls==1?"authorization_pending":"slow_down");return -1;}
   return snprintf(out,cap,"{\"access_token\": \"switched\"}");
  }
  assert(++refreshes==1);
  if(scenario==5)assert(!strcmp(host,"www.youtube.com")&&strstr(body,"\"refresh_token\":\"a+b\""));
  else{
   assert(!strcmp(host,"oauth2.googleapis.com")&&strstr(hdr,"form-urlencoded"));
   assert(strstr(body,"client_id=example")&&strstr(body,"client_secret=s%2Be"));
   assert(strstr(body,"refresh_token=a%2Bb"));
  }
  if(scenario==3){snprintf(diag,dc,"HTTP 400 (invalid_grant)");return -1;}
  return snprintf(out,cap,"{\"access_token\": \"fresh\",\"refresh_token\": \"rotated\"}");
 }
 assert(strstr(uri,"/player?"));
 if(!strstr(hdr,"Authorization:")){
  guests++;
  assert(!strstr(hdr,"fresh")&&!strstr(hdr,"stale"));
  return snprintf(out,cap,"%s",login);
 }
 assert(!strcmp(host,"youtubei.googleapis.com")&&strstr(body,"TVHTML5"));
 players++;
 if(scenario==8){
  if(players==1)return snprintf(out,cap,"%s",reload);
  assert(strstr(hdr,"7.20260401.02.00")&&strstr(body,"7.20260401.02.00"));
  return snprintf(out,cap,"%s",video);
 }
 if(strstr(hdr,"Bearer fresh"))return snprintf(out,cap,"%s",scenario==4?login:video);
 assert(strstr(hdr,"Bearer stale"));
 if(scenario==2||scenario==10){snprintf(diag,dc,"HTTP %d",scenario==2?401:403);return -1;}
 if(scenario==7)return snprintf(out,cap,"{\"playabilityStatus\":{\"status\":\"UNPLAYABLE\",\"reason\":\"Private video\"}}");
 return snprintf(out,cap,"%s",scenario==0?reload:login);
}
'''
tests = r'''
int main(void){
 test_mode=1;
 strcpy(run_dir,".");
 strcpy(yt_oauth_file,"./account");
 for(scenario=0;scenario<11;scenario++){
  refreshes=players=guests=0;
  struct yt_session s={0};
  if(scenario!=5){strcpy(s.client,"example");strcpy(s.secret,"s+e");s.google=1;}
  if(scenario!=1)strcpy(s.access,"stale");
  strcpy(s.refresh,"a+b");
  if(scenario==9){s.access[0]=0;s.refresh[0]=0;}
  assert(!yt_session_store(&s));
  if(scenario==6){
   yt_worker_run("login_start","","");
   alarm(0);
   yt_session_load(&s);
   assert(polls==3&&sleeps==3&&!strcmp(s.access,"switched")&&!s.refresh[0]);
   continue;
  }
  unlink("media-request.txt");
  yt_worker_run("play","S7sN-cFhwuk","");
  char status[512],req[3072];
  assert(read_bounded(".","yt-status.txt",status,sizeof status)>0);
  assert(!strstr(status,"stale")&&!strstr(status,"fresh")&&!strstr(status,"rotated"));
  int rc=read_bounded(".","media-request.txt",req,sizeof req);
  if(scenario==9){
   assert(rc<0&&players==0&&guests>0&&!refreshes&&strstr(status,"LOGIN_REQUIRED"));
  }else if(scenario==3||scenario==4||scenario==7){
   assert(rc<0&&!guests);
   assert(refreshes==(scenario==7?0:1));
   assert(strstr(status,scenario==3?"REVOKED":scenario==4?"TV=LOGIN_REQUIRED":"TV=UNPLAYABLE"));
  }else{
   assert(rc>0&&strstr(req,"play\nyt\nvideo\nhttps://cdn.example/demo.mp4\n"));
   if(scenario==8){assert(players==2&&!refreshes);continue;}
   assert(!guests&&players==(scenario==1?1:2)&&refreshes==1);
   yt_session_load(&s);
   assert(!strcmp(s.access,"fresh")&&!strcmp(s.refresh,"rotated"));
  }
 }
 char buf[64]="unchanged";
 assert(!yt_oauth_json_str("{\"access_token\":\"truncated","access_token",buf,sizeof buf));
 assert(!strcmp(buf,"unchanged"));
 strcpy(yt_oauth_file,"./missing/account");
 struct yt_session s={0};
 memset(s.access,'x',900);s.access[900]=0;
 assert(yt_session_store(&s)==1);
 yt_session_load(&s);
 assert(strlen(s.access)==900);
 struct stat st;assert(!stat("yt-oauth.conf",&st)&&(st.st_mode&0777)==0600);
 puts("PASS: TV reload, LOGIN_REQUIRED, HTTP 401/403, refresh-only, revoked, retry limit, account switch, RAM session, redaction");
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="pd10-yt-session-") as tmp:
    source = Path(tmp) / "test.c"
    source.write_text("#define main network_main\n" + src[:a] + mock + worker + src[b:] + "\n#undef main\n" + tests)
    cc = shlex.split(os.environ.get("CC", "cc"))
    subprocess.run([*cc, "-std=gnu11", "-DNANO_HOST_TEST", "-O1", "-Wno-deprecated-declarations",
                    "-I", str(root), str(source), "-o", "test", "-lssl", "-lcrypto"], cwd=tmp, check=True)
    subprocess.run(["./test"], cwd=tmp, timeout=15, check=True)

# Feed the real UI status poller in an isolated runtime directory.
home = root.parent / "home"
ui = (home / "yt-ui.h").read_text().replace("/run/pd10/", "./")
frontend = (home / "nano-home.c").read_text().replace('#include "yt-ui.h"', ui)
ui_test = r'''
#undef main
#include <assert.h>
static void status_file(const char *text){
 FILE *f=fopen("reply.tmp","w");assert(f);
 assert(fputs(text,f)>=0&&!fclose(f)&&!rename("reply.tmp","yt-status.txt"));
}
int main(void){
 strcpy(yt_query,"S7sN-cFhwuk");
 yt_ui_touch(100,280);
 assert(!mp_active&&yt_play_pending);
 yt_ui_poll_dirty();
 assert(!mp_active&&yt_play_pending);
 status_file("Brak sesji. Wybierz ZALOGUJ\nS7sN-cFhwuk\nTV=LOGIN_REQUIRED\n");
 yt_ui_poll_dirty();
 assert(!mp_active&&!yt_play_pending&&!yt_playing);
 FILE *f=fopen("yt-login.txt","w");assert(f);
 fputs("STATE=OK\n",f);fclose(f);
 yt_ui_touch(600,280);
 assert(yt_login_modal&&!strcmp(yt_login_state,"WAIT"));
 yt_poll_login_file();
 assert(!strcmp(yt_login_state,"WAIT"));
 f=fopen("yt-login.txt","w");assert(f);
 fputs("STATE=WAIT\nCODE=ABCD\n",f);fclose(f);
 assert(yt_ui_poll_dirty()&&!strcmp(yt_login_code,"ABCD"));
 yt_login_modal=0;
 yt_ui_touch(100,280);
 assert(!mp_active&&yt_play_pending);
 status_file("Przekazano film do odtwarzacza\nFilm testowy\nTV=OK\n");
 yt_ui_poll_dirty();
 assert(mp_active&&!yt_play_pending&&!strcmp(mp_owner,"yt")&&!strcmp(mp_title,"Film testowy"));
 media_player_close(0);
 yt_ui_poll_dirty();
 assert(!mp_active);
 puts("PASS: login state refresh, failed play stays on YouTube, accepted play opens player once");
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="pd10-yt-home-") as tmp:
    source = Path(tmp) / "test.c"
    source.write_text("#define main home_main\n" + frontend + "\n" + ui_test)
    subprocess.run([*cc, "-std=gnu11", "-DNANO_HOST_TEST", "-DNANO_BUILD_EPOCH=1796860000",
                    "-O0", "-I", str(home), str(source), "-o", "test", "-ldl"], cwd=tmp, check=True)
    subprocess.run(["./test"], cwd=tmp, timeout=15, check=True)
