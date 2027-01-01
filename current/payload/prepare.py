#!/usr/bin/env python3
import hashlib,sys,os
from pathlib import Path
p=Path(__file__).resolve().parent
names=['clk-mt6575-pd10','gpio-mt6575-pd10','i2c-mt6575-pd10','regulator-mt6329-pd10','pd10-msdc-pio','pd10-mt6575-display','pd10-mt6575-eint','pd10-gt827','pd10-mt6575-usb-phy']
replace={'pd10-mt6575-display','clk-mt6575-pd10','pd10-gt827','i2c-mt6575-pd10','pd10-msdc-pio','regulator-mt6329-pd10'}
extra=['pd10-extra-mmc','pd10-camera-id','pd10-audio-diag','pd10-aux-i2c','pd10-mt6620-hif','pd10-watchdog','pd10-auxadc','pd10-keypad','pd10-sgx-probe','pd10-vcodec-drv']
target='/work/patch-v31.2-unified'
old='/work/patch-v30.11'
def require(v,msg):
 if not v:raise SystemExit(msg)
def sha(f):return hashlib.sha256(f.read_bytes()).hexdigest()
def prepare(w,network=False,native_audio=False,native_wlan=False,sgx_drm=False,slim_sgx_recovery=False,mesa_stack=False,mesa_root='/opt/pd10-mesa-armhf'):
 for f in (p/'fixture').iterdir():
  path=w/('patch-v30.11' if f.name=='init' else 'linux/drivers/clk/mediatek' if f.name=='clk-mt6575-pd10.c' else 'linux/drivers/input/touchscreen' if f.name=='pd10-gt827.c' else 'linux/drivers/i2c/busses' if f.name=='i2c-mt6575-pd10.c' else 'linux/arch/arm/boot/dts')/f.name
  require(path.is_file() and sha(path)==sha(f),'Expected exact v30.11 source: '+str(path))
 orig=(w/'rootfs.list').read_text()
 require(orig.count('file /lib/pd10/')==len(names),'Unexpected original modules')
 edits={f'file /init {old}/init 0755 0 0':f'file /init {target}/init 0755 0 0',f'file /bin/nano-home {old}/ramdisk/nano-home 0755 0 0':f'file /bin/nano-home {target}/nano-home 0755 0 0'}
 for n in names:
  a=f'file /lib/pd10/{n}.ko {old}/ramdisk/{n}.ko 0644 0 0'
  require(orig.count(a)==1,'Missing original module: '+n)
  if n in replace and (sgx_drm or n!='pd10-mt6575-display'):edits[a]=f'file /lib/pd10/{n}.ko {target}/module/{n}.ko 0644 0 0'
 for a,b in edits.items():
  require(orig.count(a)==1,'Unexpected rootfs entry: '+a);orig=orig.replace(a,b)
 media_entry='' if slim_sgx_recovery else f'file /bin/pd10-media {target}/pd10-media 0755 0 0\n'
 result=orig.rstrip('\n')+'\n'+f'file /bin/pd10-usb-storage.sh {target}/usb-storage.sh 0755 0 0\nfile /bin/pd10-media-worker.sh {target}/media-worker.sh 0755 0 0\n'+media_entry+''.join(f'file /lib/pd10/{n}.ko {target}/module/{n}.ko 0644 0 0\n' for n in extra)
 for d in ('/etc','/etc/ssl','/etc/ssl/certs'):
  if not any(x.startswith('dir '+d+' ') for x in result.splitlines()):result+=f'dir {d} 0755 0 0\n'
 require(not any(len(x.split())>1 and x.split()[1] in ('/bin/nano-net','/etc/ssl/certs/ca-certificates.crt','/etc/pd10-runtime-version','/etc/pd10-build-tag') for x in result.splitlines()),'Duplicate Nano runtime rootfs entry')
 result+=f'file /bin/nano-net {target}/nano-net 0755 0 0\nfile /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt 0644 0 0\n'
 result+=f'file /etc/pd10-runtime-version {p}/runtime-version 0444 0 0\n'
 if (p/'build-tag').is_file():result+=f'file /etc/pd10-build-tag {target}/build-tag 0444 0 0\n'
 result+=f'file /etc/pd10-test.mp3 {p}/media/test-tone.mp3 0444 0 0\n'
 result+=f'file /bin/pd10-driver-status.sh {target}/gpu/pd10-driver-status.sh 0755 0 0\n'
 if native_audio:
  result+=f'file /lib/pd10/pd10-audio-native.ko {target}/module/pd10-audio-native.ko 0644 0 0\n'
  for d in ('/usr','/usr/bin'):
   existing=[line.split() for line in result.splitlines() if len(line.split())>1 and line.split()[1]==d]
   require(not existing or len(existing)==1 and existing[0][0]=='dir','Unexpected audio control parent '+d)
   if not existing:result+=f'dir {d} 0755 0 0\n'
  require(not any(len(line.split())>1 and line.split()[1]=='/usr/bin/pd10-audio-control' for line in result.splitlines()),'Duplicate audio control client')
  result+=f'file /usr/bin/pd10-audio-control {target}/pd10-audio-control 0755 0 0\n'
 if native_wlan:
  result+=f'file /bin/pd10-wmt {target}/pd10-wmt 0755 0 0\n'
  require(network,'Native WLAN requires userspace stack')
  result=result.replace(f'file /lib/pd10/pd10-mt6620-hif.ko {target}/module/pd10-mt6620-hif.ko 0644 0 0\n','')
  result+=f'file /lib/pd10/wlan_mt6620.ko {target}/native/wlan_mt6620.ko 0644 0 0\n'
  # This is the original recovered firmware. A native vendor driver must
  # use request_firmware() and the ROM image appropriate for PD10 ECO2.
  if not any(x.startswith('dir /lib/firmware ') for x in result.splitlines()):result+='dir /lib/firmware 0755 0 0\n'
  fw_list=('WIFI_RAM_CODE','WMT.cfg','mt6620_patch_e3_hdr.bin') if slim_sgx_recovery else ('WIFI_RAM_CODE','WIFI_RAM_CODE_E6','WMT.cfg','mt6620_patch_e3_hdr.bin','mt6620_patch_e6_hdr.bin')
  for fw in fw_list:
   result+=f'file /lib/firmware/{fw} {target}/stock-firmware/{fw} 0644 0 0\n'
  for fw in ('regulatory.db','regulatory.db.p7s'):
   result+=f'file /lib/firmware/{fw} /opt/pd10-wlan-armhf/{fw} 0644 0 0\n'
  if (p/'native/pd10-wifi-nvram.bin').is_file():result+=f'file /lib/firmware/pd10-wifi-nvram.bin {target}/native/pd10-wifi-nvram.bin 0400 0 0\n'
 mfv_fw=p/'native/pd10-mfv-h264.bin'
 if not slim_sgx_recovery and mfv_fw.is_file():
  require(sha(mfv_fw)=='18d72cd9848301e6fe3f547953aad36a057870b1d82d610aeb47de899f295c39','Unexpected PD10 MFV firmware')
  if not any(x.startswith('dir /lib/firmware ') for x in result.splitlines()):result+='dir /lib/firmware 0755 0 0\n'
  result+=f'file /lib/firmware/{mfv_fw.name} {target}/native/{mfv_fw.name} 0400 0 0\n'
 if network:
  # /etc exists in the base RAM root; avoid duplicate directory entries.
  if not any(x.startswith('dir /etc ') for x in result.splitlines()):result+='dir /etc 0755 0 0\n'
  entries={'/bin/wpa_supplicant':('/opt/pd10-wlan-armhf/wpa_supplicant','0755'),'/bin/wpa_cli':('/opt/pd10-wlan-armhf/wpa_cli','0755'),'/etc/pd10-wpa-backends':('/opt/pd10-wlan-armhf/wpa-backends','0644'),'/bin/pd10-wifi-service.sh':(target+'/network/wifi-service.sh','0755'),'/bin/pd10-dhcp-event.sh':(target+'/network/dhcp-event.sh','0755')}
  for dst,(src,mode) in entries.items():
   require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate network entry '+dst)
   result+=f'file {dst} {src} {mode} 0 0\n'
 if sgx_drm:
  drm_mods=('drivers/gpu/drm/drm_panel_orientation_quirks.ko','drivers/gpu/drm/drm.ko','drivers/gpu/drm/drm_kms_helper.ko')
  for rel in drm_mods:
   if (w/'linux'/rel).is_file():
    dst='/lib/pd10/'+Path(rel).name
    require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate DRM entry '+dst)
    result+=f'file {dst} /work/linux/{rel} 0644 0 0\n'
  dst='/bin/pd10-sgx-test'
  require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate SGX test entry '+dst)
  result+=f'file {dst} {target}/pd10-sgx-test 0755 0 0\n'
 if not slim_sgx_recovery and (p/'pd10-vcodec-ctl').is_file():
  dst='/bin/pd10-vcodec-ctl'
  require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate VCODEC ctl entry '+dst)
  result+=f'file {dst} {target}/pd10-vcodec-ctl 0755 0 0\n'
 if not slim_sgx_recovery and (p/'pd10-video').is_file():
  dst='/bin/pd10-video'
  require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate PD10 video entry '+dst)
  result+=f'file {dst} {target}/pd10-video 0755 0 0\n'
 if not slim_sgx_recovery and (p/'fsck.fat').is_file():
  dst='/bin/fsck.fat'
  require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate fsck.fat entry '+dst)
  result+=f'file {dst} {target}/fsck.fat 0755 0 0\n'
 if mesa_stack:
  require(not slim_sgx_recovery,'Mesa runtime must never be packaged into 6 MiB Recovery image')
  mroot=Path(mesa_root)/'lib'
  if mroot.is_dir():
   if not any(x.startswith('dir /lib/pd10-mesa ') for x in result.splitlines()):
    result+='dir /lib/pd10-mesa 0755 0 0\n'
   for so in sorted(mroot.iterdir()):
    if not so.is_file(): continue
    if so.name=='ld-linux-armhf.so.3':
     dst='/lib/ld-linux-armhf.so.3'
     mode='0755'
    else:
     dst='/lib/pd10-mesa/'+so.name
     mode='0644'
    require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate Mesa entry '+dst)
    result+=f'file {dst} {so} {mode} 0 0\n'
  for mbin in ('pd10-mesa-smoke',):
   if (p/mbin).is_file():
    dst='/bin/'+mbin
    require(not any(len(x.split())>1 and x.split()[1]==dst for x in result.splitlines()),'Duplicate Mesa entry '+dst)
    result+=f'file {dst} {target}/{mbin} 0755 0 0\n'
 return result
if __name__=='__main__':print(prepare(Path(sys.argv[1]),os.environ.get('PD10_WLAN_STACK')=='1',os.environ.get('PD10_AUDIO_NATIVE')=='1',os.environ.get('PD10_WLAN_NATIVE')=='1',os.environ.get('PD10_SGX_PROBE')=='1',os.environ.get('PD10_SGX_RECOVERY_SLIM')=='1',os.environ.get('PD10_MESA_STACK')=='1'),end='')
