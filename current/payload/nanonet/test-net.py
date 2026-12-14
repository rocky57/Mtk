#!/usr/bin/env python3
"""Exercise actual native HTTP service and Cast V2 TLS against a synthetic receiver.
The TLS key/certificate are generated temporarily for the synthetic receiver.
"""
import base64, http.client, json, os, re, shlex, socket, ssl, struct, subprocess, tempfile, threading, time, unittest, urllib.parse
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
        subprocess.run(cc+['-std=gnu11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-DNANO_HOST_TEST',str(P/'nano-net.c'),'-o',str(cls.bin)]+tls,check=True,timeout=60)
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
    def post(self,action,csrf=None,**fields):
        b=urllib.parse.urlencode(dict(action=action,csrf=self.csrf if csrf is None else csrf,**fields))
        return self.http('POST','/action',b,True,{'Content-Type':'application/x-www-form-urlencoded'})[0]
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

    def test_benchmark_queues_and_rejects_regular_file(self):
        self.assertEqual(self.post('bench'),303)
        self.assertTrue((self.d/'sd-benchmark-request').exists())
        self.assertTrue((self.d/'emmc-benchmark-request').exists())
        result=subprocess.run([str(self.bin),'--bench',str(self.d/'music.mp3'),'SD'],capture_output=True,timeout=5)
        self.assertNotEqual(result.returncode,0)
        self.assertEqual((self.d/'music.mp3').read_bytes(),self.data)
    def test_alarm_visual_and_dismiss(self):
        old=os.environ.get('TZ');os.environ['TZ']='CET-1CEST,M3.5.0,M10.5.0/3';time.tzset()
        now=time.localtime()
        if now.tm_sec>=55:
            time.sleep(61-now.tm_sec);now=time.localtime()
        if old is None:os.environ.pop('TZ',None)
        else:os.environ['TZ']=old
        time.tzset()
        (self.d/'rtc.txt').write_text('NTP OK\n')
        self.assertEqual(self.post('save',alarm=1,hour=now.tm_hour,minute=now.tm_min,days=127),303)
        wait_for(lambda:'RINGING' in (self.d/'alarm-status.txt').read_text())
        (self.d/'alarm-dismiss').touch()
        wait_for(lambda:'STOPPED' in (self.d/'alarm-status.txt').read_text())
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
