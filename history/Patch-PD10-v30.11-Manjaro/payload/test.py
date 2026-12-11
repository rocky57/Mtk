import hashlib,json,subprocess,tempfile
from pathlib import Path
p=Path(__file__).parent;m=json.loads((p/'manifest.json').read_text())
def run(*args,ok=True):
 r=subprocess.run(['python3',str(p/'prepare.py'),*map(str,args)],capture_output=True,text=True)
 assert (r.returncode==0)==ok,(r.stdout,r.stderr)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
for base in ('v30.6','v30.7','v30.8','v30.9','v30.10'):
 with tempfile.TemporaryDirectory() as td:
  root=Path(td);linux=root/'linux';prev=root/f'patch-{base}';prev.mkdir();(prev/'init').write_bytes((p/'test-fixture'/('init-'+base)).read_bytes())
  olddir=root/'patch-v29.3';olddir.mkdir()
  for i,(rel,rec) in enumerate(m['files'].items()):
   f=linux/rel;f.parent.mkdir(parents=True,exist_ok=True)
   f.write_bytes((p/'test-fixture'/f'{i}-{base}').read_bytes());assert sha(f)==rec['previous'][base],rel
  dtmk=linux/'arch/arm/boot/dts/Makefile';dtmk.write_text('dtb-y += pd10-display.dtb pd10-safe.dtb\ndtb-$(CONFIG_MACH_MT6577) += pd10-home-cpu.dtb pd10-home.dtb pd10-sgx.dtb\n')
  old='file /init /work/init 0755 0 0\nfile /bin/busybox /work/ramdisk/busybox 0755 0 0\n'+''.join(f'file /lib/pd10/m{i}.ko /work/ramdisk/m{i}.ko 0644 0 0\n' for i in range(9))
  (olddir/'rootfs.original.list').write_text(old)
  current=old.replace('/work/init',f'/work/patch-{base}/init').replace('/work/ramdisk/m',f'/work/patch-{base}/ramdisk/m')+f'file /bin/nano-home /work/patch-{base}/ramdisk/nano-home 0755 0 0\n';(root/'rootfs.list').write_text(current)
  rel=next(iter(m['files']));f=linux/rel;orig=f.read_bytes();f.write_bytes(b'wrong');run('apply',root,base,ok=False);f.write_bytes(orig)
  run('apply',root,base);run('rootfs',root,base);before={str(f):sha(f) for f in root.rglob('*') if f.is_file()}
  run('apply',root,base);run('rootfs',root,base);after={str(f):sha(f) for f in root.rglob('*') if f.is_file()};assert before==after
  assert '/work/patch-v30.11/ramdisk/nano-home' in (root/'rootfs.list').read_text()
  for rel,rec in m['files'].items():assert sha(linux/rel)==(sha(p/rec['new']) if rec['new'] else rec['previous'][base]),rel
  assert dtmk.read_text().count('pd10-home-cpu.dtb')==1
 print('PASS: exact '+base+' tree, rejection of modified files, idempotent overlay and rootfs')
