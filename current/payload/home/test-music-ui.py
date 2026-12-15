#!/usr/bin/env python3
"""Exercise the real HOME music controls, request files and clipped renderer.

No device, PCM or network is accessed. Optional --preview-dir writes PPM views
from the production renderer using visibly labelled sample Spotify data.
"""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

P = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--preview-dir', type=Path)
args = parser.parse_args()
if args.preview_dir:
    args.preview_dir.mkdir(parents=True, exist_ok=True)
    args.preview_dir = args.preview_dir.resolve()

HARNESS = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#include <assert.h>

static void fixture(const char *name,const char *body){
 char path[PATH_MAX],tmp[PATH_MAX];assert(music_path(path,sizeof path,name));
 assert(music_path(tmp,sizeof tmp,".fixture.XXXXXX"));int fd=mkstemp(tmp);assert(fd>=0);
 assert(write(fd,body,strlen(body))==(ssize_t)strlen(body));assert(!close(fd));assert(!rename(tmp,path));
}
static void remove_fixture(const char *name){char path[PATH_MAX];assert(music_path(path,sizeof path,name));assert(!unlink(path));}
static int exists(const char *name){char path[PATH_MAX];assert(music_path(path,sizeof path,name));return !access(path,F_OK);}
static void request_is(const char *want){
 char body[40];struct stat st;assert(music_read("music-action",body,sizeof body,&st));
 assert(!strcmp(body,want));assert((st.st_mode&0777)==0600);assert(music_pending);
}
static void acknowledge(void){
 remove_fixture("music-action");fixture("music-status.txt","Command completed by service\n");
 assert(refresh_music());assert(!music_pending);assert(!strcmp(music_status,"Command completed by service"));
}
static void touch_command(int x,int y,const char *want){music_touch(x,y);request_is(want);acknowledge();}
static void outside_is_clear(int left,int top,int right,int bottom){
 int ink=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){
  if(x>=left&&x<right&&y>=top&&y<bottom)ink|=pixels[y*W+x]!=0;
  else assert(pixels[y*W+x]==0);
 }assert(ink);
}
static void save_preview(const char *dir,const char *name){
 char path[PATH_MAX];int n=snprintf(path,sizeof path,"%s/%s",dir,name);assert(n>0&&(size_t)n<sizeof path);assert(!preview(path));
}
int main(int argc,char **argv){
 assert(argc==2||argc==3);music_run_dir=argv[1];
 music_open();assert(music_screen&&!music_tab&&!music_list_kind);
 music_touch(100,240);assert(!exists("audio-toggle"));
 music_touch(100,320);assert(exists("audio-toggle"));remove_fixture("audio-toggle");
 music_touch(400,320);assert(exists("audio-next"));remove_fixture("audio-next");
 music_touch(700,320);assert(exists("audio-test-request"));remove_fixture("audio-test-request");
 music_touch(400,110);assert(music_tab==1);
 music_touch(100,290);request_is("spotify_play\n");
 assert(!music_command("spotify_next"));request_is("spotify_play\n");acknowledge();
 touch_command(350,290,"spotify_pause\n");touch_command(600,290,"spotify_previous\n");
 touch_command(800,290,"spotify_next\n");touch_command(750,110,"spotify_state\n");
 assert(!music_command("spotify_auth"));assert(!exists("music-action"));
 fixture("spotify-playback.txt","Source: Spotify Connect\nState: playing\nTrack: Zażółć gęślą jaźń\n");
 assert(refresh_music());assert(strstr(music_playback,"Zażółć"));
 remove_fixture("spotify-playback.txt");assert(refresh_music());assert(!music_playback[0]);
 fixture("music-status.txt","No Wi-Fi connection\n");fixture("spotify-status.txt","Authorization required\n");
 assert(refresh_music());assert(!strcmp(music_status,"No Wi-Fi connection"));assert(!strcmp(spotify_status,"Authorization required"));

 char list[4096]="";for(int i=0;i<20;i++){size_t n=strlen(list);snprintf(list+n,sizeof list-n,"Example %d — ŁÓDŹ — spotify:playlist:item%d\n",i+1,i+1);}
 fixture("spotify-devices.txt",list);music_touch(100,350);assert(music_list_kind==1);
 request_is("spotify_devices\n");acknowledge();assert(music_list_count()==20);
 for(int i=0;i<10;i++)music_touch(250,550);assert(music_list_page==3);
 music_touch(60,550);assert(music_list_page==2);
 fixture("spotify-devices.txt","Only one result\n");assert(refresh_music());assert(music_list_page==0&&music_list_count()==1);
 remove_fixture("spotify-devices.txt");assert(refresh_music());assert(!music_list_count());
 music_touch(900,40);assert(!music_list_kind&&music_tab==1);
 music_touch(400,350);assert(music_list_kind==2);request_is("spotify_playlists\n");acknowledge();
 music_touch(900,40);music_touch(700,350);assert(music_list_kind==3);request_is("spotify_saved\n");acknowledge();
 music_touch(900,40);music_touch(900,40);assert(!music_screen);

 char file[PATH_MAX],body[192],long_text[193];assert(music_path(file,sizeof file,"bad-status"));
 assert(!mkfifo(file,0600));assert(!music_read("bad-status",body,sizeof body,NULL));assert(!unlink(file));
 fixture("private-fixture","PRIVATE\n");assert(!symlink("private-fixture",file));
 assert(!music_read("bad-status",body,sizeof body,NULL));assert(!body[0]);assert(!unlink(file));
 memset(long_text,'x',sizeof long_text-1);long_text[sizeof long_text-1]=0;fixture("bad-status",long_text);
 assert(!music_read("bad-status",body,sizeof body,NULL));assert(!body[0]);remove_fixture("bad-status");

 music_open();have_photo=1;force_day=1;char display[PATH_MAX];assert(music_path(display,sizeof display,"photo-view"));
 photo_display_state(display,time(NULL));assert(music_read("photo-view",body,sizeof body,NULL));
 assert(strstr(body,"VISIBLE=0")&&strstr(body,"REASON=other-screen"));music_screen=0;have_photo=0;

 int mark;assert(glyph_base(0x0141,&mark)=='L'&&mark==GLYPH_MARK_STROKE);
 assert(glyph_base(0x00d3,&mark)=='O'&&mark==GLYPH_MARK_ACUTE);assert(glyph_base(0x2014,&mark)=='-');
 memset(pixels,0,sizeof pixels);
 assert(text_wrap_clip(20,20,"ŁÓDŹ\r\nZażółć",2,0xffff,10,3,20,20,220,122)==2);
 outside_is_clear(20,20,220,122);
 memset(pixels,0,sizeof pixels);
 assert(text_wrap_clip(20,20,"Zażółć gęślą jaźń. A very long event that needs more than one line.",2,0xffff,10,3,20,20,220,122)==3);
 outside_is_clear(20,20,220,122);
 assert(text_wrap_clip(0,0,"ignored",1,0xffff,0,3,0,0,100,100)==0);
 char huge[1500];memset(huge,'X',sizeof huge-1);huge[sizeof huge-1]=0;
 assert(text_wrap_clip(0,0,huge,1,0xffff,10000,1,0,0,100,100)==1);
 assert(text_wrap_clip(0,0,"Bad UTF-8: \xf0\x9f\x92",1,0xffff,20,1,0,0,200,40)==1);
 memset(pixels,0,sizeof pixels);wifi_button(30,40,100,40,"An overlong label — ŁÓDŹ",0,1);outside_is_clear(30,40,130,80);

 if(argc==3){
  music_screen=music_tab=music_list_kind=0;clock_estimated=0;force_day=1;
  snprintf(runtime_revision,sizeof runtime_revision,"TEST");
  snprintf(net_agenda,sizeof net_agenda,"15.12 09:30 Długa nazwa wydarzenia — spotkanie zespołu w Krakowie, omówienie planu prac oraz dalszych kroków");
  snprintf(weather_view,sizeof weather_view,"12.3°C Częściowe zachmurzenie");weather_code=2;
  snprintf(net_url,sizeof net_url,"http://192.168.1.23:8080");save_preview(argv[2],"home.ppm");
  music_screen=1;snprintf(audio_label,sizeof audio_label,"MP3 ready in RAM / sample view");
  snprintf(audio_test_status,sizeof audio_test_status,"Speaker test not run");music_local_hint[0]=0;save_preview(argv[2],"music-local.ppm");
  music_tab=1;music_pending=0;snprintf(music_status,sizeof music_status,"Host preview / sample data");
  snprintf(spotify_status,sizeof spotify_status,"Select an account and receiver in the LAN panel");
  snprintf(music_playback,sizeof music_playback,"Source: Spotify Connect\nState: paused\nTrack: Przykładowy utwór\nArtist: Example artist\nDevice: Example speaker\nVolume: 25%%");
  save_preview(argv[2],"music-spotify.ppm");music_list_kind=2;music_list_page=0;
  snprintf(music_list,sizeof music_list,"Example playlist — Spotify — spotify:playlist:example\nMuzyka na wieczór — Spotify — spotify:playlist:example2\n");
  save_preview(argv[2],"music-playlists.ppm");
 }
 puts("PASS: native music controls publish real bounded requests; state clearing, paging, UTF-8 and clipping");return 0;
}
'''

with tempfile.TemporaryDirectory(prefix='pd10 music ui ') as td:
    d = Path(td)
    src, exe, state = d / 'test.c', d / 'test', d / 'state'
    state.mkdir()
    src.write_text(HARNESS)
    compiler = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    flags = shlex.split(os.environ.get('PD10_UI_TEST_CFLAGS', ''))
    subprocess.run([*compiler, '-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000',
                    '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                    *flags, '-I', str(P), str(src), '-o', str(exe)], check=True, timeout=60)
    command = [str(exe), str(state)]
    if args.preview_dir:
        command.append(str(args.preview_dir))
    subprocess.run(command, check=True, timeout=20)
