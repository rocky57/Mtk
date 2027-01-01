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
flow = worker.index("static void yt_login_device_flow(void)")
end_flow = worker.index("static void yt_worker_run(", flow)
worker = worker[:flow] + worker[flow:end_flow].replace("sleep((unsigned)", "fake_sleep((unsigned)").replace(
    "mono_time()", "fake_now") + worker[end_flow:]
mock = r'''
#include <assert.h>
static int scenario, refreshes, players, guests, boots, mirrors, sleeps, polls;
static time_t fake_now;
static const char *video="{\"playabilityStatus\":{\"status\":\"OK\"},"
 "\"streamingData\":{\"formats\":[{\"url\":\"https://cdn.example/demo.mp4\"}]}}";
static const char *login="{\"playabilityStatus\" : { \"status\" : \"LOGIN_REQUIRED\", \"reason\":\"Sign in\" }}";
static const char *reload="{\"playabilityStatus\":{\"status\":\"UNPLAYABLE\",\"reason\":\"The page needs to be reloaded.\"}}";
static void fake_sleep(unsigned delay){
 const unsigned recovery[]={5,5,10,20};
 const unsigned expiry[]={5,5,2};
 if(scenario==6){assert(sleeps<4&&delay==recovery[sleeps]);}
 else if(scenario==12){assert(sleeps<3&&delay==expiry[sleeps]);}
 else assert(scenario==11&&sleeps==0&&delay==5);
 sleeps++;fake_now+=delay;
}
static int oauth_reply(int code,const char *error,char *out,size_t cap,char *diag,size_t dc){
 char raw[384],json[128];
 snprintf(json,sizeof json,"{\"error\":\"%s\",\"error_description\":\"redact this token\"}",error);
 const unsigned split=17;
 int n=snprintf(raw,sizeof raw,"HTTP/1.1 %d status\r\nTransfer-Encoding: chunked\r\n\r\n"
  "%x\r\n%.*s\r\n%zx\r\n%s\r\n0\r\n\r\n",code,split,(int)split,json,strlen(json+split),json+split);
 assert(n>0&&(size_t)n<sizeof raw);
 return yt_http_prefix_decode(raw,(size_t)n,out,cap,diag,dc);
}
static int fake_get(const char *h,const char *url,char *out,size_t cap){
 (void)h;(void)url;(void)out;(void)cap;mirrors++;return -1;
}
static int fake_post(const char *host,const char *uri,const char *ua,const char *hdr,const char *body,
                     char *out,size_t cap,char *diag,size_t dc){
 if(!strcmp(uri,"/tv")){
  assert(!hdr&&!body&&!strcmp(host,"www.youtube.com"));
  assert(strstr(ua,"Cobalt/25.lts."));
  assert(++boots==1);
  if(scenario==13)return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.20260707.07.00\"}");
  if(scenario==14){snprintf(diag,dc,"HTTP 503");return -1;}
  if(scenario==16)return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.20250312.16.00\"}");
  if(scenario==8)return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.20260801.02.00\"}");
  return snprintf(out,cap,"{\"INNERTUBE_CLIENT_VERSION\":\"7.1.bad\"}");
 }
 if(!strcmp(uri,"/device/code")){
  assert(!strcmp(host,"oauth2.googleapis.com"));
  return snprintf(out,cap,"{\"device_code\":\"x+y\",\"user_code\":\"ABCD\",\"interval\":5,\"expires_in\":%d}",scenario==12?12:1800);
 }
 if(!strcmp(uri,"/token")||!strcmp(uri,"/o/oauth2/token")){
  if(scenario==6||scenario==11||scenario==12){
   assert(strstr(body,"device_code=x%2By"));
   polls++;
   if(scenario==11)return oauth_reply(403,"access_denied",out,cap,diag,dc);
   if(scenario==12||polls==1)return oauth_reply(403,"authorization_pending",out,cap,diag,dc);
   if(polls==2)return oauth_reply(200,"slow_down",out,cap,diag,dc);
   if(polls==3)return oauth_reply(503,"temporarily_unavailable",out,cap,diag,dc);
   return snprintf(out,cap,"{\"access_token\": \"switched\"}");
  }
  assert(++refreshes==1);
  if(scenario==5)assert(!strcmp(host,"www.youtube.com")&&strstr(body,"\"refresh_token\":\"a+b\""));
  else{
   assert(!strcmp(host,"oauth2.googleapis.com")&&strstr(hdr,"form-urlencoded"));
   assert(strstr(body,"client_id=example")&&strstr(body,"client_secret=s%2Be"));
   assert(strstr(body,"refresh_token=a%2Bb"));
  }
  if(scenario==3||scenario==16){snprintf(diag,dc,"HTTP 400 (invalid_grant)");return -1;}
  return snprintf(out,cap,"{\"access_token\": \"fresh\",\"refresh_token\": \"rotated\"}");
 }
 assert(strstr(uri,"/player?"));
 if(scenario==13&&players==0){
  char pending[384];
  assert(read_bounded(".","yt-status.txt",pending,sizeof pending)>0);
  assert(strstr(pending,"Uruchamianie filmu (pobieranie strumienia)")&&strstr(pending,"STAGE=RESOLVE"));
 }
 if(!strstr(hdr,"Authorization:")){
  guests++;
  assert(!strstr(hdr,"fresh")&&!strstr(hdr,"stale")&&!strstr(body,"rotated"));
  if(scenario==13||scenario==14){
   assert(!strcmp(host,"youtubei.googleapis.com")&&guests<=3);
   if(guests==1)assert(strstr(hdr,"21.26.4")&&strstr(body,"21.26.4")&&strstr(ua,"21.26.4"));
   if(guests==2)assert(strstr(hdr,"21.26.364")&&strstr(body,"21.26.364")&&strstr(ua,"21.26.364"));
  }
  if(scenario==13&&guests==3){
   assert(strstr(body,"ANDROID_VR")&&strstr(ua,"youtube.vr"));
   return snprintf(out,cap,"%s",video);
  }
  return snprintf(out,cap,"%s",login);
 }
 assert(!strcmp(host,"youtubei.googleapis.com")&&strstr(body,"TVHTML5"));
 assert(strstr(ua,"Cobalt/25.lts."));
 players++;
 if(players==1||scenario!=8){
  assert(strstr(hdr,"X-YouTube-Client-Version: 7.20260707.07.00"));
  assert(strstr(body,"\"clientVersion\":\"7.20260707.07.00\""));
 }
 if(scenario==8){
  if(players==1)return snprintf(out,cap,"%s",reload);
  assert(strstr(hdr,"7.20260801.02.00")&&strstr(body,"7.20260801.02.00"));
  return snprintf(out,cap,"%s",video);
 }
 if(scenario==13||scenario==14||scenario==16)
  return snprintf(out,cap,"%s",reload);
 if(scenario==15)return snprintf(out,cap,"%s",video);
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
 for(scenario=0;scenario<17;scenario++){
  refreshes=players=guests=boots=mirrors=0;
  unlink("yt-tv-version");
  if(scenario==15||scenario==16)
   assert(!atomic(".","yt-tv-version","7.20250312.16.00"));
  struct yt_session s={0};
  if(scenario!=5){strcpy(s.client,"example");strcpy(s.secret,"s+e");s.google=1;}
  if(scenario!=1)strcpy(s.access,"stale");
  strcpy(s.refresh,"a+b");
  if(scenario==9){s.access[0]=0;s.refresh[0]=0;}
  assert(!yt_session_store(&s));
  if(scenario==6||scenario==11||scenario==12){
   fake_now=100;polls=sleeps=0;
   yt_worker_run("login_start","","");
   alarm(0);
   yt_session_load(&s);
   char log[544],login_state[512];
   assert(read_bounded(".","yt-status.txt",log,sizeof log)>0);
   assert(read_bounded(".","yt-login.txt",login_state,sizeof login_state)>0);
   assert(!strstr(log,"ABCD")&&!strstr(log,"x+y")&&!strstr(log,"switched")&&
          !strstr(log,"redact this token"));
   if(scenario==6){
    assert(polls==4&&sleeps==4&&!strcmp(s.access,"switched")&&!s.refresh[0]);
    assert(strstr(log,"LOGIN_STAGE=TOKEN RESULT=ok"));
   }else{
    assert(!strcmp(s.access,"stale")&&!strcmp(s.refresh,"a+b"));
    assert(strstr(login_state,"STATE=ERR")&&!strstr(login_state,"ABCD"));
    if(scenario==11)assert(polls==1&&strstr(log,"RESULT=access_denied HTTP=403"));
    else assert(polls==2&&sleeps==3&&strstr(log,"RESULT=expired"));
   }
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
  }else if(scenario==13||scenario==14){
   assert(players==2&&boots==1&&refreshes==1&&guests==3&&!mirrors);
   assert(strstr(status,"TV=RELOAD REFRESH=OK VER=7.20260707.07.00"));
   assert(strstr(status,scenario==13?"BOOT=SAME_VERSION GUEST=3 SRC=VR IOS=LOGIN AND=LOGIN VR=OK":
                                    "BOOT=HTTP_ERROR GUEST=3 SRC=NONE IOS=LOGIN AND=LOGIN VR=LOGIN"));
   if(scenario==13)
    assert(rc>0&&strstr(req,"https://cdn.example/demo.mp4")&&strstr(req,"youtube.vr"));
   else assert(rc<0&&strstr(status,"Klient TV nadal wymaga przeładowania"));
   yt_session_load(&s);
   assert(!strcmp(s.access,"fresh")&&!strcmp(s.refresh,"rotated"));
  }else if(scenario==15){
   assert(rc>0&&players==1&&!boots&&!refreshes&&!guests&&!mirrors);
   assert(strstr(status,"TV=OK REFRESH=NONE VER=7.20260707.07.00 BOOT=SKIP GUEST=0 SRC=TV"));
  }else if(scenario==16){
   assert(rc<0&&players==1&&boots==1&&refreshes==1&&!guests&&!mirrors);
   assert(strstr(status,"TV=RELOAD REFRESH=REVOKED"));
   assert(strstr(status,"BOOT=OLDER_VERSION GUEST=0 SRC=NONE"));
  }else if(scenario==3||scenario==4||scenario==7){
   assert(rc<0&&!guests);
   assert(refreshes==(scenario==7?0:1));
   assert(strstr(status,scenario==3?"REVOKED":scenario==4?"TV=LOGIN_REQUIRED":"TV=UNPLAYABLE"));
  }else{
   assert(rc>0&&strstr(req,"play\nyt\nvideo\nhttps://cdn.example/demo.mp4\n"));
   if(scenario==8){
    assert(players==2&&boots==1&&!refreshes);
    assert(strstr(status,"VER=7.20260801.02.00 BOOT=UPDATED"));
    continue;
   }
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
 /* Background discovery cannot interrupt a live device authorization. */
 yt_job=fork();assert(yt_job>=0);
 if(!yt_job){for(;;)pause();}
 yt_login_job=1;
 pid_t login_pid=yt_job;
 yt_write_login_state("WAIT","ABCD","https://www.google.com/device","Czekam");
 assert(!atomic(".","yt-request.txt","discover\n"));
 yt_poll_requests(-1);
 assert(yt_job==login_pid&&waitpid(login_pid,NULL,WNOHANG)==0);
 assert(!atomic(".","yt-request.txt","login_cancel\n"));
 yt_poll_requests(-1);
 assert(!yt_job&&!yt_login_job&&waitpid(login_pid,NULL,WNOHANG)==-1&&errno==ECHILD);
 assert(read_bounded(".","yt-login.txt",buf,sizeof buf)>0&&!strncmp(buf,"STATE=IDLE",10));
 puts("PASS: TV version, bounded reload recovery, OAuth chunked poll/slow-down/network retry, provider expiry, refusal, cancellation, redaction");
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
 yt_ui_touch(300,450);
 assert(!yt_login_modal);
 f=fopen("yt-request.txt","r");assert(f);
 char cancel[32];
 assert(fgets(cancel,sizeof cancel,f)&&!strcmp(cancel,"login_cancel\n"));fclose(f);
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
