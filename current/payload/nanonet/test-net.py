#!/usr/bin/env python3
"""Exercise native HTTP, Cast V2 TLS, and mocked Spotify Connect without credentials/network."""
import base64, html, http.client, json, os, re, shlex, shutil, signal, socket, ssl, struct, subprocess, sys, tempfile, threading, time, unittest, urllib.parse
from pathlib import Path
P=Path(__file__).resolve().parent

def varint(n):
    out=bytearray()
    while n>127:
        out.append((n&127)|128); n>>=7
    return bytes(out)+bytes([n])
def field(n,b):
    return varint(n*8+2)+varint(len(b))+b
def getvar(b,i):
    x=0
    for k in range(10):
        c=b[i];i+=1;x|=(c&127)<<(7*k)
        if c<128:return x,i
    raise ValueError('varint')
def recvn(s,n):
    b=bytearray()
    while len(b)<n:
        x=s.recv(n-len(b))
        if not x:raise EOFError()
        b.extend(x)
    return bytes(b)
def recv(s):
    n=struct.unpack('!I',recvn(s,4))[0];assert 0<n<=32768
    b=recvn(s,n);i=0;d={}
    while i<len(b):
        k,i=getvar(b,i)
        if k%8==0:d[k//8],i=getvar(b,i)
        elif k%8==2:
            l,i=getvar(b,i);assert i+l<=len(b);d[k//8]=b[i:i+l];i+=l
        else:raise ValueError(k)
    return d,json.loads(d[6])
def send(s,ns,obj):
    b=b'\x08\x00'+field(2,b'receiver-0')+field(3,b'sender-0')+field(4,ns)+b'\x28\x00'+field(6,json.dumps(obj).encode())
    s.sendall(struct.pack('!I',len(b))+b)

def wait_for(fn,timeout=10):
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        try:
            r=fn()
            if r:return r
        except FileNotFoundError:pass
        time.sleep(.05)
    raise AssertionError('timeout waiting for '+str(fn))

class Network(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp=tempfile.TemporaryDirectory(prefix='pd10-net-'); cls.root=Path(cls.tmp.name);cls.bin=cls.root/'nano-net'
        cc=shlex.split(os.environ.get('HOSTCC',os.environ.get('CC','cc')))
        tls=['-DNANO_MBEDTLS','-lmbedtls','-lmbedx509','-lmbedcrypto'] if os.getenv('NANO_TEST_TLS')=='mbedtls' else ['-lssl','-lcrypto']
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-keyout',str(cls.root/'test-key.pem'),'-out',str(cls.root/'test-cert.pem'),'-days','2','-subj','/CN=PD10-test-only'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=30)
        subprocess.run(cc+['-std=gnu11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-deprecated-declarations','-DNANO_HOST_TEST',str(P/'nano-net.c'),'-o',str(cls.bin)]+tls,check=True,timeout=60)
        cls.spotify_status_bin=cls.root/'spotify-status-test'
        subprocess.run(cc+['-std=gnu11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-deprecated-declarations','-Wno-unused-function','-DNANO_HOST_TEST',str(P/'test-spotify-status.c'),'-Wl,--wrap=rename','-Wl,--wrap=fork','-o',str(cls.spotify_status_bin)]+tls,check=True,timeout=60)
        cls.music_json_bin=cls.root/'music-json-test'
        subprocess.run(cc+['-std=gnu11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-deprecated-declarations','-Wno-unused-function','-DNANO_HOST_TEST',str(P/'test-music-json.c'),'-o',str(cls.music_json_bin)]+tls,check=True,timeout=60)
    @classmethod
    def tearDownClass(cls):cls.tmp.cleanup()
    def setUp(self):
        self.d=Path(tempfile.mkdtemp(dir=self.root));self.data=bytes(range(256))*16
        (self.d/'runtime-version').write_text('v32.9\n')
        (self.d/'music.mp3').write_bytes(self.data);(self.d/'track').write_text('1\n')
        (self.d/'calendar.ics').write_text('BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART:20300101T090000\nSUMMARY:Lab event\nEND:VEVENT\nEND:VCALENDAR\n')
        with socket.socket() as s:s.bind(('127.0.0.1',0));self.port=s.getsockname()[1]
        self.proc=subprocess.Popen([str(self.bin),'--test-server',str(self.d),str(self.port)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        self.addCleanup(self.shutdown)
        text=wait_for(lambda: (self.d/'net-display.txt').read_text() if 'PIN ' in (self.d/'net-display.txt').read_text() else '')
        self.auth='Basic '+base64.b64encode(('nano:'+re.search(r'PIN (\d{8})',text)[1]).encode()).decode()
        wait_for(lambda:'Panel ready' in (self.d/'net-status.txt').read_text())
        code,body=self.http('GET','/',auth=True);self.assertEqual(code,200)
        self.csrf=re.search(rb'name=csrf value="([0-9a-f]{32})"',body)[1].decode()
    def shutdown(self):
        self.proc.terminate()
        try:self.proc.wait(timeout=4)
        except subprocess.TimeoutExpired:self.proc.kill();self.proc.wait()
    def http(self,method,path,body=None,auth=False,headers=None):
        h=dict(headers or {})
        if auth:h['Authorization']=self.auth
        c=http.client.HTTPConnection('127.0.0.1',self.port,timeout=5)
        try:
            c.request(method,path,body=body,headers=h);r=c.getresponse();return r.status,r.read()
        finally:c.close()
    def post(self,action,csrf=None,wait_spotify=True,spotify_success=True,**fields):
        b=urllib.parse.urlencode(dict(action=action,csrf=self.csrf if csrf is None else csrf,**fields))
        code=self.http('POST','/action',b,True,{'Content-Type':'application/x-www-form-urlencoded'})[0]
        if wait_spotify and code==303 and action.startswith('spotify_') and action not in ('spotify_auth','spotify_disconnect'):
            wait_for(lambda:(self.d/'spotify-worker.txt').read_text() in ('DONE\n','FAILED\n'),timeout=12)
            self.assertEqual((self.d/'spotify-worker.txt').read_text(),'DONE\n' if spotify_success else 'FAILED\n')
        return code
    def _music_request(self,content,mode=0o600):
        temporary=self.d/'music-action.next'
        temporary.write_bytes(content if isinstance(content,bytes) else content.encode())
        temporary.chmod(mode)
        temporary.replace(self.d/'music-action')
    def _music_taken(self):
        return not (self.d/'music-action').exists() and not (self.d/'music-action.reading').exists()
    def _alarm_settings_request(self,request_id,generation,enabled=1,hour=7,minute=45,days=62,source=2,volume=30,mode=0o600):
        body=f'PD10ALARM 1 {request_id} {generation} {enabled} {hour} {minute} {days} {source} {volume}\n'
        temporary=self.d/'alarm-settings-action.next'
        temporary.write_text(body);temporary.chmod(mode);temporary.replace(self.d/'alarm-settings-action')
    def _alarm_settings_taken(self):
        return not (self.d/'alarm-settings-action').exists() and not (self.d/'alarm-settings-reading').exists()
    def _audio_mocks(self):
        for name,kind in (('pd10-audio-control-mock','hardware'),('pd10-media-mock','media')):
            mock=self.d/name
            mock.write_text('#!'+sys.executable+'\n'+
                'import sys,time\nfrom pathlib import Path\n'+
                'root=Path(__file__).parent\nkind='+repr(kind)+'\n'+
                'command=":".join(sys.argv[1:])\n'+
                'with (root/"audio-mock-calls").open("a") as log: log.write(kind+":"+command+"\\n")\n'+
                'print(kind+":"+command,flush=True)\n'+
                'if kind=="hardware":\n'+
                ' if sys.argv[1:]!=["tone"]: sys.exit(90)\n'+
                ' deadline=time.monotonic()+30\n'+
                ' while (root/"hold-hardware-test").exists() and time.monotonic()<deadline: time.sleep(.02)\n'+
                'result=root/(kind+"-exit")\n'+
                'sys.exit(int(result.read_text()) if result.exists() else 0)\n')
            mock.chmod(0o755)
    def _audio_calls(self):
        journal=self.d/'audio-mock-calls'
        return journal.read_text().splitlines() if journal.exists() else []
    def test_amplifier_test_is_distinct_and_exclusive(self):
        self._audio_mocks();hold=self.d/'hold-hardware-test';hold.touch()
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:self._audio_calls()==['hardware:tone'])
        self.assertIn('hardware:tone',(self.d/'audio-hardware-test.txt').read_text())
        for request in ('audio-test-request','audio-hardware-test-request'):
            (self.d/request).touch()
            wait_for(lambda:not (self.d/request).exists() and 'already running' in (self.d/'audio-test-status.txt').read_text())
            self.assertEqual(self._audio_calls(),['hardware:tone'])
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
        hold.unlink()
        wait_for(lambda:'Amplifier test completed (500 ms)' in (self.d/'audio-test-status.txt').read_text())
        self.assertIn('PCM and audibility unverified',(self.d/'audio-test-status.txt').read_text())
        (self.d/'audio-test-request').touch()
        wait_for(lambda:'PCM tone submitted' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls(),['hardware:tone','media:test-tone'])
        (self.d/'pd10-audio-control-mock').unlink()
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:'native control tool missing' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls(),['hardware:tone','media:test-tone'])
    def test_audio_simultaneous_requests_and_amplifier_failure(self):
        self._audio_mocks()
        os.kill(self.proc.pid,signal.SIGSTOP)
        try:
            stopped,status=os.waitpid(self.proc.pid,os.WUNTRACED)
            self.assertEqual(stopped,self.proc.pid);self.assertTrue(os.WIFSTOPPED(status))
            (self.d/'audio-test-request').touch()
            (self.d/'audio-hardware-test-request').touch()
        finally:os.kill(self.proc.pid,signal.SIGCONT)
        wait_for(lambda:'simultaneous requests ignored' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls(),[])
        self.assertFalse((self.d/'audio-test-request').exists())
        self.assertFalse((self.d/'audio-hardware-test-request').exists())
        (self.d/'hardware-exit').write_text('1\n')
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:'Amplifier test failed or busy' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls(),['hardware:tone'])
    def test_alarm_preempts_amplifier_without_hardware_fallback(self):
        self._audio_mocks();(self.d/'hold-hardware-test').touch()
        (self.d/'media-exit').write_text('4\n')
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:self._audio_calls()==['hardware:tone'])
        previous=os.environ.get('TZ')
        try:
            os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset();now=time.localtime()
            if now.tm_sec>=55:time.sleep(61-now.tm_sec);now=time.localtime()
        finally:
            if previous is None:os.environ.pop('TZ',None)
            else:os.environ['TZ']=previous
            time.tzset()
        (self.d/'rtc.txt').write_text('NTP OK\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=2,volume=70),303)
        wait_for(lambda:'media:alarm-tone:70' in self._audio_calls())
        wait_for(lambda:'Amplifier test stopped: alarm has priority' in (self.d/'audio-test-status.txt').read_text())
        wait_for(lambda:'Built-in alarm unavailable' in (self.d/'alarm-audio-status.txt').read_text())
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        snapshot=(self.d/'alarm-settings.txt').read_text().split()
        self._alarm_settings_request('alarm_tablet_during_alarm',int(snapshot[2]),
                                     enabled=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=2,volume=26)
        wait_for(lambda:self._alarm_settings_taken() and
                 (self.d/'alarm-settings-response.txt').read_text()==
                 'PD10ALARM 1 alarm_tablet_during_alarm SAVED\n')
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:'Audio test rejected: alarm has priority' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls().count('hardware:tone'),1)
        self.assertNotIn('media:test-tone',self._audio_calls())
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
    def test_native_alarm_settings_save_and_reject_stale_or_invalid_requests(self):
        snapshot=wait_for(lambda:(self.d/'alarm-settings.txt').read_text() if (self.d/'alarm-settings.txt').exists() else '')
        self.assertEqual(snapshot,'PD10ALARM 1 1 0 6 30 62 2 25\n')
        self._alarm_settings_request('alarm_tablet_1',1,enabled=1,hour=7,minute=45,days=62,source=3,volume=30)
        expected='PD10ALARM 1 alarm_tablet_1 SAVED\n'
        wait_for(lambda:self._alarm_settings_taken() and (self.d/'alarm-settings-response.txt').read_text()==expected)
        self.assertIn('alarm=1\n',(self.d/'settings').read_text())
        self.assertIn('hour=7\n',(self.d/'settings').read_text())
        self.assertIn('minute=45\n',(self.d/'settings').read_text())
        self.assertIn('days=62\n',(self.d/'settings').read_text())
        self.assertIn('source=3\n',(self.d/'settings').read_text())
        self.assertIn('volume=30\n',(self.d/'settings').read_text())
        snapshot=(self.d/'alarm-settings.txt').read_text()
        self.assertEqual(snapshot,'PD10ALARM 1 2 1 7 45 62 3 30\n')
        self.assertEqual((self.d/'alarm-settings.txt').stat().st_mode&0o777,0o600)
        self._alarm_settings_request('alarm_tablet_stale',1,hour=9)
        wait_for(lambda:self._alarm_settings_taken() and
                 (self.d/'alarm-settings-response.txt').read_text()=='PD10ALARM 1 alarm_tablet_stale STALE\n')
        self.assertEqual((self.d/'alarm-settings.txt').read_text(),snapshot)
        self._alarm_settings_request('alarm_tablet_invalid',2,days=0)
        wait_for(lambda:self._alarm_settings_taken() and
                 (self.d/'alarm-settings-response.txt').read_text()=='PD10ALARM 1 alarm_tablet_invalid FAILED\n')
        self.assertEqual((self.d/'alarm-settings.txt').read_text(),snapshot)
    def _spotify_fixture(self):
        self.assertEqual(self.post('save',spotify_client='lab-client',spotify_device='device-1',spotify_uri='spotify:playlist:item-1'),303)
        token=self.d/'spotify-token'
        token.write_text('access=mock-access\nrefresh=mock-refresh\nclient=lab-client\nexpires='+str(int(time.time())+3600)+'\n')
        token.chmod(0o600)
    def _native_request(self,action,arg='-',success=True,wait=True):
        serial=getattr(self,'native_serial',0)+1;self.native_serial=serial
        request_id=f'native_{serial}'
        self._music_request(f'PD10MUSIC 2 {request_id} {action} {arg}\n')
        if wait:
            expected=f'PD10MUSIC 2 {request_id} '+('DONE' if success else 'FAILED')+'\n'
            wait_for(lambda:self._music_taken() and (self.d/'music-response.txt').read_text()==expected,timeout=14)
            self.assertEqual((self.d/'music-response.txt').stat().st_mode&0o777,0o600)
        return request_id
    def _native_catalog(self,request_id):
        path=self.d/'music-catalog.txt';data=path.read_text();self.assertLess(len(data),32768)
        self.assertEqual(path.stat().st_mode&0o777,0o600)
        head,*lines=data.splitlines();fields=head.split(' ')
        self.assertEqual(fields[:3],['PD10MUSIC','2',request_id]);self.assertEqual(len(fields),8)
        result=dict(kind=fields[3],offset=int(fields[4]),next=int(fields[5]),total=int(fields[6]),
                    context='' if fields[7]=='-' else bytes.fromhex(fields[7]).decode(),rows=[])
        for line in lines:
            tag,kind,key,flags,title,subtitle=line.split(' ');self.assertEqual(tag,'ITEM')
            result['rows'].append(dict(type=kind,key=key,flags=int(flags),title=bytes.fromhex(title).decode(),
                                       subtitle='' if subtitle=='-' else bytes.fromhex(subtitle).decode()))
        self.assertLessEqual(len(result['rows']),30)
        return result
    def _native_fixture(self,kind,value):
        (self.d/f'spotify-fixture-{kind}.json').write_text(json.dumps(value,ensure_ascii=True))
    def test_native_music_json_contract(self):
        subprocess.run([str(self.music_json_bin)],check=True,timeout=10)
    def test_native_spotify_complete_tablet_workflow(self):
        self._spotify_fixture()
        self.assertEqual(self.post('save',spotify_device='',spotify_uri=''),303)
        devices=self._native_request('spotify_devices');catalog=self._native_catalog(devices)
        self.assertEqual(catalog['rows'][0]['title'],'Mock speaker')
        self.assertEqual(catalog['rows'][0]['type'],'device')
        self._native_request('music_select',f'{devices}:0')
        self.assertIn('spotify_device=device-1\n',(self.d/'settings').read_text())
        self.assertIn('SPOTIFY device-1 ',(self.d/'music-selection.txt').read_text())
        lists=self._native_request('spotify_playlists','0');catalog=self._native_catalog(lists)
        self.assertEqual(catalog['rows'][0]['key'],'spotify:playlist:item-1')
        tracks=self._native_request('music_open',f'{lists}:0');catalog=self._native_catalog(tracks)
        self.assertEqual(catalog['kind'],'playlist_tracks')
        self.assertEqual(catalog['rows'][0]['title'],'Mock track')  # album occurs first in JSON
        self.assertEqual(catalog['rows'][0]['key'],'spotify:track:track-1')
        self.assertIn('/v1/playlists/item-1/items?',(self.d/'spotify-mock-api-detail.txt').read_text())
        self._native_request('music_play',f'{tracks}:0')
        command=(self.d/'spotify-mock-command-detail.txt').read_text().splitlines()
        self.assertEqual(command[0],'PUT');self.assertIn('device_id=device-1',command[1])
        self.assertEqual(json.loads(command[2]),{'context_uri':'spotify:playlist:item-1','offset':{'uri':'spotify:track:track-1'}})
        self.assertIn('spotify_uri=spotify:track:track-1\n',(self.d/'settings').read_text())
        self.assertEqual(self._native_catalog(tracks)['kind'],'playlist_tracks')
        self._native_request('spotify_play')
        self.assertEqual((self.d/'spotify-mock-command-detail.txt').read_text().splitlines()[2],'')
        for action in ('spotify_pause','spotify_next','spotify_previous'):
            self._native_request(action)
            self.assertIn('device_id=device-1',(self.d/'spotify-mock-command-detail.txt').read_text())
        self._native_request('spotify_volume','43')
        self.assertIn('volume_percent=43&device_id=device-1',(self.d/'spotify-mock-command-detail.txt').read_text())
        self._native_request('spotify_state')
        self.assertIn('Track: Mock track',(self.d/'spotify-playback.txt').read_text())
        self.assertIn('Artist: Mock artist',(self.d/'spotify-playback.txt').read_text())
        saved=self._native_request('spotify_saved','0')
        self.assertEqual(self._native_catalog(saved)['rows'][0]['title'],'Mock track')
        for secret in ('mock-access','mock-refresh'):
            for name in ('music-selection.txt','music-catalog.txt','music-response.txt','spotify-playback.txt','music-status.txt'):
                self.assertNotIn(secret,(self.d/name).read_text())
    def test_native_search_tracks_albums_artists_and_paging(self):
        self._spotify_fixture();query='Łódź "Żółć" & test'
        searched=self._native_request('spotify_search','track:'+query.encode().hex())
        self.assertEqual(self._native_catalog(searched)['kind'],'search_track')
        request=(self.d/'spotify-mock-api-detail.txt').read_text().splitlines()[1]
        self.assertEqual(urllib.parse.parse_qs(urllib.parse.urlsplit(request).query)['q'],[query])
        self._native_request('music_play',f'{searched}:0')
        self.assertEqual(json.loads((self.d/'spotify-mock-command-detail.txt').read_text().splitlines()[2]),{'uris':['spotify:track:track-1']})
        for kind,browse in (('album','album_tracks'),('artist','artist_albums')):
            found=self._native_request('spotify_search',kind+':'+query.encode().hex())
            self.assertEqual(self._native_catalog(found)['rows'][0]['type'],kind)
            self._native_request('music_play',f'{found}:0')
            self.assertEqual(json.loads((self.d/'spotify-mock-command-detail.txt').read_text().splitlines()[2]),{'context_uri':f'spotify:{kind}:{kind}-1'})
            self.assertIn(f'spotify_uri=spotify:{kind}:{kind}-1\n',(self.d/'settings').read_text())
            opened=self._native_request('music_open',f'{found}:0')
            self.assertEqual(self._native_catalog(opened)['kind'],browse)
            refreshed=self._native_request('music_page',f'{opened}:0')
            self.assertEqual(self._native_catalog(refreshed)['kind'],browse)
        rows=[{'album':{'name':'Wrong album','uri':'spotify:album:wrong'},'type':'track',
               'name':f'Żółć "piosenka" 🎵 {i}','uri':f'spotify:track:track-{i}',
               'artists':[{'name':'Łukasz'}]} for i in range(10)]
        self._native_fixture('search',{'tracks':{'items':rows,'offset':0,'limit':10,'total':23,'next':'https://untrusted.example/ignored'}})
        first=self._native_request('spotify_search','track:'+b'query'.hex());page=self._native_catalog(first)
        self.assertEqual((page['next'],page['total']),(10,23));self.assertEqual(page['rows'][0]['title'],'Żółć "piosenka" 🎵 0')
        self.assertEqual(page['rows'][0]['subtitle'],'Łukasz')
        self._native_fixture('search',{'tracks':{'items':rows,'offset':10,'limit':10,'total':23,'next':'https://api.spotify.com/v1/search?offset=20'}})
        second=self._native_request('music_page',f'{first}:10');self.assertEqual(self._native_catalog(second)['offset'],10)
        detail=(self.d/'spotify-mock-api-detail.txt').read_text()
        self.assertIn('/v1/search?type=track&limit=10&offset=10&q=query',detail);self.assertNotIn('untrusted.example',detail)
        refreshed=self._native_request('music_page',f'{second}:10');self.assertEqual(self._native_catalog(refreshed)['offset'],10)
        before=(self.d/'spotify-mock-requests.txt').read_text()
        self._native_request('music_play',f'{first}:0',success=False)
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),before)
    def test_native_music_invalid_catalog_input_and_error_results(self):
        self._native_request('spotify_devices',success=False)
        self.assertIn('Authorize Spotify',(self.d/'music-status.txt').read_text())
        self._spotify_fixture()
        for action,arg in (('spotify_search','track:0'),('spotify_search','track:00'),
                           ('spotify_search','track:ff'),('spotify_search','track:0a'),
                           ('spotify_search','track:'+b'x'.hex()*129),('spotify_search','playlist:61'),
                           ('spotify_volume','101'),('cast_volume','71'),('spotify_playlists','-1'),
                           ('music_select','missing:0'),('music_play','spotify:track:inject'),
                           ('spotify_disconnect','-')):
            with self.subTest(action=action,arg=arg):self._native_request(action,arg,success=False)
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
        self._native_fixture('devices',{'devices':[{'id':None,'name':'No id','is_restricted':False},
                                                 {'id':'restricted','name':'Restricted','is_restricted':True}]})
        devices=self._native_request('spotify_devices');self.assertEqual([x['flags']&2 for x in self._native_catalog(devices)['rows']],[2,2])
        before=(self.d/'spotify-mock-requests.txt').read_text()
        for index in (0,1,2):self._native_request('music_select',f'{devices}:{index}',success=False)
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),before)
        (self.d/'spotify-fixture-devices.json').write_text('{"devices":[{"id":"bad","name":"bad"}],"bad":true}garbage')
        self._native_request('spotify_devices',success=False)
        self.assertIn('invalid or unsupported catalog',(self.d/'spotify-status.txt').read_text())
        self.assertEqual(self._native_catalog(devices)['rows'][0]['title'],'No id')
        (self.d/'spotify-fixture-devices.json').unlink()
        for code,message in ((403,'access denied'),(404,'unavailable'),(429,'rate limit')):
            (self.d/'spotify-api-status').write_text(str(code))
            self._native_request('spotify_devices',success=False)
            self.assertIn(message,(self.d/'spotify-status.txt').read_text())
        (self.d/'spotify-api-status').unlink()
        (self.d/'spotify-api-once-status').write_text('401\n')
        (self.d/'spotify-token-response.json').write_text('{"access_token":"renewed-access","refresh_token":"renewed-refresh","expires_in":3600}')
        result=self._native_request('spotify_devices');self.assertEqual(self._native_catalog(result)['rows'][0]['title'],'Mock speaker')
        self.assertIn('POST /api/token\n',(self.d/'spotify-mock-requests.txt').read_text())
        self.assertIn('access=renewed-access\n',(self.d/'spotify-token').read_text())
    def test_native_music_parent_commit_and_catalog_io_failures(self):
        self._spotify_fixture()
        self._native_fixture('devices',{'devices':[{'id':'device-2','name':'Kitchen','supports_volume':False}]})
        devices=self._native_request('spotify_devices')
        settings=self.d/'settings';old=settings.read_text();settings.unlink();settings.mkdir()
        self._native_request('music_select',f'{devices}:0',success=False)
        self.assertIn('settings could not be saved',(self.d/'spotify-status.txt').read_text())
        self.assertIn('SPOTIFY device-1 ',(self.d/'music-selection.txt').read_text())
        settings.rmdir();settings.write_text(old);settings.chmod(0o600)
        self._native_request('music_select',f'{devices}:0')
        self.assertIn('spotify_device=device-2\n',settings.read_text())
        # A regular web save must see the selection committed in the daemon,
        # rather than reverting a change that existed only in a forked child.
        self.assertEqual(self.post('save',hour=8),303)
        self.assertIn('spotify_device=device-2\n',settings.read_text())
        before=(self.d/'spotify-mock-requests.txt').read_text()
        self._native_request('spotify_volume','50',success=False)
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),before)
        self.assertIn('does not support volume',(self.d/'spotify-status.txt').read_text())
        (self.d/'music-catalog.txt').unlink();(self.d/'music-catalog.txt').mkdir()
        self._native_request('spotify_playlists','0',success=False)
        self.assertIn('could not be published',(self.d/'spotify-status.txt').read_text())
    def test_native_music_busy_offline_rate_limit_and_identity(self):
        self._spotify_fixture();(self.d/'spotify-mock-delay').write_text('3\n')
        first=self._native_request('spotify_devices',wait=False)
        wait_for(lambda:(self.d/'music-response.txt').read_text()==f'PD10MUSIC 2 {first} RUNNING\n')
        self.assertEqual(self.post('save',spotify_device='device-other'),422)
        self._native_request('spotify_next',success=False)
        wait_for(lambda:(self.d/'music-response.txt').read_text()==f'PD10MUSIC 2 {first} DONE\n')
        self.assertEqual(self._native_catalog(first)['rows'][0]['title'],'Mock speaker')
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),'GET /v1/me/player/devices\n')
        (self.d/'spotify-mock-delay').unlink()
        (self.d/'test-network-offline').touch();wait_for(lambda:'waiting for Wi-Fi' in (self.d/'net-display.txt').read_text())
        self._native_request('spotify_state',success=False)
        self.assertIn('Connect Wi-Fi',(self.d/'music-status.txt').read_text())
        (self.d/'test-network-offline').unlink();wait_for(lambda:'PIN ' in (self.d/'net-display.txt').read_text())
        (self.d/'spotify-api-status').write_text('429\n');(self.d/'spotify-mock-retry-after').write_text('60\n')
        self._native_request('spotify_devices',success=False)
        journal=(self.d/'spotify-mock-requests.txt').read_text()
        self._native_request('spotify_devices',success=False)
        self.assertIn('Retry-After',(self.d/'music-status.txt').read_text())
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),journal)
        (self.d/'spotify-api-status').unlink();(self.d/'spotify-retry-after.txt').write_text('1\n')
        self._native_request('spotify_state')
        self.assertIn('Mock speaker'.encode().hex(),(self.d/'music-selection.txt').read_text())
        self.assertEqual(self.post('save',spotify_device='changed-device'),303)
        selection=(self.d/'music-selection.txt').read_text()
        self.assertIn('SPOTIFY changed-device '+b'changed-device'.hex(),selection)
        self.assertNotIn('Mock speaker'.encode().hex(),selection);self.assertIn('VOLUME -1\n',selection)
    def test_native_cast_selection_and_local_media_tls(self):
        # No Spotify token is needed for Google Cast; the two device systems
        # stay separate, including their selection and playback API.
        (self.d/'cast-devices.txt').write_text('127.0.0.1 Kitchen._googlecast._tcp.local\n127.0.0.1 Duplicate._googlecast._tcp.local\n203.0.113.8 Remote._googlecast._tcp.local\n')
        devices=self._native_request('cast_devices');catalog=self._native_catalog(devices)
        self.assertEqual(len(catalog['rows']),1);self.assertEqual(catalog['rows'][0]['title'],'Kitchen')
        self._native_request('music_select',f'{devices}:0')
        self.assertIn('cast=127.0.0.1\n',(self.d/'settings').read_text())
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
        errors=[];seen=[];ready=threading.Event()
        def receiver():
            try:
                ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.maximum_version=ssl.TLSVersion.TLSv1_2
                ctx.load_cert_chain(self.root/'test-cert.pem',self.root/'test-key.pem')
                with socket.socket() as ss:
                    ss.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);ss.bind(('127.0.0.1',8009));ss.listen();ss.settimeout(15);ready.set()
                    for final in ('LOAD','SET_VOLUME','PAUSE','PLAY','STOP'):
                        sock,_=ss.accept();sock.settimeout(5)
                        with ctx.wrap_socket(sock,server_side=True) as stream:
                            while True:
                                d,j=recv(stream);kind=j['type'];ns=d[4];rid=j.get('requestId');seen.append((kind,j))
                                if kind=='CONNECT':continue
                                if kind=='GET_STATUS' and ns.endswith(b'.receiver'):
                                    send(stream,ns,{'type':'RECEIVER_STATUS','requestId':rid,'status':{'applications':[{'appId':'CC1AD845','transportId':'transport-1'}]}})
                                elif kind=='GET_STATUS':send(stream,ns,{'type':'MEDIA_STATUS','requestId':rid,'status':[{'mediaSessionId':1,'playerState':'PLAYING'}]})
                                elif kind=='SET_VOLUME':
                                    send(stream,ns,{'type':'RECEIVER_STATUS','requestId':rid,'status':{}})
                                    if final=='SET_VOLUME':self.assertEqual(j['volume']['level'],0);break
                                elif kind=='LOAD':
                                    target=urllib.parse.urlsplit(j['media']['contentId'])
                                    self.assertEqual(self.http('GET',target.path),(200,self.data))
                                    send(stream,ns,{'type':'MEDIA_STATUS','requestId':rid,'status':[{'mediaSessionId':1,'playerState':'PLAYING'}]});break
                                elif kind in ('PAUSE','PLAY','STOP'):
                                    self.assertEqual(kind,final);send(stream,ns,{'type':'MEDIA_STATUS','requestId':rid,'status':[{'mediaSessionId':1,'playerState':'PAUSED'}]});break
                                else:raise AssertionError(kind)
            except Exception as error:errors.append(repr(error));ready.set()
        thread=threading.Thread(target=receiver,daemon=True);thread.start();self.assertTrue(ready.wait(5));self.assertEqual(errors,[])
        for action,arg in (('cast_mp3','-'),('cast_volume','0'),('cast_pause','-'),('cast_play','-'),('cast_stop','-')):
            self._native_request(action,arg)
        thread.join(5);self.assertFalse(thread.is_alive());self.assertEqual(errors,[])
        self.assertIn('cast_music_volume=0\n',(self.d/'settings').read_text())
        self.assertIn('volume=25\n',(self.d/'settings').read_text())  # alarm level preserved
        self.assertIn('CASTVOLUME 0\n',(self.d/'music-selection.txt').read_text())
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
    def test_audio_channel_tests_stop_and_error_classification(self):
        self._audio_mocks()
        for request,command,label in (('audio-test-left-request','test-tone-left','pcm-left'),
                                      ('audio-test-right-request','test-tone-right','pcm-right'),
                                      ('audio-test-src2-late-request','test-tone-src2-late','pcm-src2-late'),
                                      ('audio-test-src2-settled-request','test-tone-src2-settled','pcm-src2-settled'),
                                      ('audio-test-matrix-request','test-tone-matrix','pcm-matrix')):
            (self.d/request).touch()
            wait_for(lambda:(self.d/'audio-test-result.txt').read_text()==f'TEST={label} STATE=DONE\n')
            invocation='media:'+command
            if label=='pcm-matrix':
                invocation+=':'+str(self.d/'music.mp3')
            self.assertIn(invocation,self._audio_calls())
            self.assertIn(invocation,(self.d/('audio-test-'+label.removeprefix('pcm-')+'.txt')).read_text())
        for code,expected in ((6,'initialization/route'),(5,'transfer/drain'),(75,'exclusive PCM'),(4,'device missing')):
            (self.d/'media-exit').write_text(str(code));(self.d/'audio-test-request').touch()
            wait_for(lambda:not (self.d/'audio-test-request').exists() and expected in (self.d/'audio-test-status.txt').read_text()
                     and (self.d/'audio-test-result.txt').read_text()=='TEST=pcm STATE=FAILED\n')
        (self.d/'hold-hardware-test').touch();(self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:(self.d/'audio-test-result.txt').read_text()=='TEST=amplifier STATE=RUNNING\n')
        (self.d/'audio-test-stop-request').touch()
        wait_for(lambda:(self.d/'audio-test-result.txt').read_text()=='TEST=amplifier STATE=STOPPED\n')
        self.assertIn('stopped by user',(self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
    def test_spotify_terminal_status_publication(self):
        # Inspect the real reaper exactly at terminal rename, including failed
        # and signalled children. A longer polling timeout cannot hide a race.
        with tempfile.TemporaryDirectory(prefix='spotify-status-',dir=self.root) as directory:
            subprocess.run([str(self.spotify_status_bin),directory],check=True,timeout=30)
    def test_native_music_controls_use_whitelisted_spotify_worker(self):
        self._spotify_fixture()
        for action,route,filename,expected in (
            ('spotify_devices','GET /v1/me/player/devices','spotify-devices.txt','Mock speaker'),
            ('spotify_playlists','GET /v1/me/playlists','spotify-playlists.txt','Mock playlist'),
            ('spotify_saved','GET /v1/me/tracks','spotify-saved.txt','Mock track'),
            ('spotify_state','GET /v1/me/player','spotify-playback.txt','Mock artist'),
            ('spotify_play','PUT /v1/me/player/play',None,None),
            ('spotify_pause','PUT /v1/me/player/pause',None,None),
            ('spotify_next','POST /v1/me/player/next',None,None),
            ('spotify_previous','POST /v1/me/player/previous',None,None),
        ):
            with self.subTest(action=action):
                journal=self.d/'spotify-mock-requests.txt'
                before=journal.read_text().count(route+'\n') if journal.exists() else 0
                self._music_request(action+'\n')
                # Both files are separate snapshots; wait for the complete
                # result and the API call belonging to this request.
                wait_for(lambda:self._music_taken()
                         and journal.read_text().count(route+'\n')==before+1
                         and (self.d/'spotify-worker.txt').read_text()=='DONE\n'
                         and 'completed' in (self.d/'music-status.txt').read_text())
                self.assertIn('completed',(self.d/'music-status.txt').read_text())
                if filename:self.assertIn(expected,(self.d/filename).read_text())
        requests=(self.d/'spotify-mock-requests.txt').read_text()
        self.assertNotIn('mock-access',requests)
        self.assertNotIn('mock-refresh',requests)
    def test_native_music_invalid_private_file_and_authorization(self):
        self._music_request('spotify_next\n')
        wait_for(lambda:self._music_taken() and 'Authorize Spotify' in (self.d/'music-status.txt').read_text())
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
        for invalid in (b'spotify_disconnect\n',b'spotify_next\nspotify_pause\n',b'spotify_next\0\n',b'x'*64):
            self._music_request(invalid)
            wait_for(lambda:self._music_taken() and 'Invalid music' in (self.d/'music-status.txt').read_text())
        self._music_request('spotify_next\n',0o644)
        wait_for(lambda:self._music_taken() and 'private regular file' in (self.d/'music-status.txt').read_text())
        protected=self.d/'protected-music-request'
        protected.write_text('spotify_next\n')
        (self.d/'music-action').symlink_to(protected)
        wait_for(lambda:self._music_taken() and 'private regular file' in (self.d/'music-status.txt').read_text())
        self.assertEqual(protected.read_text(),'spotify_next\n')
        os.mkfifo(self.d/'music-action',0o600)
        wait_for(lambda:self._music_taken() and 'private regular file' in (self.d/'music-status.txt').read_text())
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
    def test_native_music_offline_busy_and_failed_worker(self):
        self._spotify_fixture()
        (self.d/'test-network-offline').touch()
        wait_for(lambda:'waiting for Wi-Fi' in (self.d/'net-display.txt').read_text())
        self._music_request('spotify_next\n')
        wait_for(lambda:self._music_taken() and 'Connect Wi-Fi' in (self.d/'music-status.txt').read_text())
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
        (self.d/'test-network-offline').unlink()
        wait_for(lambda:'PIN ' in (self.d/'net-display.txt').read_text())
        (self.d/'spotify-mock-delay').write_text('4\n')
        self._music_request('spotify_devices\n')
        wait_for(lambda:(self.d/'spotify-worker.txt').read_text()=='RUNNING\n')
        self._music_request('spotify_next\n')
        wait_for(lambda:self._music_taken() and 'busy' in (self.d/'music-status.txt').read_text())
        wait_for(lambda:(self.d/'spotify-worker.txt').read_text()=='DONE\n')
        self.assertEqual((self.d/'spotify-mock-requests.txt').read_text(),'GET /v1/me/player/devices\n')
        (self.d/'spotify-mock-delay').unlink()
        (self.d/'spotify-api-status').write_text('403\n')
        journal=self.d/'spotify-mock-requests.txt'
        route='PUT /v1/me/player/pause\n'
        before=journal.read_text().count(route)
        self._music_request('spotify_pause\n')
        wait_for(lambda:self._music_taken()
                 and journal.read_text().count(route)==before+1
                 and (self.d/'spotify-worker.txt').read_text()=='FAILED\n'
                 and 'request failed' in (self.d/'music-status.txt').read_text())
        self.assertIn('command failed',(self.d/'spotify-status.txt').read_text())
        self.assertIn('request failed',(self.d/'music-status.txt').read_text())
    def _slow_http_alarm(self,body):
        tone=self.d/'pd10-media-mock'
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s:%s\\n" "$1" "$2"\nexit 4\n')
        tone.chmod(0o755)
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=50:time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=2),303)
        request=(f'POST /action HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nAuthorization: {self.auth}\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: 8192\r\n\r\ncsrf=' if body else f'GET / HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nX-Slow: ')
        finished=threading.Event()
        with socket.create_connection(('127.0.0.1',self.port),timeout=2) as slow:
            slow.sendall(request.encode())
            def drip():
                while not finished.wait(.15):
                    try:slow.sendall(b'x')
                    except OSError:return
            thread=threading.Thread(target=drip,daemon=True);thread.start()
            try:
                # Trust becomes available while the partial request is already
                # being read. Every recv gets data within its old 2s timeout.
                time.sleep(.2)
                (self.d/'rtc.txt').write_text('MANUAL / trusted\n')
                started=time.monotonic()
                wait_for(lambda:'RINGING' in (self.d/'alarm-status.txt').read_text(),timeout=4.5)
                self.assertLess(time.monotonic()-started,4.5)
                wait_for(lambda:'alarm-tone' in (self.d/'alarm-audio.txt').read_text(),timeout=2)
                (self.d/'alarm-dismiss').touch()
                wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text(),timeout=3)
            finally:
                finished.set();thread.join(timeout=2)
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
    def test_slow_http_header_cannot_starve_offline_alarm(self):
        self._slow_http_alarm(False)
    def test_slow_http_body_cannot_starve_offline_alarm(self):
        self._slow_http_alarm(True)
    def test_auth_csrf_settings_calendar(self):
        self.assertEqual(self.http('GET','/')[0],401)
        self.assertEqual(self.http('GET','/',auth=True,headers={'Host':'evil.example'})[0],400)
        self.assertEqual(self.post('save',csrf='bad',volume=20),403)
        self.assertEqual(self.post('save',volume=99),422)
        self.assertEqual(self.post('save',cast='8.8.8.8'),422)
        self.assertEqual(self.post('save',ics='http://attacker.example/file'),422)
        self.assertEqual(self.post('save',volume=32,hour=7,minute=15,cast='127.0.0.1'),303)
        code,b=self.http('GET','/config',auth=True);self.assertEqual(code,200);self.assertIn(b'volume=32',b)
        wait_for(lambda:'Lab event' in (self.d/'net-calendar.txt').read_text())
        self.assertEqual(self.http('GET','/media/wrong')[0],401)
    def test_settings_validation_and_boot_log(self):
        def submit(pairs):
            b=urllib.parse.urlencode(pairs)
            return self.http('POST','/action',b,True,{'Content-Type':'application/x-www-form-urlencoded'})
        good=[('csrf',self.csrf),('action','save'),('volume','31'),('lat','50,05'),('lon','19,94')]
        code,b=submit(good);self.assertEqual(code,303)
        saved=(self.d/'settings').read_bytes();self.assertIn(b'lat=50.05',saved)
        self.assertIn(b'lon=19.94',saved);self.assertIn(b'volume=31',saved)
        code,b=submit([('csrf',self.csrf),('volume','29')]);self.assertEqual(code,303)
        saved=(self.d/'settings').read_bytes();self.assertIn(b'volume=29',saved)
        code,b=submit([('csrf','expired'),('action','save'),('volume','21')]);self.assertEqual(code,403)
        self.assertIn(b'CSRF',b);self.assertEqual((self.d/'settings').read_bytes(),saved)
        code,b=submit([('csrf',self.csrf),('action','save'),('volume','21'),('minute','99')]);self.assertEqual(code,422)
        self.assertIn(b'Invalid minute',b);self.assertIn(b'name="volume" value="21"',b)
        self.assertEqual((self.d/'settings').read_bytes(),saved)
        code,b=submit([('csrf',self.csrf),('csrf',self.csrf),('volume','12')]);self.assertEqual(code,403)
        code,b=submit([('csrf',self.csrf),('volume','12'),('volume','13')]);self.assertEqual(code,422)
        self.assertEqual((self.d/'settings').read_bytes(),saved)
        code,b=self.http('GET','/?saved=1',auth=True);self.assertEqual(code,200);self.assertIn(b'Settings saved',b)
        (self.d/'boot-timing.txt').write_text('[1.00] stage0\n')
        self.assertEqual(self.http('GET','/boot-log')[0],401)
        self.assertEqual(self.http('GET','/boot-log',auth=True),(200,b'[1.00] stage0\n'))
        (self.d/'settings').unlink();(self.d/'settings').mkdir()
        code,b=submit([('csrf',self.csrf),('volume','22')]);self.assertEqual(code,500)
        self.assertIn(b'storage write failed',b)
        code,b=self.http('GET','/config',auth=True);self.assertIn(b'volume=29',b)

    def test_google_ics_is_saved_hidden_preserved_and_clearable(self):
        url='https://calendar.google.com/calendar/ical/example%40group.calendar.google.com/private-token/basic.ics'
        pairs=[('csrf',self.csrf),('action','save'),('ics',url)]
        code,_=self.http('POST','/action',urllib.parse.urlencode(pairs),True,{'Content-Type':'application/x-www-form-urlencoded'})
        self.assertEqual(code,303)
        settings=(self.d/'settings').read_bytes()
        self.assertIn(('ics='+url).encode(),settings)
        code,page=self.http('GET','/?saved=1',auth=True)
        self.assertEqual(code,200)
        self.assertIn(b'Google ICS (zapisany',page)
        self.assertNotIn(url.encode(),page)

        pairs=[('csrf',self.csrf),('action','save'),('ics',''),('volume','35')]
        code,_=self.http('POST','/action',urllib.parse.urlencode(pairs),True,{'Content-Type':'application/x-www-form-urlencoded'})
        self.assertEqual(code,303)
        self.assertIn(('ics='+url).encode(),(self.d/'settings').read_bytes())

        self.assertEqual(self.post('clearics'),303)
        code,config=self.http('GET','/config',auth=True)
        self.assertEqual(code,200)
        self.assertNotIn(url.encode(),config)

    def test_google_calendar_sync_restart_failure_and_cache_removal(self):
        url='https://calendar.google.com/calendar/ical/example%40group.calendar.google.com/private-token/basic.ics'
        summary='Długa nazwa wydarzenia Zażółć gęślą jaźń – spotkanie Kraków'
        fixture=('BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART:20901231T090000\nSUMMARY:'+summary+
                 '\nEND:VEVENT\nEND:VCALENDAR\n')
        (self.d/'calendar.ics').unlink()
        (self.d/'google-response.ics').write_text(fixture,encoding='utf-8')
        self.assertEqual(self.post('save',ics=url),303)
        wait_for(lambda:'Calendar HTTPS=OK' in (self.d/'net-status.txt').read_text())
        try:wait_for(lambda:summary in (self.d/'net-calendar.txt').read_text(encoding='utf-8'))
        except AssertionError:self.fail(f"calendar text missing; status={(self.d/'net-status.txt').read_text()!r}; agenda={(self.d/'net-calendar.txt').read_text(encoding='utf-8')!r}")
        self.assertEqual((self.d/'google.ics').read_text(encoding='utf-8'),fixture)

        self.shutdown()
        (self.d/'net-status.txt').unlink(missing_ok=True)
        (self.d/'net-display.txt').unlink(missing_ok=True)
        self.proc=subprocess.Popen([str(self.bin),'--test-server',str(self.d),str(self.port)],
                                   stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        display=wait_for(lambda:(self.d/'net-display.txt').read_text()
                         if 'PIN ' in (self.d/'net-display.txt').read_text() else '')
        self.auth='Basic '+base64.b64encode(('nano:'+re.search(r'PIN (\d{8})',display)[1]).encode()).decode()
        def panel_ready():
            try:return self.http('GET','/',auth=True)[0]==200
            except OSError:return False
        wait_for(panel_ready)
        wait_for(lambda:'Calendar HTTPS=OK' in (self.d/'net-status.txt').read_text())
        wait_for(lambda:summary in (self.d/'net-calendar.txt').read_text(encoding='utf-8'))
        page=self.http('GET','/',auth=True)[1]
        self.csrf=re.search(rb'name=csrf value="([0-9a-f]{32})"',page)[1].decode()
        self.assertIn(b'Nano Home v32.9',page)
        self.assertNotIn(url.encode(),page)
        self.assertIn(url.encode(),self.http('GET','/config',auth=True)[1])

        (self.d/'google-response.ics').write_text('not a calendar\n')
        self.assertEqual(self.post('sync'),303)
        wait_for(lambda:'Calendar HTTPS=failed' in (self.d/'net-status.txt').read_text())
        self.assertTrue((self.d/'google.ics').exists())
        self.assertIn(summary,(self.d/'net-calendar.txt').read_text(encoding='utf-8'))

        self.assertEqual(self.post('clearics'),303)
        self.assertFalse((self.d/'google.ics').exists())
        self.assertNotIn(summary,(self.d/'net-calendar.txt').read_text(encoding='utf-8'))
        self.assertNotIn(b'ics='+url.encode(),(self.d/'settings').read_bytes())

    def test_weather_configuration_cache_and_offline_states(self):
        (self.d/'weather-response.json').write_text(
            '{"current":{"temperature_2m":12.3,"weather_code":3}}\n')
        self.assertEqual(self.post('save',lat='50.06143',lon='19.93658'),303)
        self.assertEqual(self.post('sync'),303)
        wait_for(lambda:'STATE=OK TEMP=12.3 CODE=3' in (self.d/'net-weather.txt').read_text())
        self.assertIn('LAT=50.06143 LON=19.93658',(self.d/'net-weather.txt').read_text())

        (self.d/'weather-response.json').unlink()
        self.assertEqual(self.post('sync'),303)
        wait_for(lambda:(self.d/'net-weather.txt').read_text().startswith('STATE=STALE '))
        self.assertIn('TEMP=12.3 CODE=3',(self.d/'net-weather.txt').read_text())

        self.assertEqual(self.post('save',lat='',lon=''),303)
        self.assertEqual(self.post('sync'),303)
        wait_for(lambda:(self.d/'net-weather.txt').read_text()=='STATE=NO_LOCATION\n')

        self.assertEqual(self.post('save',lat='50.06143',lon='19.93658'),303)
        self.assertEqual(self.post('sync'),303)
        wait_for(lambda:(self.d/'net-weather.txt').read_text()=='STATE=OFFLINE\n')

    def test_spotify_oauth_diagnostics_and_extensions(self):
        redirect='http://127.0.0.1:8888/callback'
        self.assertEqual(self.post('save',spotify_client='test-client-id',spotify_redirect=redirect),303)
        status=self.d/'spotify-status.txt'; authlog=self.d/'spotify-auth.log'; token=self.d/'spotify-token'
        page=self.http('GET','/',auth=True)[1]
        self.assertIn(b'<button type=button disabled>',page)
        def begin():
            self.assertEqual(self.post('spotify_auth'),303)
            page=self.http('GET','/',auth=True)[1]
            link=html.unescape(re.search(rb'<a rel=noreferrer href="([^"]+)">Spotify authorization',page)[1].decode())
            return urllib.parse.parse_qs(urllib.parse.urlsplit(link).query)['state'][0]
        def reject(cb,expected):
            self.assertEqual(self.post('spotify_callback',spotify_callback=cb,spotify_success=False),303)
            self.assertIn(expected,status.read_text());self.assertEqual(authlog.read_text(),status.read_text())
            self.assertFalse(token.exists());self.assertNotIn('private-test-code',authlog.read_text())
        state=begin();reject(redirect+'?code=private-test-code&state=wrong','callback rejected: state mismatch')
        state=begin();reject(redirect+'?code=&state='+state,'callback rejected: code missing')
        state=begin();reject(redirect+'-wrong?code=private-test-code&state='+state,'callback rejected: malformed URL')
        state=begin();reject(redirect+'?code=private-test-code&state='+state+'&state='+state,'callback rejected: malformed URL')
        state=begin();reject(redirect+'?error=access_denied&state='+state,'callback rejected: authorization denied')
        state=begin();cb=redirect+'?code=private-test-code&state='+state
        (self.d/'spotify-mock-token-status').write_text('400\n');reject(cb,'token endpoint HTTP 400')
        (self.d/'spotify-mock-token-status').unlink();reject(cb,'callback rejected: authorization session missing')
        state=begin();reject(redirect+'?code=private-test-code&state='+state,'token transport failed')
        (self.d/'spotify-token-response.json').write_text('{}')
        state=begin();reject(redirect+'?code=private-test-code&state='+state,'token response invalid')
        (self.d/'spotify-token-response.json').write_text('{"access_token":"synthetic-access-secret","refresh_token":"synthetic-refresh-secret","expires_in":3600}')
        state=begin();cb=redirect+'?code=private-test-code&state='+state+'&extra=value'
        self.assertEqual(self.post('spotify_callback',spotify_callback=cb),303)
        self.assertTrue(token.exists());self.assertIn('authorization completed',authlog.read_text())
        for secret in ('private-test-code',state,'synthetic-access-secret','synthetic-refresh-secret'):
            self.assertNotIn(secret,authlog.read_text())
        self.assertEqual(self.post('spotify_disconnect'),303);self.assertFalse(token.exists())
        self.assertIn('token removed',authlog.read_text())

    def test_spotify_pkce_connect_and_secret_handling(self):
        redirect='http://127.0.0.1:8888/callback'
        self.assertEqual(self.post('save',spotify_client='test-client-id',spotify_redirect=redirect),303)
        code,page=self.http('GET','/',auth=True);self.assertEqual(code,200)
        self.assertIn(b'Spotify Connect',page)
        self.assertIn('Nie przesyła Spotify bezpośrednio do PD10'.encode(),page)
        self.assertIn('Google Cast i Spotify Connect to osobne systemy'.encode(),page)
        self.assertEqual(self.post('spotify_auth'),303)
        page=self.http('GET','/?saved=1',auth=True)[1]
        link=html.unescape(re.search(rb'<a rel=noreferrer href="([^"]+)">Spotify authorization',page)[1].decode())
        self.assertEqual(urllib.parse.urlsplit(link).netloc,'accounts.spotify.com')
        query=urllib.parse.parse_qs(urllib.parse.urlsplit(link).query)
        self.assertEqual(query['client_id'],['test-client-id'])
        self.assertEqual(query['redirect_uri'],[redirect])
        self.assertEqual(query['code_challenge_method'],['S256'])
        self.assertEqual(len(query['code_challenge'][0]),43)
        self.assertEqual(query['response_type'],['code'])
        self.assertIn('user-library-read',query['scope'][0])
        self.assertIn('playlist-read-private',query['scope'][0])
        self.assertIn('user-read-playback-state',query['scope'][0])
        self.assertIn('user-modify-playback-state',query['scope'][0])
        self.assertNotIn('client_secret',link)
        wrong=f'{redirect}?code=mock-code&state=wrong-state'
        self.assertEqual(self.post('spotify_callback',spotify_success=False,spotify_callback=wrong),303)
        self.assertIn('callback rejected',(self.d/'spotify-status.txt').read_text())
        self.assertFalse((self.d/'spotify-token').exists())

        self.assertEqual(self.post('spotify_auth'),303)
        page=self.http('GET','/?saved=1',auth=True)[1]
        link=html.unescape(re.search(rb'<a rel=noreferrer href="([^"]+)">Spotify authorization',page)[1].decode())
        state=urllib.parse.parse_qs(urllib.parse.urlsplit(link).query)['state'][0]
        (self.d/'spotify-token-response.json').write_text(
            '{"access_token":"synthetic-access-secret","refresh_token":"synthetic-refresh-secret","expires_in":3600,"token_type":"Bearer"}')
        callback=f'{redirect}?code=synthetic-code&state={state}'
        self.assertEqual(self.post('spotify_callback',spotify_callback=callback),303)
        token=self.d/'spotify-token'
        self.assertTrue(token.is_file())
        self.assertEqual(token.stat().st_mode & 0o777,0o600)
        self.assertIn(b'synthetic-access-secret',token.read_bytes())
        self.assertIn(b'synthetic-refresh-secret',token.read_bytes())
        self.assertEqual(self.post('spotify_callback',spotify_success=False,spotify_callback=callback),303)
        self.assertIn('callback rejected',(self.d/'spotify-status.txt').read_text())

        token.chmod(0o644)
        self.assertEqual(self.post('spotify_devices',spotify_success=False),303)
        self.assertNotIn('GET /v1/me/player/devices',
                         (self.d/'spotify-mock-requests.txt').read_text())
        self.assertIn('authorization required',(self.d/'spotify-status.txt').read_text())
        token.chmod(0o600)
        self.assertEqual(self.post('spotify_devices'),303)
        self.assertIn('Mock speaker',(self.d/'spotify-devices.txt').read_text())
        self.assertIn('device-1',(self.d/'spotify-devices.txt').read_text())
        self.assertNotIn('Mock speaker',(self.d/'cast-devices.txt').read_text()
                         if (self.d/'cast-devices.txt').exists() else '')
        self.assertEqual(self.post('spotify_playlists'),303)
        self.assertIn('Mock playlist',(self.d/'spotify-playlists.txt').read_text())
        self.assertEqual(self.post('spotify_saved'),303)
        self.assertIn('Mock track',(self.d/'spotify-saved.txt').read_text())
        self.assertEqual(self.post('spotify_search',spotify_query='pd10 test'),303)
        self.assertIn('Mock track',(self.d/'spotify-search.txt').read_text())
        self.assertIn('Mock playlist',(self.d/'spotify-search.txt').read_text())
        (self.d/'spotify-api-response.json').write_text(
            '{"items":[{"name":"<script>alert(1)</script>&","uri":"spotify:playlist:safe"}]}')
        self.assertEqual(self.post('spotify_playlists'),303)
        rendered=(self.d/'spotify-playlists.txt').read_text()
        self.assertIn('<script>alert(1)</script>&',rendered)
        page=self.http('GET','/',auth=True)[1]
        self.assertIn(b'&lt;script&gt;alert(1)&lt;/script&gt;&amp;',page)
        self.assertNotIn(b'<script>alert(1)</script>',page)
        (self.d/'spotify-api-response.json').unlink()
        self.assertEqual(self.post('spotify_state'),303)
        playback=(self.d/'spotify-playback.txt').read_text()
        self.assertIn('Source: Spotify Connect',playback)
        self.assertIn('Mock artist',playback)
        self.assertIn('37%',playback)

        self.assertEqual(self.post('spotify_select',spotify_device='device-1'),303)
        self.assertEqual(self.post('spotify_transfer'),303)
        self.assertEqual(self.post('spotify_play',spotify_uri='spotify:playlist:item-1'),303)
        self.assertEqual(self.post('spotify_play',spotify_uri='spotify:track:track-1'),303)
        self.assertEqual(self.post('spotify_pause'),303)
        self.assertEqual(self.post('spotify_next'),303)
        self.assertEqual(self.post('spotify_previous'),303)
        requests=(self.d/'spotify-mock-requests.txt').read_text()
        for expected in ('PUT /v1/me/player\n','PUT /v1/me/player/play\n',
                         'PUT /v1/me/player/pause\n','POST /v1/me/player/next\n',
                         'POST /v1/me/player/previous\n'):
            self.assertIn(expected,requests)
        self.assertNotIn('synthetic-access-secret',requests)
        self.assertNotIn('synthetic-refresh-secret',requests)

        (self.d/'spotify-api-status').write_text('429\n')
        previous=requests.count('GET /v1/me/player/devices\n')
        self.assertEqual(self.post('spotify_devices',spotify_success=False),303)
        requests=(self.d/'spotify-mock-requests.txt').read_text()
        self.assertEqual(requests.count('GET /v1/me/player/devices\n'),previous+1)
        self.assertIn('rate limit',(self.d/'spotify-status.txt').read_text())
        (self.d/'spotify-api-status').unlink()

        (self.d/'spotify-api-status').write_text('403\n')
        self.assertEqual(self.post('spotify_pause',spotify_success=False),303)
        self.assertIn('command failed',(self.d/'spotify-status.txt').read_text())
        self.assertNotIn('acknowledged',(self.d/'spotify-status.txt').read_text())
        (self.d/'spotify-api-status').unlink()

        saved=re.sub(r'(?m)^expires=\d+$','expires=1',token.read_text())
        token.write_text(saved);token.chmod(0o600)
        self.assertEqual(self.post('spotify_devices'),303)
        requests=(self.d/'spotify-mock-requests.txt').read_text()
        self.assertIn('POST /api/token\n',requests)
        config=self.http('GET','/config',auth=True)[1]
        for secret in (b'synthetic-access-secret',b'synthetic-refresh-secret',
                       b'synthetic-code',b'code_verifier'):
            self.assertNotIn(secret,config)
            self.assertNotIn(secret,(self.d/'spotify-status.txt').read_bytes())
            self.assertNotIn(secret,requests.encode())
        for path in self.d.iterdir():
            if path.name not in ('spotify-token','spotify-token-response.json'):
                data=path.read_bytes() if path.is_file() else b''
                for secret in (b'synthetic-access-secret',b'synthetic-refresh-secret',
                               b'synthetic-code',b'code_verifier'):
                    self.assertNotIn(secret,data,path.name)
        self.assertEqual(self.post('spotify_disconnect'),303)
        self.assertFalse(token.exists())

    def test_spotify_mock_journal_io_failure(self):
        # The real mock request path must report journal failures instead of
        # claiming a successful response, and it must never follow a symlink.
        self.assertEqual(self.post('save',spotify_client='lab-client',spotify_redirect='http://127.0.0.1:8888/callback'),303)
        token=self.d/'spotify-token'
        token.write_text('access=mock-access\nrefresh=mock-refresh\nclient=lab-client\nexpires='+str(int(time.time())+3600)+'\n')
        token.chmod(0o600)
        protected=self.d/'protected-journal-target'
        protected.write_text('preserve\n')
        journal=self.d/'spotify-mock-requests.txt'
        journal.symlink_to(protected)
        self.assertEqual(self.post('spotify_devices',spotify_success=False),303)
        self.assertIn('Spotify request failed',(self.d/'spotify-status.txt').read_text())
        self.assertEqual(protected.read_text(),'preserve\n')
        self.assertFalse((self.d/'spotify-devices.txt').exists())
        self.assertFalse((self.d/'spotify-mock-last.txt').exists())
        journal.unlink()
        journal.mkdir()
        self.assertEqual(self.post('spotify_devices',spotify_success=False),303)
        self.assertIn('Spotify request failed',(self.d/'spotify-status.txt').read_text())
        self.assertFalse((self.d/'spotify-devices.txt').exists())
        journal.rmdir()
        self.assertEqual(self.post('spotify_devices'),303)
        self.assertIn('Mock speaker',(self.d/'spotify-devices.txt').read_text())
        self.assertEqual(journal.read_text(),'GET /v1/me/player/devices\n')
        self.assertEqual((self.d/'spotify-mock-last.txt').read_text(),journal.read_text())

    def test_spotify_default_redirect_registration(self):
        default='http://127.0.0.1:8888/callback'
        self.assertIn(b'spotify_redirect='+default.encode(),self.http('GET','/config',auth=True)[1])
        self.assertEqual(self.post('save',spotify_client='lab-client',spotify_redirect=''),303)
        for redirect in (default,'http://127.0.0.1:8765/spotify/callback'):
            self.assertEqual(self.post('save',spotify_redirect=redirect),303)
            self.assertEqual(self.post('spotify_auth'),303)
            page=self.http('GET','/',auth=True)[1]
            self.assertIn(b'<pre id=spotify-redirect-uri>'+redirect.encode()+b'</pre>',page)
            self.assertIn(b'no Matching Configuration',page)
            link=html.unescape(re.search(rb'<a rel=noreferrer href="([^"]+)">Spotify authorization',page)[1].decode())
            args=urllib.parse.parse_qs(urllib.parse.urlsplit(link).query)
            self.assertEqual(args['redirect_uri'],[redirect])
            self.assertEqual(args['code_challenge_method'],['S256'])
        self.assertEqual(self.post('save',spotify_redirect=default+'x'*192),422)
    def test_offline_mp3_alarm_source(self):
        tone=self.d/'pd10-media-mock'
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s:%s\\n" "$1" "$2"\nexec sleep 30\n')
        tone.chmod(0o755)
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=50: time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None: os.environ.pop('TZ',None)
        else: os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('MANUAL / trusted\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=3,track=1,volume=70),303)
        wait_for(lambda:(self.d/'alarm-audio.txt').read_text()=='alarm-mp3:70\n',timeout=5)
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
        self.assertFalse((self.d/'alarm-pcm-priority').exists())
        self.assertIn(b'source=3',self.http('GET','/config',auth=True)[1])
    def test_offline_mp3_missing_cache_falls_back_to_tone(self):
        tone=self.d/'pd10-media-mock'
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$1"\nexit 4\n')
        tone.chmod(0o755)
        (self.d/'music.mp3').unlink()
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=50:time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('MANUAL / trusted\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=3,track=1),303)
        wait_for(lambda:(self.d/'alarm-audio.txt').read_text()=='alarm-tone\n',timeout=5)
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        self._music_request('spotify_pause\n')
        wait_for(lambda:self._music_taken() and 'Alarm has priority' in (self.d/'music-status.txt').read_text())
        self.assertFalse((self.d/'spotify-mock-requests.txt').exists())
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
        self.assertFalse((self.d/'alarm-pcm-priority').exists())
    def test_spotify_validation_and_csrf(self):
        self.assertEqual(self.post('save',spotify_client='id with space'),422)
        self.assertEqual(self.post('save',spotify_redirect='https://127.0.0.1/callback'),422)
        self.assertEqual(self.post('save',spotify_redirect='http://127.0.0.1:80/callback'),422)
        self.assertEqual(self.post('save',spotify_uri='spotify:track:bad"uri'),422)
        self.assertEqual(self.post('spotify_auth',csrf='bad'),403)
        self.assertFalse((self.d/'spotify-token').exists())

    def test_benchmark_queues_and_rejects_regular_file(self):
        self.assertEqual(self.post('bench'),303)
        self.assertTrue((self.d/'sd-benchmark-request').exists())
        self.assertTrue((self.d/'emmc-benchmark-request').exists())
        result=subprocess.run([str(self.bin),'--bench',str(self.d/'music.mp3'),'SD'],capture_output=True,timeout=5)
        self.assertNotEqual(result.returncode,0)
        self.assertEqual((self.d/'music.mp3').read_bytes(),self.data)
    def test_spotify_worker_does_not_block_local_alarm(self):
        self.assertEqual(self.post('save',spotify_client='lab-client',spotify_redirect='http://127.0.0.1:8888/callback'),303)
        token=self.d/'spotify-token'
        token.write_text('access=mock-access\nrefresh=mock-refresh\nclient=lab-client\nexpires='+str(int(time.time())+3600)+'\n')
        token.chmod(0o600)
        (self.d/'spotify-mock-delay').write_text('10\n')
        tone=self.d/'pd10-media-mock'
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$1"\nexit 4\n')
        tone.chmod(0o755)
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=50:
            time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        started=time.monotonic()
        self.assertEqual(self.post('spotify_devices',wait_spotify=False),303)
        self.assertLess(time.monotonic()-started,3)
        self.assertEqual((self.d/'spotify-worker.txt').read_text(),'RUNNING\n')
        self.assertEqual(self.post('spotify_disconnect',wait_spotify=False),422)
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
        (self.d/'rtc.txt').write_text('MANUAL / trusted\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=2),303)
        wait_for(lambda:'RINGING' in (self.d/'alarm-status.txt').read_text(),timeout=4)
        wait_for(lambda:(self.d/'alarm-audio.txt').read_text()=='alarm-tone\n',timeout=4)
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        self.assertEqual((self.d/'spotify-worker.txt').read_text(),'RUNNING\n')
        (self.d/'alarm-snooze').touch()
        wait_for(lambda:'SNOOZED' in (self.d/'alarm-status.txt').read_text())
        self.assertFalse((self.d/'alarm-pcm-priority').exists())
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
        self.assertFalse((self.d/'alarm-pcm-priority').exists())
        wait_for(lambda:(self.d/'spotify-worker.txt').read_text()=='DONE\n',timeout=12)
        self.assertIn('Mock speaker',(self.d/'spotify-devices.txt').read_text())
    def test_alarm_visual_and_dismiss(self):
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=55:
            time.sleep(61-now.tm_sec);now=time.localtime()
        tone=self.d/'pd10-media-mock'
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s:%s\\n" "$1" "$2"\nexit 4\n')
        tone.chmod(0o755)
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('NTP OK\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,volume=70),303)
        wait_for(lambda:'RINGING' in (self.d/'alarm-status.txt').read_text())
        try:
            wait_for(lambda:'Built-in alarm unavailable' in (self.d/'alarm-audio-status.txt').read_text(),timeout=15)
        except AssertionError as error:
            state=(self.d/'alarm-audio-status.txt').read_text(errors='replace')
            log=(self.d/'alarm-audio.txt').read_text(errors='replace')
            raise AssertionError(f'{error}; alarm audio status={state!r}; log={log!r}') from error
        alarm_audio=(self.d/'alarm-audio-status.txt').read_text()
        self.assertIn('Built-in alarm unavailable',alarm_audio,
                      f'{alarm_audio!r}; files={[(p.name,p.read_text(errors="replace")[:200] if p.is_file() else "") for p in self.d.iterdir()]}')
        self.assertEqual((self.d/'alarm-audio.txt').read_text(),'alarm-tone:70\n')
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
        (self.d/'audio-test-request').touch()
        wait_for(lambda:'Sound test unavailable' in (self.d/'audio-test-status.txt').read_text())
        self.assertIn('test-tone',(self.d/'audio-test.txt').read_text())
        self.assertEqual(self.http('GET','/',auth=True)[0],200)

    def test_cast_tls_load_range_and_failure(self):
        errors=[];seen=[];urls=[];ready=threading.Event()
        def receiver():
            try:
                ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.maximum_version=ssl.TLSVersion.TLSv1_2
                ctx.load_cert_chain(self.root/'test-cert.pem',self.root/'test-key.pem')
                with socket.socket() as ss:
                    ss.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);ss.bind(('127.0.0.1',8009));ss.listen();ss.settimeout(30);ready.set()
                    for fail in (False,True):
                        sock,_=ss.accept();sock.settimeout(5)
                        with ctx.wrap_socket(sock,server_side=True) as s:
                            while True:
                                d,j=recv(s);kind=j['type'];seen.append(kind);ns=d[4];rid=j.get('requestId')
                                if kind=='CONNECT':continue
                                if kind=='GET_STATUS':send(s,ns,{'type':'RECEIVER_STATUS','requestId':rid,'status':{'applications':[]}})
                                elif kind=='LAUNCH':send(s,ns,{'type':'RECEIVER_STATUS','requestId':rid,'status':{'applications':[{'appId':'CC1AD845','transportId':'transport-1'}]}})
                                elif kind=='SET_VOLUME':send(s,ns,{'type':'RECEIVER_STATUS','requestId':rid,'status':{}})
                                elif kind=='LOAD':
                                    url=urllib.parse.urlsplit(j['media']['contentId']);urls.append(url.path);assert url.hostname=='127.0.0.1';assert j['media']['contentType']=='audio/mpeg'
                                    assert self.http('GET',url.path)==(200,self.data)
                                    send(s,ns,{'type':'LOAD_FAILED' if fail else 'MEDIA_STATUS','requestId':rid,'status':[{'mediaSessionId':1,'playerState':'PLAYING'}]});break
                                else:raise AssertionError(kind)
            except Exception as e:errors.append(repr(e));ready.set()
        t=threading.Thread(target=receiver,daemon=True);t.start();self.assertTrue(ready.wait(5));self.assertEqual(errors,[])
        def expect_cast(*expected):
            deadline=time.monotonic()+15
            status=self.d/'cast-status.txt'
            last='missing'
            while time.monotonic()<deadline:
                self.assertFalse(errors, f'receiver={errors}, messages={seen}')
                if status.exists():
                    last=status.read_text().strip()
                    if last in expected:return
                    if last!='CAST connecting':break
                time.sleep(.05)
            self.fail(f'expected {expected}, got {last}, messages={seen}, receiver={errors}')
        def check_http(path):
            # Keep auxiliary requests outside the Cast client's 5s receive window.
            self.assertEqual(self.http('GET',path,headers={'Range':'bytes=10-20'}),(206,self.data[10:21]))
            self.assertEqual(self.http('GET',path,headers={'Range':'bytes=99999-'})[0],416)
            self.assertEqual(self.http('OPTIONS',path)[0],204)
        self.assertEqual(self.post('mp3',cast='127.0.0.1'),303)
        expect_cast('CAST command acknowledged')
        check_http(urls[0])
        self.assertEqual(self.post('mp3'),303)
        expect_cast('CAST command failed','CAST failed or timed out')
        check_http(urls[1])
        t.join(5);self.assertFalse(t.is_alive());self.assertEqual(errors,[])
        self.assertEqual(seen.count('LOAD'),2);self.assertNotEqual(urls[0],urls[1]);self.assertEqual(self.http('GET',urls[0])[0],401)

    def test_smb_web_and_tablet_ipc(self):
        import importlib.util
        spec=importlib.util.spec_from_file_location('pd10_smb_test',str(P/'test-smb-upload.py'))
        mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
        code,cfg_body=self.http('GET','/config',auth=True);self.assertEqual(code,200)
        self.assertIn(b'smb_enabled=1',cfg_body)
        self.assertIn(b'smb_share=\\\\pliki\\Dane\\PD10\\Logs',cfg_body)
        self.assertEqual(self.post('save',smb_share='\\\\pliki\\Dane\\..\\bad'),422)
        (self.d/'boot-id.txt').write_text('cafe1234\n')
        (self.d/'kernel-boot.log').write_text('[1.0] kernel ready\n')
        (self.d/'power.txt').write_text('VBAT=4100\n')
        secret_pw='WebSmbSecret!42'
        with mod.MockSMB2Server('Dane',expected_user='tablet',expected_pass=secret_pw) as srv:
            unc=f'\\\\127.0.0.1:{srv.port}\\Dane\\PD10\\Logs'
            self.assertEqual(self.post('save',smb_enabled=1,smb_share=unc,smb_user='tablet',smb_pass=secret_pw),303)
            sec_file=self.d/'smb-secret'
            self.assertTrue(sec_file.exists())
            self.assertEqual(sec_file.stat().st_mode&0o7777,0o600)
            code,page=self.http('GET','/',auth=True);self.assertEqual(code,200)
            self.assertNotIn(secret_pw.encode(),page)
            self.assertNotIn(secret_pw.encode(),(self.d/'settings').read_bytes())
            code,cfg_body=self.http('GET','/config',auth=True);self.assertEqual(code,200)
            self.assertNotIn(secret_pw.encode(),cfg_body)
            wait_for(lambda:'SMB LOGS OK:' in (self.d/'smb-log-status.txt').read_text(),timeout=12)
            self.assertIn('PD10\\Logs\\boot-cafe1234\\kernel-boot.log',srv.files)
            self.assertIn('PD10\\Logs\\boot-cafe1234\\power.txt',srv.files)
            # Tablet IPC: read PD10SMB 2 multi-line smb-settings.txt, send SAVE (clear pass) and UPLOAD
            lines=(self.d/'smb-settings.txt').read_text().splitlines()
            self.assertEqual(len(lines),3)
            parts=lines[0].split(' ');self.assertEqual(parts[:2],['PD10SMB','2'])
            gen=parts[2];self.assertEqual(parts[4],'1')
            self.assertEqual(lines[1],unc);self.assertEqual(lines[2],'tablet')
            tmp=self.d/'.smb-act.tmp';act=self.d/'smb-settings-action'
            tmp.write_text(f'PD10SMB 2 tab_1 SAVE {gen} 1 2\n{unc}\n\n\n');tmp.chmod(0o600);tmp.rename(act)
            wait_for(lambda:(self.d/'smb-settings-response.txt').exists() and 'PD10SMB 2 tab_1 SAVED' in (self.d/'smb-settings-response.txt').read_text())
            self.assertFalse(sec_file.exists())
            lines2=(self.d/'smb-settings.txt').read_text().splitlines()
            self.assertEqual(len(lines2),3);self.assertEqual(lines2[2],'')
            tmp.write_text('PD10SMB 2 tab_2 UPLOAD\n');tmp.chmod(0o600);tmp.rename(act)
            wait_for(lambda:'PD10SMB 2 tab_2 QUEUED' in (self.d/'smb-settings-response.txt').read_text())
        # Verify smb_clear_pass web action is idempotent
        self.assertEqual(self.post('smb_clear_pass'),303)

if __name__=='__main__':unittest.main(verbosity=2)
