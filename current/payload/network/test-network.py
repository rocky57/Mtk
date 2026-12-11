import os, pathlib, subprocess, tempfile, unittest

P=pathlib.Path(__file__).resolve().parent
class Runtime(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=pathlib.Path(self.tmp.name)
        self.bb=self.root/'busybox';self.log=self.root/'calls'
        self.bb.write_text('''#!/bin/sh
case "$1" in ip|ifconfig) printf '%s\\n' "$*" >> "$PD10_CALLS"; exit 0;; esac
exec "$@"
''');self.bb.chmod(0o755)
        self.run=self.root/'run';self.run.mkdir()
        self.resolv=self.root/'etc/resolv.conf'
        self.sys=self.root/'sys/class/net';self.sys.mkdir(parents=True)
        self.backends=self.root/'wpa-backends';self.backends.write_text('nl80211,wext\n')
        self.env=os.environ|{'PD10_BB':str(self.bb),'PD10_CALLS':str(self.log),'PD10_RUN':str(self.run),'PD10_RESOLV':str(self.resolv),'PD10_SYS':str(self.root/'sys'),'PD10_BACKENDS':str(self.backends),'interface':'wlan0'}
    def tearDown(self): self.tmp.cleanup()
    def dhcp(self,event,**kwargs): return subprocess.run(['sh',str(P/'dhcp-event.sh'),event],env=self.env|kwargs,capture_output=True,text=True)
    def test_wireless_discovery(self):
        (self.sys/'eth0').mkdir();(self.sys/'lo').mkdir()
        cmd=['sh','-c','. "$1" --library; find_wlan','test',str(P/'wifi-service.sh')]
        # Dash does not reliably pass arguments to dot; use explicit shell $1.
        cmd=['sh','-c','f=$1; set -- --library; . "$f"; find_wlan','test',str(P/'wifi-service.sh')]
        self.assertNotEqual(subprocess.run(cmd,env=self.env,capture_output=True).returncode,0)
        (self.sys/'wlan0/wireless').mkdir(parents=True)
        self.assertEqual(subprocess.check_output(cmd,env=self.env,text=True).strip(),'wlan0')
    def test_backend(self):
        (self.sys/'wlan0/phy80211').mkdir(parents=True)
        cmd=['sh','-c','f=$1; set -- --library; . "$f"; backend wlan0','test',str(P/'wifi-service.sh')]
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
if __name__=='__main__':unittest.main(verbosity=2)
