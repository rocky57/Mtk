#!/usr/bin/env python3
"""Run actual HOME touch/reader code against nano-net and its mock Spotify API.

Only the external API and the initial login are fixtures. HOME creates every
request; the real daemon/worker creates every catalog, selection and ACK. No
HTTP panel action is permitted after the initial token/settings fixture.
"""
import importlib.util
import json
import os
from pathlib import Path
import select
import shlex
import subprocess
import unittest
import urllib.parse

P = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('pd10_network_fixture', P.parent / 'nanonet' / 'test-net.py')
network = importlib.util.module_from_spec(spec)
spec.loader.exec_module(network)

HARNESS = r'''
#define main nano_home_production_main
#include "nano-home.c"
#undef main
#include <assert.h>

/* Python checks the API journal/settings while HOME waits at a checkpoint.
 * It never supplies a mailbox, catalog or ACK to the helper. */
static void checkpoint(const char *name){
 char answer[16];puts(name);fflush(stdout);
 assert(fgets(answer,sizeof answer,stdin)&&!strcmp(answer,"NEXT\n"));
}
static void completed(void){
 char id[33],ack[128],expected[128];struct stat st;
 assert(music_pending);snprintf(id,sizeof id,"%s",music_request_id);
 time_t deadline=music_now()+14;struct timespec pause={.tv_nsec=20000000};
 while(music_pending&&music_now()<deadline){refresh_music();if(music_pending)nanosleep(&pause,NULL);}
 if(music_pending)fprintf(stderr,"HOME timed out: %s\n",music_status);
 assert(!music_pending&&!music_loading&&!music_list_failed);
 assert(music_read("music-response.txt",ack,sizeof ack,&st));
 snprintf(expected,sizeof expected,"PD10MUSIC 2 %s DONE\n",id);
 if(strcmp(ack,expected))fprintf(stderr,"HOME command failed: %s; %s",music_status,ack);
 assert(!strcmp(ack,expected)&&(st.st_mode&0777)==0600);
}
static void first_row(const char *kind,const char *type,const char *key,const char *title){
 assert(!strcmp(music_catalog.kind,kind)&&music_catalog.count==1);
 assert(!strcmp(music_catalog.rows[0].type,type));
 assert(!strcmp(music_catalog.rows[0].key,key));
 assert(!strcmp(music_catalog.rows[0].title,title));
 assert(!strcmp(music_catalog.generation,music_expected_catalog));
 music_render();
}
int main(int argc,char **argv){
 assert(argc==2);music_run_dir=argv[1];music_open();music_touch(400,110);
 assert(music_screen&&music_tab==1&&!music_spotify_key[0]);

 music_touch(100,220);completed();
 first_row("devices","device","device-1","Mock speaker");checkpoint("devices");
 music_touch(100,150);completed();
 assert(!strcmp(music_spotify_key,"device-1")&&!strcmp(music_spotify_device,"Mock speaker"));
 assert(music_volume==37);checkpoint("selected");

 music_touch(900,40);music_touch(400,220);completed();
 first_row("playlists","playlist","spotify:playlist:item-1","Mock playlist");checkpoint("playlists");
 music_touch(100,150);completed();
 first_row("playlist_tracks","track","spotify:track:track-1","Mock track");
 assert(!strcmp(music_catalog.context,"spotify:playlist:item-1"));checkpoint("tracks");
 music_touch(100,150);completed();
 assert(strstr(music_playback,"Track: Mock track"));checkpoint("playlist-played");

 music_touch(900,40);music_touch(800,220);assert(music_search_edit&&!music_query[0]);
 /* Enter "łódź & 1" using the production Polish/symbol keyboard hitboxes. */
 music_touch(350,515);music_touch(400,310);music_touch(570,310);
 music_touch(350,515);music_touch(300,402);
 music_touch(350,515);music_touch(750,310);music_touch(550,515);
 music_touch(210,515);music_touch(620,310);music_touch(550,515);
 music_touch(210,515);music_touch(90,310);
 assert(!strcmp(music_query,"łódź & 1"));
 music_touch(800,190);completed();assert(!music_search_edit&&music_list_kind==8);
 first_row("search_track","track","spotify:track:search-2","Zażółć — próba");
 assert(!strcmp(music_catalog.rows[0].subtitle,"Łódź"));checkpoint("searched");
 music_touch(100,150);completed();
 assert(strstr(music_playback,"Track: Zażółć — próba"));checkpoint("search-played");

 music_touch(900,40);assert(music_volume==37);music_touch(290,460);completed();
 assert(music_volume==42&&strstr(music_playback,"Volume: 42%"));checkpoint("volume");
 puts("PASS: actual HOME touch → daemon/worker → catalog/ACK → HOME, without web controls");
 return 0;
}
'''


