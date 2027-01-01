#!/usr/bin/env python3
import subprocess,tempfile
from pathlib import Path
from prepare import prepare,names,extra,replace,old,target
p=Path(__file__).parent
subprocess.run(['python3',str(p/'home/test-wifi-persist.py')],check=True)
subprocess.run(['python3',str(p/'home/test-alarm-ui.py')],check=True)
with tempfile.TemporaryDirectory() as td:
 w=Path(td)
 for f in (p/'fixture').iterdir():
  path=w/('patch-v30.11' if f.name=='init' else 'linux/drivers/clk/mediatek' if f.name=='clk-mt6575-pd10.c' else 'linux/drivers/input/touchscreen' if f.name=='pd10-gt827.c' else 'linux/drivers/i2c/busses' if f.name=='i2c-mt6575-pd10.c' else 'linux/arch/arm/boot/dts')/f.name
  path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(f.read_bytes())
 original=f'file /init {old}/init 0755 0 0\nfile /bin/nano-home {old}/ramdisk/nano-home 0755 0 0\n'+''.join(f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0\n' for n in names)
 root=w/'rootfs.list';root.write_text(original)
 new=prepare(w);assert new==prepare(w) and root.read_text()==original
 assert f'file /etc/pd10-runtime-version {p}/runtime-version 0444 0 0' in new
 assert new.count('file /lib/pd10/')==19
 display='pd10-mt6575-display'
 sgx=prepare(w,sgx_drm=True)
 for n in names+extra:
  base_entry=f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0'
  built_entry=f'file /lib/pd10/{n}.ko {target}/module/{n}.ko 0644 0 0'
  expected=built_entry if n in extra or (n in replace and n!=display) else base_entry
  assert expected in new, (n, expected)
  expected=built_entry if n in extra or n in replace else base_entry
  assert expected in sgx, (n, expected)
 assert f'{target}/nano-home' in new
 assert f'file /bin/pd10-usb-storage.sh {target}/usb-storage.sh 0755 0 0' in new
 net=prepare(w,True);assert net.count('file /lib/pd10/')==19 and 'file /bin/wpa_supplicant ' in net and 'file /bin/pd10-wifi-service.sh ' in net and 'file /bin/wpa_supplicant ' not in new
 assert net.count('dir /etc ')==1
 native=prepare(w,True,True,True);assert native.count('file /lib/pd10/')==20 and 'pd10-mt6620-hif.ko' not in native and 'file /lib/pd10/pd10-audio-native.ko' in native and 'file /lib/pd10/wlan_mt6620.ko' in native and 'file /lib/firmware/WIFI_RAM_CODE' in native
 assert f'file /usr/bin/pd10-audio-control {target}/pd10-audio-control 0755 0 0' in native
 assert native.count('dir /usr ')==1 and native.count('dir /usr/bin ')==1
 assert '/usr/bin/pd10-audio-control' not in new
 print('PASS: optional native userspace network rootfs plan; default remains unchanged')
 root.write_text(new)
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('stale unified rootfs was accepted')
 root.write_text(original);(w/'patch-v30.11/init').write_text('wrong')
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('wrong base was accepted')
 print('PASS: unchanged base files, exact module and renderer paths, 19 modules, idempotent plan and invalid base rejection')
 exe=w/'nano-home'
 subprocess.run(['cc','-DNANO_HOST_TEST','-DNANO_BUILD_EPOCH=1796860000','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p/'home/nano-home.c'),'-o',str(exe)],check=True)
 for arg in ('--touch-filter-test','--clock-cal-test','--keyboard-test'):
  subprocess.run([str(exe),arg],check=True);print('PASS: '+arg)
 subprocess.run([str(exe),'--audio-settings-test',str(w/'audio-test-request')],check=True)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-policy.c'),'-o',str(w/'policy')],check=True)
 subprocess.run([str(w/'policy')],check=True)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-aux-policy.c'),'-o',str(w/'aux-policy')],check=True)
 subprocess.run([str(w/'aux-policy')],check=True)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-dma.c'),'-o',str(w/'dma-policy')],check=True)
 subprocess.run([str(w/'dma-policy')],check=True)
 state=w/'power.txt'
 for code,expected in [(0,'EXT / CHG OFF'),(2,'CHG SAFE'),(3,'CHG PRE'),(4,'CHG ACTIVE*'),(6,'CHG DONE'),(7,'POWER PATH'),(11,'CHG FAULT'),(15,'CHG FAULT'),(16,'EXT / CHG ?')]:
  state.write_text(f'POWER uptime=15 CPU_BUSY_PCT=2.1\nNCP1851 STATUS=00 STATE={code} CTRL1=40\n')
  assert subprocess.check_output([str(exe),'--charger-test',str(state)],text=True).strip()==f'{code if code<16 else -1} {expected}'
 state.write_text('NCP1851 read timeout/error\n');assert subprocess.check_output([str(exe),'--charger-test',str(state)],text=True).strip()=='-1 EXT / CHG ?'
 print('PASS: cached charger state/unknown/fault labels')
i=(p/'init').read_text();d=(p/'unified.dts').read_text();a=(p/'module/pd10-audio-diag.c').read_text();b=(p/'rebuild.sh').read_text()
assert 'runtime_revision=$(<"$p/runtime-version")' in b and '/etc/pd10-runtime-version' in i
assert 'sd_worker >>' not in i and 'remount,rw' not in i
assert 'home-ready' in i and 'unified_worker >>' in i and i.index('insmod /lib/pd10/pd10-extra-mmc.ko')<i.index('lab_load pd10-camera-id')<i.index('lab_load pd10-audio-diag')
assert '/c1220000.mmc/' in i and 'blockdev --setro' in i
assert all(x in i for x in ('rtc-raw.txt','rtc-later.txt','touch-cal.txt','unified.txt','battery_status'))
assert d.count('yecon,pd10-')==12 and '#include "pd10-home.dts"' in d and '0xc20c1200' not in d
assert 'devm_ioremap(d,0xc20c1200,4)' in a and 'devm_platform_ioremap_resource(pdev,1)' not in a
assert b.count('pd10_pack_recovery "$p/emmc/pack-normal.py"')==1 and 'trap \'rm -rf -- "$stage"\' EXIT' in b and 'make clean' not in b
assert 'python3 "$packer"' in (p/'image/recovery.sh').read_text() and '6291456' in (p/'image/recovery.sh').read_text()
assert b.index('verify.py') < b.index('image/verify-zimage.py') < b.index('pd10_pack_recovery "$p/emmc/pack-normal.py"')
assert 'yecon,pd10-sgx-identify-v29' not in d
print('PASS: split-image boot wiring, deferred probes, shared LARB3 mapping, read-only storage and USB diagnostics')

radio=(p/'module/pd10-extra-mmc.c').read_text();clk=(p/'module/clk-mt6575-pd10.c').read_text();aux=(p/'module/pd10-aux-i2c.c').read_text();bus=(p/'module/i2c-mt6575-pd10.c').read_text()
assert 'if(h->sdio){rc=pd10_radio_on' in radio and radio.index('pd10_radio_on(&pdev->dev)')<radio.index('rc=mmc_add_host(mmc);if(rc)goto free;')
assert all(x in d for x in ('<&pd10_gpio 59 64>','<&pd10_gpio 185 64>','<&pd10_gpio 149 64>','<&pd10_clk 180>'))
assert 'gpiod_set_value_cansleep(r->pmu185,1)' in radio and 'gpiod_set_value_cansleep(r->reset,1)' in radio
assert 'writew(pdn|BIT(9),c->rtc+0x58)' in clk and 'writew(con&~BIT(5),c->rtc+0x78)' in clk and 'RTC EARLY' in clk
assert 'if(n!=2 || m[1].addr!=m[0].addr || m[0].len!=1' in bus and 'pd10_aux_read_ok' in bus
assert 'i2c_transfer(c->adapter,msg,2)' in aux and 'i2c_master_send' not in aux and 'i2c_smbus_write' not in aux
assert 'rtc-early.txt' in i and 'lab_load pd10-aux-i2c' in i
assert 'stock-firmware' not in new and 'stock-firmware' not in net
subprocess.run(['sha256sum','-c','SHA256SUMS'],cwd=p/'stock-firmware',check=True)
print('PASS: board-specific radio sequencing, RTC early capture, no charger writes, and firmware staging integrity')

assert 'radio_quiesce' in i and 'printf "%s" c1240000.mmc > /sys/bus/platform/drivers/pd10-extra-mmc/unbind' in i
assert 'c1220000.mmc >' not in i and 'c1230000.mmc >' not in i
assert i.index('mv "$LOG/radio-result.tmp" "$LOG/radio-result.txt"')<i.index(' radio_quiesce\n')
assert 'power_worker &' in i and 'tail -n 11' in i and 'sleep 15' in i
assert 'while :; do $BB sleep 15; unified_snapshot; done' not in i
assert 'count=$(((count+1)%3))' in i and 'sleep 10' in i
assert 'poll(waits,nw,kms_flip_pending?25:mp_active?33:bento_ui_animating()?20:music_ui_animating()?100:(desktop_page==1&&!yt_keyboard&&yt_ui_busy())?150:sgx_ui_animating()?150:bento_home_anim?75:(hw_keys.power_down?100:1000))' in (p/'home/nano-home.c').read_text()
assert 'VIN_SNS=%02x VBAT_SNS=%02x TEMP_SNS=%02x' in aux
print('PASS: radio-only detach, bounded USB reports, cached power sample loop, no charger register writes')

subprocess.run(['sh','-n',str(p/'usb-storage.sh')],check=True)
with tempfile.TemporaryDirectory() as td:
 root=Path(td);(root/'block').mkdir()
 def disk(n,host,typ,cid):
  d=root/'devices'/host/'mmc_host'/'card'/'block'/n;d.mkdir(parents=True)
  (d/'device').mkdir();(d/'device/type').write_text(typ+'\n');(d/'device/cid').write_text(cid+'\n');(root/'block'/n).symlink_to(d)
 def found():
  return subprocess.run(['sh','-c','script=$1; root=$2; set -- --library; . "$script"; BB=command; find_sd "$root"','test',str(p/'usb-storage.sh'),str(root)],capture_output=True,text=True)
 cid='0123456789abcdef'*2
 disk('mmcblk0','c1220000.mmc','MMC',cid);assert found().returncode!=0
 disk('mmcblk1','c1240000.mmc','SD',cid);assert found().returncode!=0
 disk('mmcblk2boot0','c1230000.mmc','SD',cid);assert found().returncode!=0
 disk('mmcblk3','c1230000.mmc','SD','bad');assert found().returncode!=0
 disk('mmcblk4','c1230000.mmc','SD',cid);assert found().stdout.strip()=='mmcblk4 '+cid
 disk('mmcblk5','c1230000.mmc','SD',cid);assert found().returncode!=0
 print('PASS: SD selection rejects eMMC, wrong controller, boot partition, bad CID and ambiguous cards')
u=(p/'usb-storage.sh').read_text()
assert 'blockdev --setro' in u and '"$LUN/ro"' in u and 'allow_writes' in u
assert 'removable' in u and '/proc/self/fd/9' in u and 'exec 9<' in u and 'acm.debug' in u
assert 'stop_local ||' in u and 'not_mounted' in u and 'blockdev --setrw' in u and 'PD10-LOG-CARD' in u
assert 'umount -l' not in u and 'umount -f' not in u
assert 'blockdev --flushbufs' in u and 'write_cid' in u
assert 'USB STORAGE' in u and '/run/pd10/usb-storage.txt' in i
assert '--disable USB_G_SERIAL --enable USB_CONFIGFS --enable USB_CONFIGFS_ACM --enable USB_CONFIGFS_MASS_STORAGE' in b
assert 'pd10_copy_changed "$desired" linux/.config' in b and 'cmp /work/.pd10-v32-baseline.config "$base/kernel.config"' in b and 'config_backup' not in b
print('PASS: composite function and isolated config wiring (static checks; no gadget emulation)')

with tempfile.TemporaryDirectory() as td:
 gate=Path(td)/'allow_writes'
 for value,allowed in [('N',True),('0',True),('Y',False),('1',False),('',False),('unknown',False)]:
  gate.write_text(value+'\n')
  r=subprocess.run(['sh','-c','script=$1; gate=$2; set -- --library; . "$script"; BB=command; PARAM=$gate; gate_locked','test',str(p/'usb-storage.sh'),str(gate)])
  assert (r.returncode==0)==allowed
 print('PASS: bool parameter N/0 accepted; enabled or unknown gate refused')
assert "printf 'high-speed\\n'" in u and '"$state" = configured' in u
assert 'SD RW + DEBUG' in (p/'home/nano-home.c').read_text() and 'SD RW + DEBUG' in i
assert 'pd10-mt6620-hif' in i and 'pd10-mt6620-hif' in b
assert 'pd10-media-worker.sh' in (p/'prepare.py').read_text()
subprocess.run(['sh','-n',str(p/'media-worker.sh')],check=True)
assert 'pd10-mt6620-hif' in (p/'module/Makefile').read_text()
assert 'sdio_enable_func' in (p/'module/pd10-mt6620-hif.c').read_text()
assert 'pd10_fw_write_arg(arg)' in (p/'module/pd10-extra-policy.h').read_text()
assert 'pd10_fw_wire_ok(c->arg,h->buf,n,d->blksz,d->blocks)' in radio
assert 'd->blocks>h->mmc->max_blk_count' in radio and 'd->blocks>1?BIT(12):BIT(11)' in radio
assert 'if(sg_copy_to_buffer' in radio and 'pd10_emmc_write_ok' in radio
assert 'stop_local ||' in u and 'not_mounted "$disk"' in u
assert u.index('  printf \'%s\' "$cid" > "$CIDPARAM"')<u.index('  printf \'1\\n\' > "$PARAM"')<u.index('/proc/self/fd/9 "$LUN/file"')
assert u.index('  $BB timeout -s KILL 15 $BB blockdev --flushbufs')<u.index('  lock_writes && $BB blockdev --setro')
assert 'PD10-LOG-CARD' in u and 'mode=RO; [ "$marked" = 0 ] || mode=RW' in u
assert 'media_pid' in u and 'wait "$media_pid"' in u and 'umount -l' not in u
assert 'MP3 ready / no ALSA output' in (p/'media-worker.sh').read_text()
assert 'mp3-test' in (p/'media-worker.sh').read_text() and 'mp3-play' in (p/'media-worker.sh').read_text()
assert 'SNDRV_PCM_IOCTL_WRITEI_FRAMES' in (p/'media/pd10-media.c').read_text()
print('PASS: CID write gate ordering, exclusive SD mount/LUN ownership wiring, flush-before-lock, narrow MT6620 HIF policy and actual media decoder/player wiring (static checks)')

# Verify the actual Docker COPY dependency closure before ARM toolchain build.
subprocess.run(['python3',str(p/'media/test-media-preflight.py')],check=True)
subprocess.run(['python3',str(p/'media/test-vcodec-media.py')],check=True)

# Regression for the reported missing -lmpg123 static archive.
mb=(p/'build-media.sh').read_text(); ms=(p/'build-mpg123-static.sh').read_text(); df=(p/'Dockerfile').read_text()
assert 'apt-get source --download-only "mpg123=$version"' in ms
assert '--host=arm-linux-gnueabihf' in ms and '--disable-shared --enable-static' in ms
assert 'src/libmpg123/.libs/libmpg123.a' in ms and '/usr/include/arm-linux-gnueabihf/mpg123.h' in ms and '/usr/include/arm-linux-gnueabihf/fmt123.h' in ms
assert 'make -j2 src/libmpg123/libmpg123.la' in ms
assert '"$source" "$jpeg" "$mpg"' in mb and '-static' in mb and '-lmpg123' not in mb
assert 'INTERP' in mb and 'NEEDED' in mb and 'readelf -h' in mb
assert b.index('pd10_cached_binary "$p/pd10-media"') < b.index('linux/scripts/config --file')
assert '-lmpg123' not in b and 'build-media.sh' in df and 'pd10-media.c' in df
for path in ('build-media.sh','build-mpg123-static.sh'):
 subprocess.run(['bash','-n',str(p/path)],check=True)
print('PASS: static media dependency build, explicit archives and pre-kernel ELF checks (source/syntax tests; ARM linking requires Podman)')

# Regression for APT Signed-By error: verify with a real APT parser where
# available, without updating host lists or contacting the network.
import shutil
helper=p/'enable-debian-sources.sh'
subprocess.run(['bash','-n',str(helper)],check=True)
with tempfile.TemporaryDirectory() as td:
 a=Path(td); parts=a/'sources.list.d'; parts.mkdir(); lists=a/'lists'; lists.mkdir()
 key='/usr/share/keyrings/debian-archive-keyring.gpg'
 deb822=parts/'debian.sources'
 original_sources=f'Types: deb\nURIs: http://deb.debian.org/debian\nSuites: bookworm bookworm-updates\nComponents: main\nSigned-By: {key}\n\nTypes: deb\nURIs: http://deb.debian.org/debian-security\nSuites: bookworm-security\nComponents: main\nSigned-By: {key}\n'
 deb822.write_text(original_sources)
 obsolete=parts/'pd10-mpg123-source.list'; obsolete.write_text('deb-src http://deb.debian.org/debian bookworm main\n')
 subprocess.run(['bash',str(helper),str(a)],check=True)
 assert not obsolete.exists()
 expected=original_sources.replace('Types: deb\n','Types: deb deb-src\n')
 assert deb822.read_text()==expected
 subprocess.run(['bash',str(helper),str(a)],check=True); assert deb822.read_text()==expected
 def apt_check():
  if not shutil.which('apt-get'):return False
  opts=['apt-get','-o',f'Dir::Etc::sourcelist={a / "sources.list" if (a / "sources.list").exists() else "/dev/null"}', '-o',f'Dir::Etc::sourceparts={parts}','-o',f'Dir::State::lists={lists}','-o','APT::Get::List-Cleanup=0','--print-uris','update']
  r=subprocess.run(opts,text=True,capture_output=True,check=True)
  for path in ('bookworm/main/source/Sources','bookworm-updates/main/source/Sources','bookworm-security/main/source/Sources'):
   assert path in r.stdout,(path,r.stdout,r.stderr)
  assert 'Conflicting values' not in r.stderr
  return True
 parsed=apt_check()
 deb822.unlink()
 legacy=a/'sources.list'
 lines=f'deb [signed-by={key}] http://deb.debian.org/debian bookworm main\ndeb [signed-by={key}] http://deb.debian.org/debian bookworm-updates main\ndeb [signed-by={key}] http://deb.debian.org/debian-security bookworm-security main\n'
 legacy.write_text(lines)
 subprocess.run(['bash',str(helper),str(a)],check=True)
 assert legacy.read_text()==lines and obsolete.read_text()==lines.replace('deb [','deb-src [')
 subprocess.run(['bash',str(helper),str(a)],check=True); assert obsolete.read_text()==lines.replace('deb [','deb-src [')
 parsed=apt_check() and parsed
 print('PASS: deb822 and legacy source configuration, preserved Signed-By, idempotence, '+('real offline APT URI parser' if parsed else 'APT parser unavailable; text tests only'))

# Real shell control-flow tests, not actual configfs/USB hardware.
assert 'gpio-mt6575-pd10' not in replace and 'pd10-msdc-pio' in replace
assert 'fault_sample' not in aux and 'brightness_update' not in (p/'home/nano-home.c').read_text()
assert i.index('--gadget-only >>')<i.index('load pd10-msdc-pio')
assert 'GADGET ERROR' in i and 'GADGET=%s' in i
assert 'gadget_init_once' not in u[u.index('main() {'):]
with tempfile.TemporaryDirectory() as td:
 root=Path(td);script=str(p/'usb-storage.sh');log=root/'log';log.mkdir()
 # Stub hardware-only configfs operations. Exercise actual gadget startup
 # code with no SD gate or block device, mass failure and ACM fallback.
 shell=r'''script=$1; LOGROOT=$2; mode=$3; set -- --library; . "$script"
 BB=command; LOG=$LOGROOT; PARAM=$LOGROOT/no-sd-gate
 G=$LOGROOT/gadget; mkdir -p "$G/configs/c.1"; : > "$G/UDC"
 setup_acm() { [ "$mode" != acmfail ]; }
 setup_mass() { [ "$mode" != massfail ] || return 1; touch "$G/configs/c.1/mass_storage.sd"; }
 gadget_bind() { if [ "$mode" = bindfail ] && [ -e "$G/configs/c.1/mass_storage.sd" ]; then return 1; fi; printf '%s\n' "$1" > "$G/UDC"; }
 gadget_init_once mock.udc'''
 for mode,expected in [('ok','mock.udc 1'),('massfail','mock.udc 0'),('bindfail','mock.udc 0'),('acmfail',None)]:
  case=root/mode;case.mkdir()
  r=subprocess.run(['sh','-c',shell,'test',script,str(case),mode])
  ready=case/'usb-gadget-ready'
  if expected is None:assert r.returncode!=0 and not ready.exists() and 'ERROR SETUP ACM' in (case/'usb-gadget-stage.txt').read_text()
  else:assert r.returncode==0 and ready.read_text().strip()==expected and not (case/'no-sd-gate').exists()
  if mode=='bindfail':assert not (case/'gadget/configs/c.1/mass_storage.sd').exists()
 # Exact UDC ancestry, reject unrelated and ambiguous devices.
 udcs=root/'udcs';udcs.mkdir()
 def add_udc(name,host):
  dev=root/'devices'/host/name;dev.mkdir(parents=True);(dev/'state').write_text('not attached\n');(udcs/name).symlink_to(dev)
 def find():return subprocess.run(['sh','-c','script=$1; u=$2; set -- --library; . "$script"; BB=command; UDC_ROOT=$u; find_udc','test',script,str(udcs)],text=True,capture_output=True)
 add_udc('other.udc','unrelated.usb');assert find().returncode!=0
 add_udc('pd10.udc','c1210000.usb');assert find().stdout.strip()=='pd10.udc'
 add_udc('second.udc','c1210000.usb');assert find().returncode!=0
 print('PASS: independent USB setup with SD gate absent, composite/ACM fallback and failure states, exact UDC selection (mock shell tests)')

# Generate the identical stock image used in the target module and test the actual encoder/validator.
with tempfile.TemporaryDirectory() as td:
 root=Path(td);(root/'module').mkdir()
 for n in ('pd10-mt6620-proto.h','pd10-extra-policy.h'):
  (root/'module'/n).write_bytes((p/'module'/n).read_bytes())
 subprocess.run(['python3',str(p/'gen-fw.py'),str(root/'module/pd10-fw-generated.h')],check=True)
 (root/'test-fw.c').write_bytes((p/'test-fw.c').read_bytes())
 subprocess.run(['cc','-std=c99','-O2','-Wall','-Wextra','-Werror',str(root/'test-fw.c'),'-o',str(root/'test-fw')],check=True)
 subprocess.run([str(root/'test-fw')],check=True)
assert 'pd10_fw_download(packet,pd10_stock_fw+off,off,seq)' in (p/'module/pd10-mt6620-hif.c').read_text()
assert 'wait_ack(f,packet,seq)' in (p/'module/pd10-mt6620-hif.c').read_text()
assert 'pd10_fw_start(packet,seq)' in (p/'module/pd10-mt6620-hif.c').read_text()
assert 'RADIO FW READY PASS' in (p/'home/wifi-backend.h').read_text()
assert 'python3 "$p/gen-fw.py"' in b and 'assert fw in' in b
assert '$BB dmesg | $BB grep -E \'RADIO (HIF|FW)\'' in i
print('PASS: firmware generator, boot protocol and UI wiring; no hardware enumeration or scan claimed')

# v30.22 additions: host-side portable tests and integration checks.
with tempfile.TemporaryDirectory() as td:
 root=Path(td)
 for src in ('test-r5.c','test-resample.c'):
  exe=root/src.removesuffix('.c')
  subprocess.run(['cc','-std=c99','-O2','-Wall','-Wextra','-Werror',str(p/src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 # Real compiled-DT check accepts exactly the selected speed, rejects wrong node/speed.
 f=root/'compiled.dts'
 for speed in ('full','high'):
  f.write_text('/ {\n usb@c1210000 { maximum-speed = "'+speed+'-speed"; dr_mode = "peripheral"; }; };')
  subprocess.run(['python3',str(p/'verify-usb-dt.py'),str(f),speed],check=True)
  assert subprocess.run(['python3',str(p/'verify-usb-dt.py'),str(f),'high' if speed=='full' else 'full'],capture_output=True).returncode!=0
assert 'pd10_sdio_r5_error(c->resp[0])' in radio and radio.index('pd10_sdio_r5_error(c->resp[0])')<radio.index('rc=use_dma?dma_transfer(h,d,n):pio_transfer(h,d)')
assert 'radio_worker >>' in i and i.index('radio_worker >>')<i.index('lab_load pd10-camera-id')
assert 'PD10_USB_HIGH_SPEED' in d and 'verify-usb-dt.py' in b
assert 'PD10_WLAN_STACK' in b and 'sha256sum -c SHA256SUMS-wifi' in b
assert 'pd10_resample_push' in (p/'media/pd10-media.c').read_text()
subprocess.run(['python3',str(p/'network/test-network.py')],check=True)
print('PASS: v30.22 native PCM preparation, SDIO response handling, independent radio worker, optional USB HS DT and WLAN infrastructure')

# Native transport / speaker register policies and real PCM-profile parser.
with tempfile.TemporaryDirectory() as td:
 root=Path(td)
 for src,flags in [('test-runtime.c',[]),('test-resample.c',['-DPD10_PCM_RATE=44100U'])]:
  exe=root/src.removesuffix('.c')
  subprocess.run(['cc','-std=c99','-O2','-Wall','-Wextra','-Werror',*flags,str(p/src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
subprocess.run(['python3',str(p/'native/test-audio-profile.py')],check=True)
subprocess.run(['python3',str(p/'media/test-pcm-io.py')],check=True)
subprocess.run(['python3',str(p/'media/test-media.py')],check=True)
assert 'speaker_access=1' in i and 'wlan_runtime=1' in i and 'lab_load pd10-audio-native' in i
assert '0xd1140000' in (p/'module/pd10-audio-native.c').read_text()
print('PASS: native PCM and runtime SDIO integration wiring; native WLAN build is separately gated')

# Source and integration regression tests, no simulated hardware success.
wdt=(p/'module/pd10-watchdog.c').read_text()
assert 'MODE_KEY 0x2200' in wdt and 'RESTART_KEY 0x1971' in wdt
assert all((((sec<<11)|8)>>11)==sec and ((sec<<11)|8)<=65535 for sec in range(1,32))
assert 'PD10_WDT_ENABLE' in d and 'PD10_WDT_ENABLE' in b
assert 'pd10_rtc_set_time' in clk and 'actual>wanted+2' in clk and 'RTC_FEATURE_ALARM' in clk
assert 'devm_iio_device_register' in aux and 'devm_power_supply_register' in aux
assert 'devm_iio_device_register' in (p/'module/pd10-auxadc.c').read_text()
assert 'if(c->opcode==53)rc=runtime_ok?0:-EPERM' in radio
assert 'regulatory.db.p7s' in native and 'mt6620_patch_e3_hdr.bin' in native
assert 'CFG_SDIO_RX_AGG' in (p/'network/mt6620/port.py').read_text()
print('PASS: new RTC, WDT field bounds, IIO/ADC, power_supply, strict CMD53 and signed firmware integration wiring (source only)')

# Keypad decoding and integration, optional RTC IRQ not fabricated.
with tempfile.TemporaryDirectory() as td:
 exe=Path(td)/'kpd'
 subprocess.run(['cc','-std=c99','-Wall','-Wextra','-Werror',str(p/'test-keypad.c'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
assert 'pd10-keypad' in extra and 'lab_load pd10-keypad' in i and 'mt6575-keypad' in d
assert 'yecon,keycodes = <114 115 ' in d and 'interrupt-names = "rtc"' not in d
assert 'of_irq_get_byname(d->of_node,"rtc")' in clk and 'clear_bit(RTC_FEATURE_ALARM' in clk
assert radio.index('devm_add_action_or_reset(d,pd10_clock_release,r->rtc)')<radio.index('devm_add_action_or_reset(d,pd10_radio_off,r)')
print('PASS: keypad module wiring, conditional RTC alarm, radio release order')
assert 'PD10_MSDC_DMA' in d and 'PD10_BMA_ACTIVE' in d
assert d.count('yecon,msdc-dma;')==2 and d.count('yecon,bma-active;')==2
assert '#ifdef PD10_EMMC_DMA\n&{/mmc@c1220000}' in d
assert '#ifdef PD10_MSDC_DMA\n&{/mmc@c1240000}' in d
assert 'PD10_EMMC_DMA' in b and 'verify-mmc-dt.py' in b
assert 'for opt in PD10_MSDC_DMA PD10_BMA_ACTIVE' in b
assert radio.index('if(use_dma)change(h,CFG,PIO,0)')<radio.index('wr(h,ARG,c->arg);')<radio.index('wr(h,CMD,raw)')
assert 'h->dma_buf&&!h->dma_poisoned' in radio and 'h->dma_poisoned=true;h->ios_err=-EIO' in radio
assert 'pd10_bma_mode_ok(0x18,modereg,id,old,m[0].buf[1])' in bus
assert 'restore=bma_mode(b->client,power)' in aux
assert 'IIO_VAL_FRACTIONAL_LOG2' in (p/'module/pd10-auxadc.c').read_text()
print('PASS: DT opt-ins, DMA command ordering, quarantine, BMA mode restoration and nominal ADC scale (source checks)')

# New WMT transport, clock arithmetic and widened read-only eMMC policy.
with tempfile.TemporaryDirectory() as td:
 for name in ('clock','emmc-wide'):
  exe=Path(td)/name
  subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror',str(p/'radio'/('test-'+name+'.c')),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
  print('PASS: '+name+' policy')
subprocess.run(['python3',str(p/'radio/test-wmt.py')],check=True)
assert 'PD10_WMT_UART' in b and 'PD10_EMMC_WIDE' in b
assert 'yecon,wmt-before-sdio;' in d and 'yecon,emmc-wide;' in d
assert 'gpio71", "gpio79"' in d and '&uart2' in d and 'yecon,wmt-uart-clock' in d
assert 'pd10_uart_rate' in clk and 'readw(c->mainpll+4)' in clk
assert 'if(h->wmt_hold)' in radio and 'if(h->host_added)mmc_remove_host(mmc)' in radio
assert 'pd10_emmc_wide_ok' in radio and 'MMC_CAP_8_BIT_DATA' in radio
assert i.index('/bin/pd10-wmt "$wmt_mode"') < i.index("printf 'start\\n' > /sys/bus/platform/devices/c1240000.mmc/wmt_start") < i.index('insmod /lib/pd10/wlan_mt6620.ko')
assert 'pd10_wmt_rev=$wmt_rev' in i and 'file /bin/pd10-wmt' in native
assert "a['bin/pd10-wmt']" in (p/'verify.py').read_text()
assert 'WIFI_RAM_CODE_E6' in (p/'network/mt6620/port.py').read_text()
print('PASS: WMT init-before-SDIO gate, revision-selected WLAN, UART clock and eMMC opt-in build wiring (source only)')
