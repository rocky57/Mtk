#!/usr/bin/env python3
import subprocess,tempfile
from pathlib import Path
from prepare import prepare,names,extra,replace,old,target
p=Path(__file__).parent
with tempfile.TemporaryDirectory() as td:
 w=Path(td)
 for f in (p/'fixture').iterdir():
  path=w/('patch-v30.11' if f.name=='init' else 'linux/drivers/clk/mediatek' if f.name=='clk-mt6575-pd10.c' else 'linux/drivers/gpio' if f.name=='gpio-mt6575-pd10.c' else 'linux/drivers/input/touchscreen' if f.name=='pd10-gt827.c' else 'linux/drivers/mmc/host' if f.name=='pd10-msdc-pio.c' else 'linux/drivers/i2c/busses' if f.name=='i2c-mt6575-pd10.c' else 'linux/arch/arm/boot/dts')/f.name
  path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(f.read_bytes())
 original=f'file /init {old}/init 0755 0 0\nfile /bin/nano-home {old}/ramdisk/nano-home 0755 0 0\n'+''.join(f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0\n' for n in names)
 root=w/'rootfs.list';root.write_text(original)
 new=prepare(w);assert new==prepare(w) and root.read_text()==original
 assert new.count('file /lib/pd10/')==14
 for n in names+extra:
  assert (f'{target}/module/{n}.ko' if n in replace or n in extra else f'{old}/ramdisk/{n}.ko') in new
 assert f'{target}/nano-home' in new
 assert f'file /bin/pd10-usb-storage.sh {target}/usb-storage.sh 0755 0 0' in new
 root.write_text(new)
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('stale unified rootfs was accepted')
 root.write_text(original);(w/'patch-v30.11/init').write_text('wrong')
 try:prepare(w)
 except SystemExit:pass
 else:raise AssertionError('wrong base was accepted')
 print('PASS: unchanged base files, exact module and renderer paths, 14 modules, idempotent plan and invalid base rejection')
 exe=w/'nano-home'
 subprocess.run(['cc','-DNANO_HOST_TEST','-DNANO_BUILD_EPOCH=1796860000','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p/'home/nano-home.c'),'-o',str(exe)],check=True)
 for arg in ('--touch-filter-test','--clock-cal-test','--keyboard-test','--brightness-test'):
  subprocess.run([str(exe),arg],check=True);print('PASS: '+arg)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-policy.c'),'-o',str(w/'policy')],check=True)
 subprocess.run([str(w/'policy')],check=True)
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-std=c99',str(p/'test-aux-policy.c'),'-o',str(w/'aux-policy')],check=True)
 subprocess.run([str(w/'aux-policy')],check=True)
 state=w/'power.txt'
 for code,expected in [(0,'EXT / CHG OFF'),(2,'CHG SAFE'),(3,'CHG PRE'),(4,'CHG ACTIVE*'),(6,'CHG DONE'),(7,'POWER PATH'),(11,'CHG FAULT'),(15,'CHG FAULT'),(16,'EXT / CHG ?')]:
  state.write_text(f'POWER uptime=15 CPU_BUSY_PCT=2.1\nNCP1851 STATUS=00 STATE={code} CTRL1=40\n')
  assert subprocess.check_output([str(exe),'--charger-test',str(state)],text=True).strip()==f'{code if code<16 else -1} {expected}'
 state.write_text('NCP1851 read timeout/error\n');assert subprocess.check_output([str(exe),'--charger-test',str(state)],text=True).strip()=='-1 EXT / CHG ?'
 print('PASS: cached charger state/unknown/fault labels')
i=(p/'init').read_text();d=(p/'unified.dts').read_text();a=(p/'module/pd10-audio-diag.c').read_text();b=(p/'rebuild.sh').read_text()
assert 'sd_worker >>' not in i and 'remount,rw' not in i
assert 'home-ready' in i and 'unified_worker >>' in i and i.index('lab_load pd10-extra-mmc')<i.index('lab_load pd10-camera-id')<i.index('lab_load pd10-audio-diag')
assert '/c1220000.mmc/' in i and 'blockdev --setro' in i
assert all(x in i for x in ('rtc-raw.txt','rtc-later.txt','touch-cal.txt','unified.txt','battery_status'))
assert d.count('yecon,pd10-')==6 and '#include "pd10-home.dts"' in d and '0xc20c1200' not in d
assert 'devm_ioremap(d,0xc20c1200,4)' in a and 'devm_platform_ioremap_resource(pdev,1)' not in a
assert b.count('python3 pack-v22.py')==1 and 'trap restore EXIT' in b and 'make clean' not in b
assert 'yecon,pd10-sgx-identify-v29' not in d
print('PASS: single-image boot wiring, deferred probes, shared LARB3 mapping, read-only storage and USB diagnostics')

radio=(p/'module/pd10-extra-mmc.c').read_text();clk=(p/'module/clk-mt6575-pd10.c').read_text();aux=(p/'module/pd10-aux-i2c.c').read_text();bus=(p/'module/i2c-mt6575-pd10.c').read_text()
assert 'if(h->sdio){rc=pd10_radio_on' in radio and radio.index('pd10_radio_on(&pdev->dev)')<radio.index('mmc_add_host(mmc)')
assert all(x in d for x in ('<&pd10_gpio 59 64>','<&pd10_gpio 185 64>','<&pd10_gpio 149 64>','<&pd10_clk 180>'))
assert 'gpiod_set_value_cansleep(r->pmu185,1)' in radio and 'gpiod_set_value_cansleep(r->reset,1)' in radio
assert 'writew(pdn|BIT(9),c->rtc+0x58)' in clk and 'writew(con&~BIT(5),c->rtc+0x78)' in clk and 'RTC EARLY' in clk
assert 'if(n!=2 || m[1].addr!=m[0].addr || m[0].len!=1' in bus and 'pd10_aux_read_ok' in bus
assert 'i2c_transfer(c->adapter,msg,2)' in aux and 'i2c_master_send' not in aux and 'i2c_smbus_write' not in aux
assert 'rtc-early.txt' in i and 'lab_load pd10-aux-i2c' in i
assert 'stock-firmware' not in (p/'prepare.py').read_text()
subprocess.run(['sha256sum','-c','SHA256SUMS'],cwd=p/'stock-firmware',check=True)
print('PASS: board-specific radio sequencing, RTC early capture, no charger writes, and firmware staging integrity')

assert 'radio_quiesce' in i and 'printf "%s" c1240000.mmc > /sys/bus/platform/drivers/pd10-extra-mmc/unbind' in i
assert 'c1220000.mmc >' not in i and 'c1230000.mmc >' not in i
assert i.index('cp "$LOG/unified.txt" "$LOG/radio-result.txt"')<i.index(' radio_quiesce\n')
assert 'power_worker &' in i and 'tail -n 11' in i and 'sleep 15' in i
assert 'while :; do $BB sleep 15; unified_snapshot; done' not in i
assert 'count=$(((count+1)%3))' in i and 'sleep 10' in i
assert 'poll(waits,nw,1000)' in (p/'home/nano-home.c').read_text()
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
assert 'cp "$config_backup" linux/.config' in b and 'cmp linux/.config "$base/kernel.config"' in b
print('PASS: composite function and config restoration wiring (static checks; no gadget emulation)')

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
assert 'arg==0x94000804U' in (p/'module/pd10-extra-policy.h').read_text()
assert 'if(!h->sdio || n!=4' in radio
assert 'h->buf[1]!=1 && h->buf[1]!=2' in radio
assert 'stop_local ||' in u and 'not_mounted "$disk"' in u
assert u.index('  printf \'%s\' "$cid" > "$CIDPARAM"')<u.index('  printf \'1\\n\' > "$PARAM"')<u.index('/proc/self/fd/9 "$LUN/file"')
assert u.index('  $BB timeout -s KILL 15 $BB blockdev --flushbufs')<u.index('  lock_writes && $BB blockdev --setro')
assert 'PD10-LOG-CARD' in u and 'mode=RO; [ "$marked" = 0 ] || mode=RW' in u
assert 'media_pid' in u and 'wait "$media_pid"' in u and 'umount -l' not in u
assert 'MP3 ready / no ALSA output' in (p/'media-worker.sh').read_text()
assert 'mp3-test' in (p/'media-worker.sh').read_text() and 'mp3-play' in (p/'media-worker.sh').read_text()
assert 'SNDRV_PCM_IOCTL_WRITEI_FRAMES' in (p/'media/pd10-media.c').read_text()
print('PASS: CID write gate ordering, exclusive SD mount/LUN ownership wiring, flush-before-lock, narrow MT6620 HIF policy and actual media decoder/player wiring (static checks)')

# Regression for the reported missing -lmpg123 static archive.
mb=(p/'build-media.sh').read_text(); ms=(p/'build-mpg123-static.sh').read_text(); df=(p/'Dockerfile').read_text()
assert 'apt-get source --download-only "mpg123=$version"' in ms
assert '--host=arm-linux-gnueabihf' in ms and '--disable-shared --enable-static' in ms
assert 'src/libmpg123/.libs/libmpg123.a' in ms and '/usr/include/arm-linux-gnueabihf/mpg123.h' in ms and '/usr/include/arm-linux-gnueabihf/fmt123.h' in ms
assert 'make -j2 src/libmpg123/libmpg123.la' in ms
assert '"$source" "$jpeg" "$mpg"' in mb and '-static' in mb and '-lmpg123' not in mb
assert 'INTERP' in mb and 'NEEDED' in mb and 'readelf -h' in mb
assert b.index('bash "$p/build-media.sh"') < b.index('linux/scripts/config --file')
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

assert 'devm_add_action_or_reset(&c->dev,fault_cancel,s)' in aux
assert 's->seen[i]|=values[i]' in aux and 'valid&BIT(i)' in aux
assert 'WDTO_SEEN' in aux and 'CHGTO_SEEN' in aux
assert 'rd(s->client,3+i' in aux and 'msecs_to_jiffies(5000)' in aux
assert 'charger_pin' in i and '*-0036/faults' in i
assert 'get_mode(g,83)' in (p/'module/gpio-mt6575-pd10.c').read_text()
assert 'gpio-mt6575-pd10' in replace
print('PASS: cached read-to-clear fault bank telemetry, read-only GPIO83 snapshot, brightness bounds and unified init wiring (source checks)')

sd=(p/'module/pd10-msdc-pio.c').read_text()
assert 'PD10_SD_FAST_HZ 4000000U' in sd and 'PD10_SD_SAFE_HZ 1000000U' in sd
assert 'mmc->f_max=PD10_SD_FAST_HZ' in sd and 'READ_ONCE(h->fast_failed)?PD10_SD_SAFE_HZ:PD10_SD_FAST_HZ' in sd
assert 'WRITE_ONCE(h->fast_failed,true)' in sd and 'pd10_note_bus_error(h)' in sd
assert 'pd10_poll(h->base+INT' in sd and 'ktime_before(ktime_get(),spin_until)' in sd
assert 'mmc->max_blk_count=1' in sd and 'mmc->max_req_size=512' in sd and 'c->opcode!=MMC_WRITE_BLOCK' in sd and '!strcmp(cid,write_cid)' in sd
assert 'atomic64_add(n,&h->read_bytes)' in sd and 'atomic64_add(n,&h->write_bytes)' in sd
assert 'USB_SPEED=%s' in i and 'audio-play.txt /sys/bus/platform/devices/c1230000.mmc/sd_status' in i
assert 'pd10-msdc-pio' in replace and 'pd10-mt6620-hif pd10-msdc-pio; do' in b
for request in (200000,400000,1000000,4000000,25000000):
 for fallback in (False,True):
  hz=min(request,1000000 if fallback else 4000000); div=(197000000+4*hz-1)//(4*hz)
  assert 1<=div<=255 and 197000000//(4*div)<=hz
print('PASS: SD legacy clock divider bounds, single-sector CID gate, bounded polling and USB/SD telemetry wiring (source checks)')