class MusicIntegration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Reuse the same compiler/TLS/test-mode fixtures as the service suite.
        # Network is composed, not inherited: this runs only the E2E below.
        network.Network.setUpClass()
        cls.addClassCleanup(network.Network.tearDownClass)
        source = network.Network.root / 'home music integration.c'
        cls.helper = network.Network.root / 'home music integration'
        source.write_text(HARNESS, encoding='utf-8')
        cc = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
        flags = shlex.split(os.environ.get('PD10_UI_TEST_CFLAGS', ''))
        subprocess.run([*cc, '-DNANO_HOST_TEST', '-DNANO_BUILD_EPOCH=1796860000',
                        '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
                        *flags, '-I', str(P), str(source), '-o', str(cls.helper)],
                       check=True, timeout=60)

    def setUp(self):
        self.net = network.Network(methodName='runTest')
        self.addCleanup(self.net.doCleanups)
        self.net.setUp()
        self.net._spotify_fixture()
        self.assertEqual(self.net.post('save', spotify_device='', spotify_uri=''), 303)
        self.d = self.net.d
        self.net._native_fixture('search', {
            'tracks': {'items': [{'name': 'Zażółć — próba', 'uri': 'spotify:track:search-2',
                                  'type': 'track', 'artists': [{'name': 'Łódź'}]}],
                       'offset': 0, 'limit': 10, 'total': 1, 'next': None}})
        self.net.http = self._forbid_http

    def _forbid_http(self, *args, **kwargs):
        self.fail('HTTP panel use after initial login fixture: ' + repr(args[:2]))

    def _detail(self, command=False):
        name = 'spotify-mock-command-detail.txt' if command else 'spotify-mock-api-detail.txt'
        method, uri, body = (self.d / name).read_text().splitlines()
        parsed = urllib.parse.urlsplit(uri)
        return method, parsed.path, urllib.parse.parse_qs(parsed.query), body

    def _player_fixture(self, volume):
        self.net._native_fixture('state', {
            'is_playing': True,
            'device': {'id': 'device-1', 'name': 'Mock speaker',
                       'volume_percent': volume, 'supports_volume': True},
            'item': {'name': 'Zażółć — próba', 'uri': 'spotify:track:search-2',
                     'type': 'track', 'artists': [{'name': 'Łódź'}]}})

    def test_tablet_device_playlist_search_play_and_volume(self):
        child = subprocess.Popen([str(self.helper), str(self.d)], stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 text=True, encoding='utf-8', bufsize=1)
        seen_ids = set()
        steps = ('devices', 'selected', 'playlists', 'tracks', 'playlist-played',
                 'searched', 'search-played', 'volume')
        try:
            for step in steps:
                ready, _, _ = select.select([child.stdout], [], [], 20)
                self.assertTrue(ready, 'HOME checkpoint timed out: ' + step)
                event = child.stdout.readline().rstrip('\n')
                if not event:
                    child.wait(timeout=2)
                    self.fail('HOME exited before ' + step + ': ' + child.stderr.read())
                self.assertEqual(event, step)
                # The C helper uses production refresh_music()/music_parse_catalog().
                # These checks observe durable parent-side results and API semantics.
                ack = (self.d / 'music-response.txt').read_text().split()
                self.assertEqual(ack[:2], ['PD10MUSIC', '2'])
                self.assertEqual(ack[3:], ['DONE'])
                self.assertNotIn(ack[2], seen_ids)
                seen_ids.add(ack[2])
                self.assertFalse((self.d / 'music-action').exists())
                settings = (self.d / 'settings').read_text()
                if step == 'devices':
                    self.assertEqual(self._detail()[:2], ('GET', '/v1/me/player/devices'))
                    self.assertIn('spotify_device=\n', settings)
                elif step == 'selected':
                    method, path, query, body = self._detail(command=True)
                    self.assertEqual((method, path, query), ('PUT', '/v1/me/player', {}))
                    self.assertEqual(json.loads(body), {'device_ids': ['device-1'], 'play': False})
                    self.assertIn('spotify_device=device-1\n', settings)
                elif step == 'playlists':
                    self.assertEqual(self._detail()[:2], ('GET', '/v1/me/playlists'))
                elif step == 'tracks':
                    self.assertEqual(self._detail()[:2], ('GET', '/v1/playlists/item-1/items'))
                elif step in ('playlist-played', 'search-played'):
                    method, path, query, body = self._detail(command=True)
                    self.assertEqual((method, path), ('PUT', '/v1/me/player/play'))
                    self.assertEqual(query, {'device_id': ['device-1']})
                    if step == 'playlist-played':
                        self.assertEqual(json.loads(body), {'context_uri': 'spotify:playlist:item-1',
                                                           'offset': {'uri': 'spotify:track:track-1'}})
                        self.assertIn('spotify_uri=spotify:track:track-1\n', settings)
                    else:
                        self.assertEqual(json.loads(body), {'uris': ['spotify:track:search-2']})
                        self.assertIn('spotify_uri=spotify:track:search-2\n', settings)
                        # The next API read reports the receiver's applied volume.
                        self._player_fixture(42)
                elif step == 'searched':
                    method, path, query, body = self._detail()
                    self.assertEqual((method, path, body), ('GET', '/v1/search', ''))
                    self.assertEqual(query['q'], ['łódź & 1'])
                    self.assertEqual(query['type'], ['track'])
                    self._player_fixture(37)
                elif step == 'volume':
                    method, path, query, body = self._detail(command=True)
                    self.assertEqual((method, path, body), ('PUT', '/v1/me/player/volume', ''))
                    self.assertEqual(query, {'volume_percent': ['42'], 'device_id': ['device-1']})
                child.stdin.write('NEXT\n')
                child.stdin.flush()
            output, error = child.communicate(timeout=5)
            self.assertEqual(child.returncode, 0, error)
            self.assertIn('PASS: actual HOME touch', output)
        finally:
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait(timeout=2)
            for stream in (child.stdin, child.stdout, child.stderr):
                if stream and not stream.closed:
                    stream.close()
        self.assertEqual(len(seen_ids), len(steps))
        self.assertNotIn('/api/token', (self.d / 'spotify-mock-requests.txt').read_text())
        for name in ('music-selection.txt', 'music-catalog.txt', 'music-response.txt',
                     'spotify-playback.txt', 'music-status.txt'):
            content = (self.d / name).read_text()
            self.assertNotIn('mock-access', content)
            self.assertNotIn('mock-refresh', content)


if __name__ == '__main__':
    unittest.main(verbosity=2)
