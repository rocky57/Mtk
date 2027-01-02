#!/usr/bin/env python3
"""Exercise production touch handling, PD10MUSIC2 messages and clipped rendering.

No device or network is accessed. --preview-dir renders visibly labelled sample
data. The service integration test separately exercises actual backend replies.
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
static void request_is(const char *action,const char *argument){
 char body[512],expected[512];struct stat st;assert(music_read("music-action",body,sizeof body,&st));
 snprintf(expected,sizeof expected,"PD10MUSIC 2 %s %s %s\n",music_request_id,action,argument);
 assert(!strcmp(body,expected));assert((st.st_mode&0777)==0600);assert(music_pending);
}
static void catalog_fixture(const char *generation,const char *kind,int offset,int next,int total,int count,const char *type){
 char body[32769],title[512],subtitle[512];music_hex("Przykład — Zażółć gęślą jaźń",title);music_hex("Example artist",subtitle);
 int n=snprintf(body,sizeof body,"PD10MUSIC 2 %s %s %d %d %d -\n",generation,kind,offset,next,total);
 for(int i=0;i<count;i++)n+=snprintf(body+n,sizeof body-(size_t)n,"ITEM %s key%d 4 %s %s\n",type,i,title,subtitle);
 assert(n>0&&(size_t)n<sizeof body);fixture("music-catalog.txt",body);
}
static void acknowledge(const char *state){
 remove_fixture("music-action");char response[96];snprintf(response,sizeof response,"PD10MUSIC 2 %s %s\n",music_request_id,state);
 fixture("music-status.txt",!strcmp(state,"DONE")?"Command completed by service\n":"Command failed by service\n");fixture("music-response.txt",response);
 assert(refresh_music());assert(!music_pending);
}
static void touch_command(int x,int y,const char *action){music_touch(x,y);request_is(action,"-");acknowledge("DONE");}
static void outside_is_clear(int left,int top,int right,int bottom){int ink=0;for(int y=0;y<H;y++)for(int x=0;x<W;x++){if(x>=left&&x<right&&y>=top&&y<bottom)ink|=pixels[y*W+x]!=0;else assert(pixels[y*W+x]==0);}assert(ink);}
static void save_preview(const char *dir,const char *name){char path[PATH_MAX];int n=snprintf(path,sizeof path,"%s/%s",dir,name);assert(n>0&&(size_t)n<sizeof path);assert(!preview(path));}
int main(int argc,char **argv){
 assert(argc==2||argc==3);music_run_dir=argv[1];music_open();assert(music_screen&&!music_tab&&!music_list_kind);
 music_touch(100,240);assert(!exists("audio-toggle"));music_touch(410,330);assert(exists("audio-toggle"));remove_fixture("audio-toggle");
 music_touch(780,330);assert(exists("audio-next"));remove_fixture("audio-next");
 music_touch(410,450);assert(audio_settings_screen&&!music_screen);audio_settings_screen=0;music_open();
 music_touch(810,110);assert(music_tab==1);music_touch(330,370);request_is("spotify_play","-");
 char original_id[33];snprintf(original_id,sizeof original_id,"%s",music_request_id);
 assert(!music_command("spotify_next"));request_is("spotify_play","-");
 fixture("music-response.txt","PD10MUSIC 2 stale DONE\n");refresh_music();assert(music_pending&&!strcmp(original_id,music_request_id));
 acknowledge("DONE");touch_command(510,370,"spotify_pause");touch_command(710,370,"spotify_previous");touch_command(880,370,"spotify_next");touch_command(870,445,"spotify_state");
 assert(!music_command("spotify_auth")&&!exists("music-action"));assert(!music_send("spotify_search","track:aa\nspotify_auth",1));
 fixture("spotify-playback.txt","Source: Spotify Connect\nState: playing\nTrack: Zażółć gęślą jaźń\n");assert(refresh_music());assert(strstr(music_playback,"Zażółć"));
 remove_fixture("spotify-playback.txt");assert(refresh_music());assert(!music_playback[0]);
 fixture("music-selection.txt","PD10MUSIC 2\nSPOTIFY key0 53616c6f6e\nCAST 192.168.1.8 4b7563686e6961\nVOLUME 25\nCASTVOLUME 30\n");
 refresh_music();assert(!strcmp(music_spotify_device,"Salon")&&!strcmp(music_cast_device,"Kuchnia")&&music_volume==25&&music_cast_volume==30);
 music_touch(320,445);request_is("spotify_volume","20");acknowledge("DONE");music_touch(650,445);request_is("spotify_volume","30");acknowledge("DONE");
 music_touch(210,460);assert(!exists("music-action"));

 music_touch(350,225);request_is("spotify_devices","-");assert(music_loading&&!music_catalog.count);
 catalog_fixture("wronggeneration","devices",0,-1,12,12,"device");assert(!music_read_catalog());
 catalog_fixture(music_request_id,"devices",0,-1,12,12,"device");acknowledge("DONE");assert(music_list_kind==1&&music_catalog.count==12&&!music_loading);
 char generation[33],arg[80];snprintf(generation,sizeof generation,"%s",music_catalog.generation);
 music_touch(250,530);assert(music_list_page==1);music_touch(250,530);assert(music_list_page==2);music_touch(250,530);assert(music_list_page==2);
 music_touch(60,530);assert(music_list_page==1);music_touch(100,150);snprintf(arg,sizeof arg,"%s:5",generation);request_is("music_select",arg);acknowledge("DONE");assert(!strcmp(music_catalog.generation,generation));
 music_catalog.rows[5].flags|=2;music_touch(100,150);assert(!exists("music-action"));music_catalog.rows[5].flags&=~2;
 music_touch(900,40);assert(!music_list_kind&&music_tab==1);
 music_touch(520,225);request_is("spotify_playlists","0");catalog_fixture(music_request_id,"playlists",0,10,16,10,"playlist");acknowledge("DONE");assert(music_list_kind==2);
 music_touch(250,530);assert(music_list_page==1);snprintf(generation,sizeof generation,"%s",music_catalog.generation);music_touch(250,530);snprintf(arg,sizeof arg,"%s:10",generation);request_is("music_page",arg);
 catalog_fixture(music_request_id,"playlists",10,-1,16,6,"playlist");acknowledge("DONE");assert(music_catalog.offset==10&&music_list_page==0);
 snprintf(generation,sizeof generation,"%s",music_catalog.generation);music_touch(60,530);snprintf(arg,sizeof arg,"%s:0",generation);request_is("music_page",arg);
 catalog_fixture(music_request_id,"playlists",0,10,16,10,"playlist");acknowledge("DONE");snprintf(generation,sizeof generation,"%s",music_catalog.generation);
 music_touch(880,150);snprintf(arg,sizeof arg,"%s:0",generation);request_is("music_play",arg);acknowledge("DONE");
 /* Right margin belongs to the row, not to the smaller GRAJ button. */
 music_touch(980,150);request_is("music_open",arg);catalog_fixture(music_request_id,"playlist_tracks",0,-1,2,2,"track");acknowledge("DONE");assert(music_list_kind==5);
 snprintf(arg,sizeof arg,"%s:0",music_catalog.generation);music_touch(100,150);request_is("music_play",arg);acknowledge("DONE");
 music_touch(900,40);music_touch(710,225);request_is("spotify_saved","0");acknowledge("FAILED");assert(!music_catalog.count&&!music_loading);music_touch(900,40);

 snprintf(wifi_form.ssid,sizeof wifi_form.ssid,"untouched wifi");snprintf(wifi_form.pass,sizeof wifi_form.pass,"private wifi field");int old_wifi_keys=wifi_keys;
 music_touch(870,225);assert(music_search_edit);music_query[0]=0;music_search_touch(90,310);assert(!strcmp(music_query,"1"));
 music_search_touch(50,515);music_search_touch(90,356);assert(!strcmp(music_query,"1Q"));music_search_touch(350,515);music_search_touch(120,310);assert(!strcmp(music_query,"1Qą"));
 music_search_touch(760,515);assert(!strcmp(music_query,"1Q"));music_search_touch(900,515);assert(!music_query[0]);
 music_query_add("Zażółć gęślą jaźń");assert(!strcmp(wifi_form.ssid,"untouched wifi")&&!strcmp(wifi_form.pass,"private wifi field")&&wifi_keys==old_wifi_keys);
 char hex[257],query_arg[280];music_hex(music_query,hex);snprintf(query_arg,sizeof query_arg,"track:%s",hex);music_search_touch(800,190);request_is("spotify_search",query_arg);
 catalog_fixture(music_request_id,"search_track",0,-1,1,1,"track");acknowledge("DONE");assert(!music_search_edit&&music_list_kind==8);music_touch(900,40);
 music_touch(870,225);music_search_touch(300,190);assert(music_search_type==1);music_search_touch(800,190);snprintf(query_arg,sizeof query_arg,"album:%s",hex);request_is("spotify_search",query_arg);acknowledge("FAILED");assert(!music_catalog.count);music_touch(900,40);
 music_touch(870,225);music_search_touch(550,190);music_search_touch(800,190);snprintf(query_arg,sizeof query_arg,"artist:%s",hex);request_is("spotify_search",query_arg);acknowledge("FAILED");music_touch(900,40);
 memset(music_query,'X',128);music_query[128]=0;music_query_add("ą");assert(strlen(music_query)==128);
 music_query[127]=0;music_query_add("ą");assert(strlen(music_query)==127);music_query[0]=0;

 /* Shared output selector on the local tab, followed by legacy catalog controls. */
 music_touch(120,110);assert(music_tab==0);music_touch(660,35);assert(music_cast_modal);
 if(music_pending){request_is("cast_devices","-");acknowledge("FAILED");}
 music_touch(820,104);assert(!music_cast_modal);
 assert(music_browse(4));request_is("cast_devices","-");catalog_fixture(music_request_id,"cast",0,-1,1,1,"cast");acknowledge("DONE");
 snprintf(arg,sizeof arg,"%s:0",music_catalog.generation);music_touch(100,150);request_is("music_select",arg);acknowledge("DONE");music_touch(900,40);assert(music_tab==2);
 touch_command(590,225,"cast_mp3");touch_command(850,225,"cast_radio");touch_command(360,370,"cast_play");touch_command(620,370,"cast_pause");touch_command(850,370,"cast_stop");
 music_touch(320,450);request_is("cast_volume","25");acknowledge("DONE");music_touch(900,40);assert(!music_screen);

 /* Leaving a pending view must not let a late response navigate back into it. */
 music_open();music_touch(810,110);music_touch(350,225);request_is("spotify_devices","-");music_touch(900,40);music_touch(450,110);
 assert(music_tab==3&&!music_list_kind&&!music_loading);catalog_fixture(music_request_id,"devices",0,-1,1,1,"device");acknowledge("DONE");assert(music_tab==3&&!music_list_kind);
 /* An unclaimed timed-out request can be retried, but a different producer's
  * newer mailbox is never removed. The timeout message survives refresh. */
 music_touch(810,110);music_command("spotify_state");music_deadline=music_now()-1;refresh_music();assert(!music_pending&&!exists("music-action"));assert(strstr(music_status,"Brak odpowiedzi"));refresh_music();assert(strstr(music_status,"Brak odpowiedzi"));
 assert(music_command("spotify_state"));request_is("spotify_state","-");fixture("music-action","PD10MUSIC 2 newer spotify_pause -\n");music_deadline=music_now()-1;refresh_music();assert(exists("music-action"));remove_fixture("music-action");
 assert(music_browse(1));catalog_fixture(music_request_id,"devices",0,30,34,30,"device");acknowledge("DONE");for(int i=0;i<5;i++)music_page_change(1);assert(music_list_page==5);snprintf(generation,sizeof generation,"%s",music_catalog.generation);music_page_change(1);snprintf(arg,sizeof arg,"%s:30",generation);request_is("music_page",arg);
 catalog_fixture(music_request_id,"devices",30,-1,34,4,"device");acknowledge("DONE");snprintf(generation,sizeof generation,"%s",music_catalog.generation);music_page_change(-1);snprintf(arg,sizeof arg,"%s:0",generation);request_is("music_page",arg);acknowledge("FAILED");
 music_refresh_list();request_is("music_page",arg);acknowledge("FAILED");music_refresh_list();request_is("music_page",arg);acknowledge("FAILED");music_touch(900,40);music_touch(900,40);

 /* Regression: exact-capacity text, oversized input/fallback and zero capacity.
  * The canary must survive even when the source is longer than music_playback. */
 struct { char text[2049]; unsigned char guard; } bounded={.guard=0xa5};
 char large[4097];memset(large,'x',sizeof large-1);large[sizeof large-1]=0;
 assert(music_set(bounded.text,sizeof bounded.text,"missing-bounds",large));
 assert(strlen(bounded.text)==2048&&bounded.guard==0xa5);
 assert(!music_set(bounded.text,sizeof bounded.text,"missing-bounds",large));
 assert(!music_set(bounded.text,0,"missing-bounds","zero")&&bounded.guard==0xa5);
 large[2048]=0;fixture("music-bounds.txt",large);
 assert(!music_set(bounded.text,sizeof bounded.text,"music-bounds.txt","bad"));
 assert(strlen(bounded.text)==2048&&bounded.guard==0xa5);
 large[2048]='y';large[2049]=0;fixture("music-bounds.txt",large);
 assert(music_set(bounded.text,sizeof bounded.text,"music-bounds.txt","fallback\n"));
 assert(!strcmp(bounded.text,"fallback")&&bounded.guard==0xa5);
 fixture("music-bounds.txt","short\n\n");
 assert(music_set(bounded.text,sizeof bounded.text,"music-bounds.txt","bad"));
 assert(!strcmp(bounded.text,"short")&&bounded.guard==0xa5);
 remove_fixture("music-bounds.txt");
 char file[PATH_MAX],body[192],long_text[193];assert(music_path(file,sizeof file,"bad-status"));assert(!mkfifo(file,0600));assert(!music_read("bad-status",body,sizeof body,NULL));assert(!unlink(file));
 fixture("private-fixture","PRIVATE\n");assert(!symlink("private-fixture",file));assert(!music_read("bad-status",body,sizeof body,NULL)&&!body[0]);assert(!unlink(file));
 memset(long_text,'x',sizeof long_text-1);long_text[sizeof long_text-1]=0;fixture("bad-status",long_text);assert(!music_read("bad-status",body,sizeof body,NULL));remove_fixture("bad-status");
 struct music_catalog parsed;char invalid[512];const char *bad[]={"PD10MUSIC 2 ok devices 0 -1 1 -\nITEM device id 0 c0af -\n","PD10MUSIC 2 ok devices 0 -1 1 -\nITEM device id 0 0a -\n","PD10MUSIC 2 ok devices 0 -1 1 -\nITEM device id 0 aa0 -\n","PD10MUSIC 2 ok devices 0 0 1 -\n","PD10MUSIC 2 ok bogus 0 -1 1 -\n"};
 for(size_t i=0;i<sizeof bad/sizeof *bad;i++){snprintf(invalid,sizeof invalid,"%s",bad[i]);assert(!music_parse_catalog(invalid,&parsed));}
 catalog_fixture("huge","devices",0,-1,31,31,"device");static char catalog_body[MUSIC_CATALOG_CAP];assert(music_read("music-catalog.txt",catalog_body,sizeof catalog_body,NULL));assert(!music_parse_catalog(catalog_body,&parsed));

 char left[PATH_MAX],right[PATH_MAX],stop_test[PATH_MAX];assert(music_path(left,sizeof left,"audio-test-left-request"));assert(music_path(right,sizeof right,"audio-test-right-request"));assert(music_path(stop_test,sizeof stop_test,"audio-test-stop-request"));audio_left_test_request_path=left;audio_right_test_request_path=right;audio_stop_test_request_path=stop_test;
 audio_settings_screen=1;audio_observe(1);assert(!exists("audio-observation.txt"));fixture("audio-test-result.txt","TEST=pcm-left STATE=DONE\n");
 audio_settings_touch(80,265);assert(exists("audio-test-left-request")&&audio_test_waiting&&!audio_feedback_ready);audio_observe(1);assert(!exists("audio-observation.txt"));
 audio_settings_touch(410,265);assert(!exists("audio-test-right-request"));fixture("audio-test-result.txt","TEST=pcm-left STATE=RUNNING\n");assert(!audio_feedback_poll());
 fixture("audio-test-result.txt","TEST=pcm-right STATE=DONE\n");assert(!audio_feedback_poll());fixture("audio-test-result.txt","TEST=pcm-left STATE=FAILED\n");assert(audio_feedback_poll()&&audio_feedback_ready&&!audio_test_waiting);
 audio_settings_touch(410,460);char observation[2049];assert(music_read("audio-observation.txt",observation,sizeof observation,NULL)&&strstr(observation,"TEST=pcm-left RESULT=SILENT SERVICE_STATE=FAILED"));remove_fixture("audio-test-left-request");
 audio_settings_touch(410,265);assert(exists("audio-test-right-request")&&!audio_feedback_ready);fixture("audio-test-result.txt","TEST=pcm-right STATE=DONE\n");assert(audio_feedback_poll());audio_settings_touch(80,460);assert(music_read("audio-observation.txt",observation,sizeof observation,NULL)&&strstr(observation,"RESULT=HEARD")&&strstr(observation,"RESULT=SILENT"));remove_fixture("audio-test-right-request");
 char late[PATH_MAX],settled[PATH_MAX];assert(music_path(late,sizeof late,"audio-test-src2-late-request"));assert(music_path(settled,sizeof settled,"audio-test-src2-settled-request"));audio_late_test_request_path=late;audio_settled_test_request_path=settled;
 audio_settings_touch(800,265);assert(exists("audio-test-src2-late-request")&&audio_test_waiting);fixture("audio-test-result.txt","TEST=pcm-src2-late STATE=DONE\n");assert(audio_feedback_poll());audio_observe(0);assert(music_read("audio-observation.txt",observation,sizeof observation,NULL)&&strstr(observation,"TEST=pcm-src2-late RESULT=SILENT"));remove_fixture("audio-test-src2-late-request");
 audio_settings_touch(800,335);assert(exists("audio-test-src2-settled-request")&&audio_test_waiting);fixture("audio-test-result.txt","TEST=pcm-src2-settled STATE=DONE\n");assert(audio_feedback_poll());audio_observe(1);assert(music_read("audio-observation.txt",observation,sizeof observation,NULL)&&strstr(observation,"TEST=pcm-src2-settled RESULT=HEARD"));remove_fixture("audio-test-src2-settled-request");
  char matrix[PATH_MAX];assert(music_path(matrix,sizeof matrix,"audio-test-matrix-request"));audio_matrix_test_request_path=matrix;
  audio_settings_touch(100,335);assert(exists("audio-test-matrix-request")&&audio_test_waiting);fixture("audio-test-result.txt","TEST=pcm-matrix STATE=DONE\n");assert(audio_feedback_poll());audio_observe(1);assert(music_read("audio-observation.txt",observation,sizeof observation,NULL)&&strstr(observation,"TEST=pcm-matrix RESULT=HEARD"));remove_fixture("audio-test-matrix-request");
  audio_settings_touch(800,190);assert(exists("audio-test-stop-request"));remove_fixture("audio-test-stop-request");audio_settings_screen=0;
 music_open();have_photo=1;force_day=1;char display[PATH_MAX];assert(music_path(display,sizeof display,"photo-view"));photo_display_state(display,time(NULL));assert(music_read("photo-view",body,sizeof body,NULL));assert(strstr(body,"VISIBLE=0")&&strstr(body,"REASON=other-screen"));music_screen=0;have_photo=0;
 int mark;assert(glyph_base(0x0141,&mark)=='L'&&mark==GLYPH_MARK_STROKE);assert(glyph_base(0x00d3,&mark)=='O'&&mark==GLYPH_MARK_ACUTE);assert(glyph_base(0x2014,&mark)=='-');
 memset(pixels,0,(size_t)W*H*sizeof *pixels);assert(text_wrap_clip(20,20,"ŁÓDŹ\r\nZażółć",2,0xffff,10,3,20,20,220,122)==2);outside_is_clear(20,20,220,122);
 memset(pixels,0,(size_t)W*H*sizeof *pixels);assert(text_wrap_clip(20,20,"Zażółć gęślą jaźń. A very long event that needs more than one line.",2,0xffff,10,3,20,20,220,122)==3);outside_is_clear(20,20,220,122);
 assert(text_wrap_clip(0,0,"ignored",1,0xffff,0,3,0,0,100,100)==0);char huge[1500];memset(huge,'X',sizeof huge-1);huge[sizeof huge-1]=0;assert(text_wrap_clip(0,0,huge,1,0xffff,10000,1,0,0,100,100)==1);assert(text_wrap_clip(0,0,"Bad UTF-8: \xf0\x9f\x92",1,0xffff,20,1,0,0,200,40)==1);
 memset(pixels,0,(size_t)W*H*sizeof *pixels);wifi_button(30,40,100,40,"An overlong label — ŁÓDŹ",0,1);outside_is_clear(30,40,130,80);
 if(argc==3){
  music_screen=music_tab=music_list_kind=0;clock_estimated=0;force_day=1;snprintf(runtime_revision,sizeof runtime_revision,"TEST");snprintf(net_agenda,sizeof net_agenda,"15.12 09:30 Długa nazwa wydarzenia — spotkanie zespołu w Krakowie");snprintf(weather_view,sizeof weather_view,"12.3°C Częściowe zachmurzenie");weather_code=2;save_preview(argv[2],"home.ppm");
  music_screen=1;snprintf(audio_label,sizeof audio_label,"MP3 ready in RAM / sample view");snprintf(audio_test_status,sizeof audio_test_status,"Speaker test not run");save_preview(argv[2],"music-local.ppm");audio_settings_screen=1;save_preview(argv[2],"audio-tests.ppm");audio_settings_screen=0;
  music_tab=1;music_pending=0;snprintf(music_status,sizeof music_status,"PODGLĄD HOSTA — dane przykładowe");snprintf(spotify_status,sizeof spotify_status,"PODGLĄD — brak połączenia z kontem");snprintf(music_playback,sizeof music_playback,"State: paused\nTrack: Przykładowy utwór\nArtist: Example artist\nDevice: Example speaker\nVolume: 25%%");save_preview(argv[2],"music-spotify.ppm");
  catalog_fixture("preview","playlists",0,10,26,10,"playlist");snprintf(music_expected_catalog,sizeof music_expected_catalog,"preview");assert(music_read_catalog());save_preview(argv[2],"music-playlists.ppm");music_list_kind=0;music_search_edit=1;snprintf(music_query,sizeof music_query,"Zażółć gęślą jaźń");music_search_type=0;music_keys=0;save_preview(argv[2],"music-search.ppm");music_search_edit=0;music_tab=2;save_preview(argv[2],"music-cast.ppm");
 }
 puts("PASS: native Spotify/Cast selection, playlists/tracks, paging, search/UTF-8 keyboard, correlated ACK, stale/restricted data rejection and clipped rendering");return 0;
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
