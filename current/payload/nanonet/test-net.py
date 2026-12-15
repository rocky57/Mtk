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
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=2),303)
        wait_for(lambda:'media:alarm-tone' in self._audio_calls())
        wait_for(lambda:'Amplifier test stopped: alarm has priority' in (self.d/'audio-test-status.txt').read_text())
        wait_for(lambda:'Built-in alarm unavailable' in (self.d/'alarm-audio-status.txt').read_text())
        self.assertTrue((self.d/'alarm-pcm-priority').is_file())
        (self.d/'audio-hardware-test-request').touch()
        wait_for(lambda:'Audio test rejected: alarm has priority' in (self.d/'audio-test-status.txt').read_text())
        self.assertEqual(self._audio_calls().count('hardware:tone'),1)
        self.assertNotIn('media:test-tone',self._audio_calls())
        self.assertEqual(self.http('GET','/',auth=True)[0],200)
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
    def _spotify_fixture(self):
        self.assertEqual(self.post('save',spotify_client='lab-client',spotify_device='device-1',spotify_uri='spotify:playlist:item-1'),303)
        token=self.d/'spotify-token'
        token.write_text('access=mock-access\nrefresh=mock-refresh\nclient=lab-client\nexpires='+str(int(time.time())+3600)+'\n')
        token.chmod(0o600)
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
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$1"\nexit 4\n')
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
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$1"\nexec sleep 30\n')
        tone.chmod(0o755)
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=50: time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None: os.environ.pop('TZ',None)
        else: os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('MANUAL / trusted\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127,source=3,track=1),303)
        wait_for(lambda:(self.d/'alarm-audio.txt').read_text()=='alarm-mp3\n',timeout=5)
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
        tone.write_text('#!'+shutil.which('sh')+'\nprintf "%s\\n" "$1"\nexit 4\n')
        tone.chmod(0o755)
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('NTP OK\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127),303)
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
        self.assertEqual((self.d/'alarm-audio.txt').read_text(),'alarm-tone\n')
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
                    ss.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1);ss.bind(('127.0.0.1',8009));ss.listen();ss.settimeout(12);ready.set()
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
                                    assert self.http('GET',url.path,headers={'Range':'bytes=10-20'})==(206,self.data[10:21])
                                    assert self.http('GET',url.path,headers={'Range':'bytes=99999-'})[0]==416
                                    assert self.http('OPTIONS',url.path)[0]==204
                                    send(s,ns,{'type':'LOAD_FAILED' if fail else 'MEDIA_STATUS','requestId':rid,'status':[{'mediaSessionId':1,'playerState':'PLAYING'}]});break
                                else:raise AssertionError(kind)
            except Exception as e:errors.append(repr(e));ready.set()
        t=threading.Thread(target=receiver,daemon=True);t.start();self.assertTrue(ready.wait(5));self.assertEqual(errors,[])
        self.assertEqual(self.post('mp3',cast='127.0.0.1'),303)
        wait_for(lambda:'acknowledged' in (self.d/'cast-status.txt').read_text())
        self.assertEqual(self.post('mp3'),303)
        wait_for(lambda:'failed' in (self.d/'cast-status.txt').read_text())
        t.join(5);self.assertFalse(t.is_alive());self.assertEqual(errors,[])
        self.assertEqual(seen.count('LOAD'),2);self.assertNotEqual(urls[0],urls[1]);self.assertEqual(self.http('GET',urls[0])[0],401)

if __name__=='__main__':unittest.main(verbosity=2)
