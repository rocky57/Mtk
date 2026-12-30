#!/usr/bin/env python3
import lzma,sys,os
from pathlib import Path
from prepare import names,replace,extra
w=Path(sys.argv[1]);p=w/'patch-v31.2-unified';base=w/'patch-v30.11/ramdisk'
stripped_dir=Path(os.environ['PD10_STRIPPED_KO_DIR']) if os.environ.get('PD10_STRIPPED_KO_DIR') else None
slim_sgx=os.environ.get('PD10_SGX_RECOVERY_SLIM')=='1'
def ko_bytes(src):
 if stripped_dir:
  cand=stripped_dir/src.name
  if cand.is_file():return cand.read_bytes()
 return src.read_bytes()
def entries(data):
 pos=0
 while data[pos:pos+6] in (b'070701',b'070702'):
  vals=[int(data[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
  size,namesize=vals[6],vals[11];pos+=110
  name=data[pos:pos+namesize-1].decode();pos=(pos+namesize+3)&~3
  if name=='TRAILER!!!':return
  yield name.lstrip('/'),data[pos:pos+size];pos=(pos+size+3)&~3
for f in ([Path(sys.argv[2])] if len(sys.argv)>2 else (w/'linux/usr').glob('initramfs_data.cpio*')):
 data=f.read_bytes()
 if data.startswith(b'\xfd7zXZ\x00'):data=lzma.decompress(data)
 if not data.startswith(b'070701'):continue
 a=dict(entries(data))
 for n in names+extra:
  if n=='pd10-mt6620-hif' and os.environ.get('PD10_WLAN_NATIVE')=='1':
   assert 'lib/pd10/pd10-mt6620-hif.ko' not in a;continue
  src=(p/'module' if n in replace or n in extra else base)/(n+'.ko')
  assert a.get('lib/pd10/'+n+'.ko')==ko_bytes(src),n
 if os.environ.get('PD10_AUDIO_NATIVE')=='1':
  assert a['lib/pd10/pd10-audio-native.ko']==ko_bytes(p/'module/pd10-audio-native.ko')
  assert a['usr/bin/pd10-audio-control']==(p/'pd10-audio-control').read_bytes()
 if os.environ.get('PD10_SGX_PROBE')=='1':
  assert a['lib/pd10/drm.ko']==ko_bytes(w/'linux/drivers/gpu/drm/drm.ko')
  kh=w/'linux/drivers/gpu/drm/drm_kms_helper.ko'
  if kh.is_file():assert a['lib/pd10/drm_kms_helper.ko']==ko_bytes(kh)
  q=w/'linux/drivers/gpu/drm/drm_panel_orientation_quirks.ko'
  if q.is_file():assert a['lib/pd10/drm_panel_orientation_quirks.ko']==ko_bytes(q)
  assert a['bin/pd10-sgx-test']==(p/'pd10-sgx-test').read_bytes()
 else:
  assert 'lib/pd10/drm.ko' not in a and 'lib/pd10/drm_kms_helper.ko' not in a and 'bin/pd10-sgx-test' not in a
 if os.environ.get('PD10_WLAN_NATIVE')=='1':
  assert a['bin/pd10-wmt']==(p/'pd10-wmt').read_bytes()
  assert a['lib/pd10/wlan_mt6620.ko']==ko_bytes(p/'native/wlan_mt6620.ko')
  fw_list=('WIFI_RAM_CODE','WMT.cfg','mt6620_patch_e3_hdr.bin') if slim_sgx else ('WIFI_RAM_CODE','WIFI_RAM_CODE_E6','WMT.cfg','mt6620_patch_e3_hdr.bin','mt6620_patch_e6_hdr.bin')
  for fw in fw_list:
   assert a['lib/firmware/'+fw]==(p/'stock-firmware'/fw).read_bytes()
  if slim_sgx:
   for fw in ('WIFI_RAM_CODE_E6','mt6620_patch_e6_hdr.bin'):
    assert 'lib/firmware/'+fw not in a
  for fw in ('regulatory.db','regulatory.db.p7s'):
   assert a['lib/firmware/'+fw]==(Path('/opt/pd10-wlan-armhf')/fw).read_bytes()
  nv=p/'native/pd10-wifi-nvram.bin'
  if nv.is_file():assert a['lib/firmware/pd10-wifi-nvram.bin']==nv.read_bytes()
  else:assert 'lib/firmware/pd10-wifi-nvram.bin' not in a
 assert a['init']==(p/'init').read_bytes() and a['bin/nano-home']==(p/'nano-home').read_bytes()
 assert a['bin/pd10-usb-storage.sh']==(p/'usb-storage.sh').read_bytes()
 assert a['bin/pd10-media-worker.sh']==(p/'media-worker.sh').read_bytes()
 if slim_sgx:assert 'bin/pd10-media' not in a
 else:assert a['bin/pd10-media']==(p/'pd10-media').read_bytes()
 assert a['bin/nano-net']==(p/'nano-net').read_bytes()
 if (p/'build-tag').is_file():assert a['etc/pd10-build-tag']==(p/'build-tag').read_bytes()
 assert a['etc/ssl/certs/ca-certificates.crt']==Path('/etc/ssl/certs/ca-certificates.crt').read_bytes()
 assert a['bin/pd10-driver-status.sh']==(p/'gpu/pd10-driver-status.sh').read_bytes()
 if os.environ.get('PD10_WLAN_STACK')=='1':
  for name in ('wpa_supplicant','wpa_cli'):
   assert a['bin/'+name]==(Path('/opt/pd10-wlan-armhf')/name).read_bytes(),name
  assert a['etc/pd10-wpa-backends']==Path('/opt/pd10-wlan-armhf/wpa-backends').read_bytes()
  for name in ('wifi-service','dhcp-event'):
   assert a['bin/pd10-'+name+'.sh']==(p/'network'/(name+'.sh')).read_bytes(),name
  print('PASS: actual WPA/DHCP binaries and workers in full rootfs archive; native driver only if explicitly supplied')
 else:
  assert 'bin/wpa_supplicant' not in a
 print('PASS: composite USB worker, exact configured modules, unified PID1 and updated ARM renderer in actual full rootfs archive');break
else:raise SystemExit('Cannot verify built initramfs')
