import os, pathlib, shutil, signal, subprocess, sys, tempfile, time, unittest

P=pathlib.Path(__file__).resolve().parent
SH=shutil.which('sh')
SLEEP=shutil.which('sleep')
if SH is None or SLEEP is None:
    raise SystemExit('Network runtime tests require sh and sleep on PATH')
# Termux has its own executable prefix. Helper scripts must use the actual
# host interpreters, not assume /bin or rely on termux-exec shebang rewriting.
SHELL_HEADER='#!'+os.path.abspath(SH)+'\n'
PYTHON_HEADER='#!'+os.path.abspath(sys.executable)+'\n'
class Runtime(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=pathlib.Path(self.tmp.name)
        self.bb=self.root/'busybox';self.log=self.root/'calls'
        self.bb.write_text(SHELL_HEADER+'''
case "$1" in ip|ifconfig) printf '%s\\n' "$*" >> "$PD10_CALLS"; exit 0;; esac
exec "$@"
''');self.bb.chmod(0o755)
        self.run=self.root/'run';self.run.mkdir()
        self.resolv=self.root/'etc/resolv.conf'
        self.sys=self.root/'sys/class/net';self.sys.mkdir(parents=True)
        self.backends=self.root/'wpa-backends';self.backends.write_text('nl80211,wext\n')
        self.env=os.environ|{'PD10_BB':str(self.bb),'PD10_CALLS':str(self.log),'PD10_RUN':str(self.run),'PD10_RESOLV':str(self.resolv),'PD10_SYS':str(self.root/'sys'),'PD10_BACKENDS':str(self.backends),'PD10_TEST_SLEEP':os.path.abspath(SLEEP),'interface':'wlan0'}
    def tearDown(self): self.tmp.cleanup()
    def dhcp(self,event,**kwargs): return subprocess.run([SH,str(P/'dhcp-event.sh'),event],env=self.env|kwargs,capture_output=True,text=True)
    def install_service(self,wpa,states=''):
        (self.sys/'wlan0/phy80211').mkdir(parents=True)
        self.ctrl=self.root/'ctrl'
        self.wpa=self.root/'wpa';self.wpa.write_text(SHELL_HEADER+wpa);self.wpa.chmod(0o755)
        self.states=self.root/'states';self.states.write_text(states)
        self.cli=self.root/'cli';self.cli.write_text(PYTHON_HEADER+'''
import os,pathlib
p=pathlib.Path(os.environ['PD10_TEST_STATES'])
lines=p.read_text().splitlines()
if lines:
 print(lines[0])
 p.write_text('\\n'.join(lines[1:] if len(lines)>1 else lines)+'\\n')
''');self.cli.chmod(0o755)
        hook=self.root/'hook';hook.write_text(SHELL_HEADER+'''
printf 'hook %s\\n' "$1" >> "$PD10_CALLS"
''');hook.chmod(0o755)
        self.bb.write_text(SHELL_HEADER+'''
case "$1" in
 --list) printf '%s\\n' ip ifconfig udhcpc timeout awk mkfifo tail; exit 0;;
 ip|ifconfig) printf '%s\\n' "$*" >> "$PD10_CALLS"; exit 0;;
 udhcpc) printf '%s\\n' "$*" >> "$PD10_CALLS"; exec "$PD10_TEST_SLEEP" 30;;
 sleep) exec "$PD10_TEST_SLEEP" 0.02;;
esac
exec "$@"
''')
        self.env|={'PD10_WPA':str(self.wpa),'PD10_CLI':str(self.cli),'PD10_DHCP':str(hook),'PD10_CTRL':str(self.ctrl),'PD10_TEST_STATES':str(self.states)}
    def service(self): return subprocess.Popen([SH,str(P/'wifi-service.sh')],env=self.env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,start_new_session=True)
    def await_text(self,proc,name,text):
        end=time.monotonic()+5
        while time.monotonic()<end:
            path=self.run/name
            if path.exists() and text in path.read_text(): return
            if proc.poll() is not None: self.fail('worker exited early: '+repr(proc.communicate()))
            time.sleep(.01)
        self.fail('missing worker output in '+name+': '+text)
    def await_event(self,proc,event): self.await_text(proc,'wlan-events.txt',event)
    def stop_service(self,proc):
        if proc.poll() is None: proc.terminate()
        try: return proc.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid,signal.SIGKILL);proc.communicate();raise
    def test_wireless_discovery(self):
        (self.sys/'eth0').mkdir();(self.sys/'lo').mkdir()
        # Dash does not reliably pass arguments to dot; use explicit shell $1.
        cmd=[SH,'-c','f=$1; set -- --library; . "$f"; find_wlan','test',str(P/'wifi-service.sh')]
        self.assertNotEqual(subprocess.run(cmd,env=self.env,capture_output=True).returncode,0)
        (self.sys/'wlan0/wireless').mkdir(parents=True)
        self.assertEqual(subprocess.check_output(cmd,env=self.env,text=True).strip(),'wlan0')
    def test_backend(self):
        (self.sys/'wlan0/phy80211').mkdir(parents=True)
        cmd=[SH,'-c','f=$1; set -- --library; . "$f"; backend wlan0','test',str(P/'wifi-service.sh')]
        self.assertEqual(subprocess.check_output(cmd,env=self.env,text=True).strip(),'nl80211')
        self.backends.write_text('wext\n')
        self.assertNotEqual(subprocess.run(cmd,env=self.env,capture_output=True).returncode,0)
        (self.sys/'wlan0/phy80211').rmdir()
        (self.sys/'wlan0/wireless').mkdir()
        self.assertEqual(subprocess.check_output(cmd,env=self.env,text=True).strip(),'wext')
    def test_lease_renew_and_disconnect(self):
        a=self.dhcp('bound',ip='192.168.1.23',subnet='255.255.255.0',router='192.168.1.1',dns='1.1.1.1 8.8.8.8 bad');self.assertEqual(a.returncode,0,a.stderr)
        self.assertEqual(self.resolv.read_text(),'nameserver 1.1.1.1\nnameserver 8.8.8.8\n')
        self.assertIn('ifconfig wlan0 192.168.1.23 netmask 255.255.255.0 up',self.log.read_text())
        self.assertEqual(self.dhcp('renew',ip='192.168.1.24',subnet='255.255.255.0',router='192.168.1.1',dns='9.9.9.9').returncode,0)
        self.assertEqual(self.resolv.read_text(),'nameserver 9.9.9.9\n')
        self.assertEqual(self.dhcp('deconfig').returncode,0)
        self.assertEqual(self.resolv.read_text(),'');self.assertFalse((self.run/'lease.wlan0').exists())
    def test_bad_lease(self):
        self.assertNotEqual(self.dhcp('bound',ip='256.1.1.1',subnet='255.255.255.0').returncode,0)
        self.assertFalse(self.log.exists())
    def test_bad_iface(self):
        self.assertNotEqual(self.dhcp('bound',interface='wlan0;bad',ip='1.1.1.1',subnet='255.255.255.0').returncode,0)
        self.assertFalse(self.log.exists())
    def test_dns_not_owned(self):
        self.assertEqual(self.dhcp('bound',ip='192.168.1.23',subnet='255.255.255.0',dns='1.1.1.1').returncode,0)
        self.resolv.write_text('nameserver 9.9.9.9\n')
        self.assertEqual(self.dhcp('deconfig').returncode,0)
        self.assertEqual(self.resolv.read_text(),'nameserver 9.9.9.9\n')
    def test_supplicant_failures_preserve_exit_and_sanitized_output(self):
        self.install_service('''printf '%s\\n' 'Successfully initialized wpa_supplicant'
printf '%s\\n' 'nl80211: Driver does not support authentication/association or connect commands' >&2
printf '%s\\n' 'ssid="private-network" psk="private-passphrase"' 'private-unclassified-value' >&2
printf '%s\\n' 'nl80211: kernel reports: "private-quoted-value" 12:34:56:78:9a:bc' >&2
exit 19
''')
        proc=self.service()
        try: out,err=proc.communicate(timeout=5)
        finally:
            if proc.poll() is None: self.stop_service(proc)
        self.assertEqual(proc.returncode,1,(out,err))
        journal=(self.run/'wlan-events.txt').read_text()
        self.assertEqual(journal.count('event=start '),5,journal)
        self.assertEqual(journal.count('event=exited exit=19 control_ready=0'),5,journal)
        for delay in (5,10,20,40): self.assertIn('event=retry delay='+str(delay)+' ',journal)
        self.assertIn('event=retry-limit failures=5',journal)
        first=(self.run/'wlan-first-failure.txt').read_text()
        self.assertIn('attempt=1 ',first)
        self.assertIn('Driver does not support authentication/association or connect commands',first)
        self.assertIn('exit=19',first)
        self.assertIn('attempt=5 ',(self.run/'wlan-supplicant.txt').read_text())
        self.assertIn('attempt=4 ',(self.run/'wlan-supplicant.previous.txt').read_text())
        all_output=out+err+''.join(p.read_text() for p in self.run.glob('*.txt'))
        for secret in ('private-network','private-passphrase','private-unclassified-value','private-quoted-value','12:34:56:78:9a:bc'):
            self.assertNotIn(secret,all_output)
        self.assertFalse(list(self.run.glob('*.pipe')))
        self.assertNotIn('udhcpc ',self.log.read_text())
    def test_control_timeout_does_not_remove_active_lease(self):
        self.install_service("printf 'Successfully initialized wpa_supplicant\\n'\nexec \"$PD10_TEST_SLEEP\" 30\n",
                             'wpa_state=COMPLETED\n\nwpa_state=COMPLETED\nwpa_state=DISCONNECTED\n')
        proc=self.service()
        try:
            self.await_event(proc,'event=disconnected value=DISCONNECTED')
            journal=(self.run/'wlan-events.txt').read_text()
            self.assertEqual(journal.count('event=dhcp-start '),1,journal)
            self.assertEqual(self.log.read_text().count('udhcpc '),1)
            self.assertEqual(self.log.read_text().count('hook deconfig'),1)
        finally: self.stop_service(proc)
        self.assertFalse(list(self.run.glob('*.pipe')))
        self.assertIn('service stopped by request',(self.run/'wlan-status.txt').read_text())
    def test_ready_supplicant_without_network_does_not_start_dhcp(self):
        self.install_service("printf 'Successfully initialized wpa_supplicant\\n'\nexec \"$PD10_TEST_SLEEP\" 30\n",'wpa_state=INACTIVE\n')
        proc=self.service()
        try:
            self.await_event(proc,'event=state value=INACTIVE')
            # Journal and status are separate atomic publications. Readiness
            # in one file does not synchronize a reader of the other file.
            self.await_text(proc,'wlan-status.txt','service ready, state=INACTIVE')
            self.assertIsNone(proc.poll())
            self.assertIn('service ready, state=INACTIVE',(self.run/'wlan-status.txt').read_text())
            self.assertNotIn('udhcpc ',self.log.read_text())
        finally: self.stop_service(proc)
    def test_runtime_config_matches_supplicant_build(self):
        # Exercise the real config in the running worker, not a second copy
        # of its template. The upstream parser/writer runs in test-wpa-config.py.
        self.install_service('exec "$PD10_TEST_SLEEP" 30\n','wpa_state=INACTIVE\n')
        proc=self.service()
        try:
            self.await_event(proc,'event=control-ready')
            config=self.run/'wpa.conf'
            printed=subprocess.check_output([SH,str(P/'wifi-service.sh'),'--print-config'],
                                            env=self.env,text=True)
            self.assertEqual(config.read_text(),printed)
            self.assertEqual(printed,f'ctrl_interface={self.ctrl}\nap_scan=1\nupdate_config=0\n')
            self.assertEqual(config.stat().st_mode&0o777,0o600)
            self.assertNotIn('CONFIG_NO_CONFIG_WRITE=y',(P/'build-wifi.sh').read_text())
        finally: self.stop_service(proc)
    def test_persistent_supplicant_config_is_root_only_and_writable(self):
        self.install_service('exec "$PD10_TEST_SLEEP" 30\n','wpa_state=INACTIVE\n')
        self.wpa.write_text(SHELL_HEADER+'''
printf 'wpa %s\\n' "$*" >> "$PD10_CALLS"
exec "$PD10_TEST_SLEEP" 30
''');self.wpa.chmod(0o755)
        config=self.root/'persistent-wpa.conf'
        self.env|={'PD10_EMMC_STATE':'rw','PD10_WPA_CONFIG':str(config)}
        proc=self.service()
        try:
            self.await_event(proc,'event=control-ready')
            self.assertIn(f'-c {config}',self.log.read_text())
            self.assertEqual(config.read_text(),
                             f'ctrl_interface={self.ctrl}\nap_scan=1\nupdate_config=1\n')
            self.assertEqual(config.stat().st_mode&0o777,0o600)
        finally: self.stop_service(proc)
    def test_corrupt_persistent_profile_falls_back_without_overwrite(self):
        self.install_service('exec "$PD10_TEST_SLEEP" 30\n','wpa_state=INACTIVE\n')
        config=self.root/'persistent-wpa.conf'
        original='broken persistent configuration\n'
        config.write_text(original)
        self.env|={'PD10_EMMC_STATE':'rw','PD10_WPA_CONFIG':str(config)}
        proc=self.service()
        try:
            self.await_event(proc,'event=control-ready')
            self.assertEqual(config.read_text(),original)
            self.assertEqual((self.run/'wlan-profile-mode.txt').read_text(),'ram\n')
            self.assertIn('update_config=0\n',(self.run/'wpa.conf').read_text())
            self.assertIn('persistent-config-fallback',(self.run/'wlan-events.txt').read_text())
        finally: self.stop_service(proc)
    def test_invalid_network_block_retries_with_clean_ram_config(self):
        self.install_service('case "$*" in *persistent-wpa.conf*) exit 19;; esac\nexec "$PD10_TEST_SLEEP" 30\n')
        self.cli.write_text(PYTHON_HEADER+'''
import os,pathlib
mode=pathlib.Path(os.environ['PD10_RUN'])/'wlan-profile-mode.txt'
if mode.read_text().strip()=='ram': print('wpa_state=INACTIVE')
''')
        self.cli.chmod(0o755)
        config=self.root/'persistent-wpa.conf'
        original=f'ctrl_interface={self.ctrl}\nap_scan=1\nupdate_config=1\nnetwork={{INVALID}}\n'
        config.write_text(original)
        self.env|={'PD10_EMMC_STATE':'rw','PD10_WPA_CONFIG':str(config)}
        proc=self.service()
        try:
            self.await_event(proc,'event=persistent-config-fallback reason=supplicant-startup')
            self.await_event(proc,'event=control-ready')
            self.assertEqual(config.read_text(),original)
            self.assertEqual((self.run/'wlan-profile-mode.txt').read_text(),'ram\n')
        finally: self.stop_service(proc)
    def test_supplicant_alive_without_control_has_bounded_startup(self):
        self.install_service("printf 'nl80211: waiting for initialization\\n'\nexec \"$PD10_TEST_SLEEP\" 30\n")
        clock=self.root/'clock';clock.write_text('100\n')
        # Substitute only the monotonic clock boundary; run the actual service
        # and child cleanup, without spending 30 seconds per failed attempt.
        runner='''f=$1; set -- --library; . "$f"
uptime_seconds() {
 read -r tick < "$PD10_TEST_CLOCK"
 printf '%s\\n' "$((tick+31))" > "$PD10_TEST_CLOCK"
 printf '%s\\n' "$tick"
}
main
'''
        proc=subprocess.Popen([SH,'-c',runner,'test',str(P/'wifi-service.sh')],env=self.env|{'PD10_TEST_CLOCK':str(clock)},stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,start_new_session=True)
        try: out,err=proc.communicate(timeout=5)
        finally:
            if proc.poll() is None: self.stop_service(proc)
        self.assertEqual(proc.returncode,1,(out,err))
        journal=(self.run/'wlan-events.txt').read_text()
        self.assertEqual(journal.count('event=control-timeout exit=143 control_ready=0'),5,journal)
        self.assertIn('reason=control-timeout exit=143',(self.run/'wlan-first-failure.txt').read_text())
        self.assertFalse(list(self.run.glob('*.pipe')))
        self.assertNotIn('udhcpc ',self.log.read_text())
    def test_supplicant_diagnostics_are_bounded(self):
        self.install_service("i=0; while [ \"$i\" -lt 500 ]; do printf 'nl80211: fixture failure\\n'; i=$((i+1)); done\nexit 7\n")
        proc=self.service()
        try: out,err=proc.communicate(timeout=5)
        finally:
            if proc.poll() is None: self.stop_service(proc)
        self.assertEqual(proc.returncode,1,(out,err))
        for name in ('wlan-supplicant.txt','wlan-supplicant.previous.txt','wlan-first-failure.txt'):
            lines=(self.run/name).read_text().splitlines()
            self.assertLessEqual(len(lines),131)
            self.assertEqual(sum('diagnostic limit reached' in line for line in lines),1)
if __name__=='__main__':unittest.main(verbosity=2)