# Exercise the real write-test function with fake filesystem, fake mount/sync,
# and a simulated command line. No host mounts or real SD writes.
s=(p/'init').read_text();fn=s[s.index('write_test() {'):s.index('# Copy a single fixed-size')]
for mode,marker,existing,expected in [('home-cpu',True,False,False),('normal',False,False,False),('normal',True,True,False),('normal',True,False,True)]:
 with tempfile.TemporaryDirectory() as td:
  root=Path(td);card=root/'card';card.mkdir();log=root/'log';log.mkdir()
  (root/'cmdline').write_text(f'pd10.mode={mode}\n');(root/'param').write_text('0\n');(root/'cid').write_text('')
  if marker:(card/'PD10-WRITE-TEST.OK').write_text('PD10-WRITE-TEST-CARD\n')
  if existing:(card/'PD10-WRITE-RESULT.txt').write_text('preserve me\n')
  bb=root/'bb';bb.write_text('#!/bin/sh\ncase "$1" in timeout) shift 4; exec "$0" "$@";; mount|umount|sync) exit 0;; *) exec /usr/bin/env "$@";; esac\n');bb.chmod(0o755)
  f=fn.replace('/proc/cmdline',str(root/'cmdline')).replace('/mnt/logcard',str(card)).replace('/run/pd10',str(log))
  cmd=f'BB={bb}; LOG={log}; PARAM={root}/param; CIDPARAM={root}/cid; CID=0123456789abcdef0123456789abcdef; DEV=/fake; sd_stage() {{ printf "%s\\n" "$*"; }}; card_current() {{ return 0; }};\n'+f+'\nwrite_test\n'
  r=subprocess.run(['sh','-c',cmd],capture_output=True,text=True)
  assert r.returncode==0,(mode,marker,existing,r.stdout,r.stderr)
  assert ('WRITE TEST OK (READBACK)' in r.stdout)==expected,(r.stdout,r.stderr)
  assert (root/'param').read_text().strip()=='0'
  if existing:assert (card/'PD10-WRITE-RESULT.txt').read_text()=='preserve me\n'
  elif expected:assert (card/'PD10-WRITE-RESULT.txt').read_bytes()==(log/'write-expected.txt').read_bytes()
  else:assert not (card/'PD10-WRITE-RESULT.txt').exists()
print('PASS: mocked storage write-test gates, no writes from HOME, no overwrite, successful test readback')
ui=(p/'home/nano-home.c').read_text();sd=(p/'pd10-msdc-pio.c').read_text();clk=(p/'clk-mt6575-pd10.c').read_text()
assert '/mnt/logcard' not in ui and 'refresh_photo()' in ui and 'request_next_photo()' in ui
assert 'sd_worker >> "$LOG/sd-worker.txt" 2>&1 &' in s and s.index('sd_worker >>')<s.rindex('start_home;;')
assert 'PD10-WRITE-TEST-CARD' in s and '64K READ OK / RO' in s
assert 'readl_poll_timeout(h->base+PS,v,v&BIT(16),100,3000000)' in sd
assert 'static DEVICE_ATTR_RO(rtc_time)' in clk and 'year+=1968' in clk and 'writew' not in clk[clk.index('static ssize_t rtc_time_show'):clk.index('static DEVICE_ATTR_RO(rtc_time)')]
assert 'refresh_battery()' in ui and 'touch_count++' in (p/'home/touch-filter.h').read_text()
assert 'for variant in display safe home-cpu home-g2d;' in (p/'rebuild.sh').read_text()
print('PASS: RAM-only renderer photos, storage worker isolation, DAT0 write completion, read-only RTC, retained battery and touch')

# Ensure the tested policy is exactly the one embedded in the driver.
usb=(p/'pd10-musb.c').read_text();policy=(p/'test-usb-policy.c').read_text()
start=usb.index('struct pd10_link_policy {');end=usb.index('struct pd10_usb {');assert usb[start:end] in policy
assert 'USB_SPEED_FULL' in usb and 'usb_udc_vbus_handler' in usb and 'cancel_delayed_work_sync' in usb
assert 'usb_status_worker &' in s and 'usb_serial_worker &' in s and '[ "$(usb_state)" = configured ]' in s
assert 'usb_label' in ui and 'refresh_usb()' in ui
assert 'drivers/usb/musb/pd10-musb.o' in (p/'rebuild.sh').read_text()
print('PASS: USB policy source parity, read-only status worker, configured-only CDC, renderer and ARM preflight wiring')

assert 'wifi-backend.h' in ui and 'wifi-ui.h' in ui and 'wifi_poll()' in ui
assert 'wifi_touch(last_x,last_y)' in ui
print('PASS: native Wi-Fi UI wiring, retained hardware paths')

assert 'rtc_raw' in clk and '--sync-rtc' in s and 'rtc-raw.txt' in s
assert 'clock-touch-ui.h' in ui and 'touch-filter.h' in ui and 'cal_map(&last_x,&last_y)' in ui
assert 'drivers/input/touchscreen/pd10-gt827.o' in (p/'rebuild.sh').read_text()
assert 'GT827 rejected frame' in (p/'pd10-gt827.c').read_text()
print('PASS: RTC raw diagnostics, native time setup, touch filter/calibration and ARM preflight wiring')
