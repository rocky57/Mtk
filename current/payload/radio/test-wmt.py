#!/usr/bin/env python3
"""PTY hardware-protocol emulator. No hardware results are inferred."""
import os,pty,select,struct,subprocess,tempfile,time
from pathlib import Path
p=Path(__file__).resolve().parent.parent
firmware=Path(os.environ.get('PD10_TEST_FIRMWARE',str(p/'stock-firmware')))

def crc(b):
 c=0
 for v in b:
  c^=v
  for _ in range(8):c=(c>>1)^(0xa001 if c&1 else 0)
 return c

def emulate(exe,rev,case):
 service=case in ('serve','serve-no-vhci');mode='serve-bt' if case=='serve-no-vhci' else 'serve' if service else 'init-bt-test'
 tmp=tempfile.TemporaryDirectory();ready=Path(tmp.name)/'wmt-ready'
 master,slave=pty.openpty();proc=subprocess.Popen([exe,mode,os.ttyname(slave),str(firmware),*([str(ready)] if service else [])],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 full=False;seq=0;hostseq=0;commands=0;patches=[];booted=False;coex=[];info_sent=False
 def rd(n):
  b=b'';end=time.monotonic()+4
  while len(b)<n:
   assert select.select([master],[],[],max(0,end-time.monotonic()))[0],('timeout',case,n,len(b))
   b+=os.read(master,n-len(b))
  return b
 def tx(data,task=4,corrupt=False):
  nonlocal seq
  h=bytes([0x80|((seq<<3)|hostseq if full else 0),(task<<4)|(len(data)>>8),len(data)&255]);h+=bytes([sum(h)&255 if full else 0]);c=crc(data) if full else 0
  b=h+data+struct.pack('<H',c^int(corrupt))
  # Split header, data, and checksum to exercise exact UART reads.
  for i in range(0,len(b),3):os.write(master,b[i:i+3])
  if full and not corrupt:
   ack=rd(4);assert ack==bytes([0x80|seq,0,0,0x80|seq]),ack;seq=(seq+1)&7
 def tx_info():
  # Vendor FW_MSG is outside STP sequence accounting and has no CRC.
  wire=bytes([0xa9,0x60,6,0])+b'status'+b'\x12\x34'
  for i in range(0,len(wire),3):os.write(master,wire[i:i+3])
 try:
  while True:
   x=rd(1)
   if x==b'\xff':tx(bytes([2,3,2,0,0,3]));continue
   h=x+rd(3);n=((h[1]&15)<<8)|h[2];task=h[1]>>4;assert n>0
   b=rd(n);c=rd(2);commands+=1
   if full:
    assert h[0]==0x80|(hostseq<<3)|((seq-1)&7),h
    assert h[3]==sum(h[:3])&255 and c==struct.pack('<H',crc(b))
    if not info_sent:tx_info();info_sent=True
   else:assert h[0]==0x80 and h[3]==0 and c==b'\0\0'
   if task==0:
    assert full and b==bytes([1,3,12,0]);tx(bytes([4,14,4,1,3,12,0]),task=0);hostseq=(hostseq+1)&7;continue
   assert task==4 and b[0]==1 and int.from_bytes(b[2:4],'little')==len(b)-4,b[:20]
   op=b[1]
   if op==8:
    assert b[:8]==bytes([1,8,16,0,2,1,0,1]) and b[16:]==struct.pack('<I',0xffff)
    a=int.from_bytes(b[8:12],'little');v={0x80000008:0x1234 if case=='wrong-chip' else 0x6620,0x80000000:rev,0x80000004:0x8a10 if rev==0x8a11 else 0x101}[a]
    tx(bytes([2,8,12,0,0,0,0,1])+struct.pack('<II',a,v))
    if case=='wrong-chip' or (case=='wrong-rev' and a==0x80000004):break
    continue
   if op==1:
    patches.append((b[4],b[5:]));tx(bytes([2,1,1,0,1 if case=='patch-nack' else 0]))
    if case=='patch-nack':break
    continue
   if op==7:
    assert b==bytes([1,7,1,0,4]);assert [a for a,_ in patches]==[1]+[2]*(len(patches)-2)+[3]
    f=firmware/('mt6620_patch_e3_hdr.bin' if rev in (0x8a10,0x8a11) else 'mt6620_patch_e6_hdr.bin');assert b''.join(c for _,c in patches)==f.read_bytes()[28:]
    assert all(len(c)==1000 for _,c in patches[:-1]);booted=True;tx(bytes([2,7,1,0,0]));continue
   if op==0x10:
    coex.append(b);assert booted and b[4]==len(coex);tx(bytes([2,0x10,1,0,0]));continue
   if op==4:
    if b[4]==2:e=bytes([2,4,6,0,0,2,0,0xc2,1,0])
    elif b[4]==4:e=bytes([2,4,6,0,0,4])+ (bytes([0xdf,0x0e,0x68,1]) if full else bytes([0x11,0,0,0]))
    elif b[4]==1:assert b==bytes([1,4,5,0,1,0,0xc2,1,0]);e=bytes([2,4,2,0,0,1])
    elif b[4]==3:
     assert booted and len(coex)==5 and b==bytes([1,4,5,0,3,0xdf,0x0e,0x68,1]);tx(bytes([2,4,2,0,0,3]));full=True;continue
    else:raise AssertionError(b)
    corrupt=case=='bad-crc' and full;tx(e,corrupt=corrupt)
    if corrupt:break
   elif op==6:
    assert full and b in (bytes([1,6,2,0,0,1]),bytes([1,6,2,0,0,0]));tx(bytes([2,6,1,0,0]))
    if b[5]==0:break
   else:raise AssertionError(b)
   if full:hostseq=(hostseq+1)&7
   if service and full and op==4 and b[4]==2:
    end=time.monotonic()+3
    while not ready.exists():
     assert proc.poll() is None and time.monotonic()<end,'serve ready deadline'
     time.sleep(.005)
    assert f'pid={proc.pid} hw={rev:04x} bluetooth=' in ready.read_text()
    if case=='serve-no-vhci':assert 'bluetooth=unavailable' in ready.read_text()
    else:assert 'bluetooth=disabled' in ready.read_text()
    # INFO neither ACKs our prior TX nor consumes RX sequence; the following
    # ordinary WMT event must use unchanged sequence accounting.
    tx_info();hostseq=(hostseq+7)&7;tx(b'status',task=4)
    proc.terminate();break
  out,err=proc.communicate(timeout=5)
  if case=='ok' or service:
   assert proc.returncode==0 and 'WMT READY' in out,(out,err)
   if not service:assert 'BT HCI Reset ACK' in out
   else:assert not ready.exists()
   assert len(patches)==(43 if rev in (0x8a10,0x8a11) else 40)
  else:
   assert proc.returncode!=0 and 'WMT FAIL' in err and 'WMT READY' not in out,(out,err)
   if case in ('wrong-chip','wrong-rev'):assert not patches
  print('PASS: WMT PTY',hex(rev),case,'commands',commands)
 finally:
  if proc.poll() is None:proc.kill();proc.communicate()
  os.close(slave);os.close(master)
  tmp.cleanup()

def emulate_gps_probe(exe,td):
 gps_out=Path(td)/'gps-probe.txt';ready=Path(td)/'gps-ready'
 master,slave=pty.openpty()
 proc=subprocess.Popen([exe,'serve',os.ttyname(slave),str(firmware),str(ready)],env={**os.environ,'PD10_GPS_PROBE':str(gps_out)},stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
 try:
  full=False;seq=0;hostseq=0;reg_writes=[];pmtk=[];m1_short=False
  def rd(n):
   b=b'';end=time.monotonic()+6
   while len(b)<n:
    assert select.select([master],[],[],max(0,end-time.monotonic()))[0],('gps-timeout',n,len(b))
    b+=os.read(master,n-len(b))
   return b
  def tx(data,task=4):
   nonlocal seq
   h=bytes([0x80|((seq<<3)|hostseq if full else 0),(task<<4)|(len(data)>>8),len(data)&255]);h+=bytes([sum(h)&255 if full else 0]);c=crc(data) if full else 0
   os.write(master,h+data+struct.pack('<H',c))
   if full:
    ack=rd(4);assert ack==bytes([0x80|seq,0,0,0x80|seq]),ack;seq=(seq+1)&7
  deadline=time.monotonic()+25
  while not gps_out.exists():
   assert proc.poll() is None and time.monotonic()<deadline,'gps-probe deadline'
   if not select.select([master],[],[],0.05)[0]:continue
   x=rd(1)
   if x==b'\xff':tx(bytes([2,3,2,0,0,3]));continue
   h=x+rd(3);n=((h[1]&15)<<8)|h[2];task=h[1]>>4;b=rd(n);c=rd(2)
   if full:
    assert h[0]==0x80|(hostseq<<3)|((seq-1)&7),(h,hostseq,seq)
    assert h[3]==sum(h[:3])&255 and c==struct.pack('<H',crc(b))
   if task==2:
    pmtk.append(b);tx(b'$PMTK705,AXN_2.10*35\r\n',task=2);hostseq=(hostseq+1)&7;continue
   op=b[1]
   if op==8 and b[4]==2:
    a=int.from_bytes(b[8:12],'little');v={0x80000008:0x6620,0x80000000:0x8a11,0x80000004:0x8a10,0x80050110:0x4434}[a]
    tx(bytes([2,8,12,0,0,0,0,1])+struct.pack('<II',a,v))
   elif op==8 and b[4]==1:
    assert b[:8]==bytes([1,8,16,0,1,1,0,1]),b
    reg_writes.append((int.from_bytes(b[8:12],'little'),int.from_bytes(b[12:16],'little'),int.from_bytes(b[16:20],'little')))
    tx(bytes([2,8,4,0,0,0,0,1]))
   elif op==1:tx(bytes([2,1,1,0,0]))
   elif op==7:tx(bytes([2,7,1,0,0]))
   elif op==0x10:tx(bytes([2,0x10,1,0,0]))
   elif op==4:
    if b[4]==2:tx(bytes([2,4,6,0,0,2,0,0xc2,1,0]))
    elif b[4]==4:tx(bytes([2,4,6,0,0,4])+(bytes([0xdf,0x0e,0x68,1]) if full else bytes([0x11,0,0,0])))
    elif b[4]==1:tx(bytes([2,4,2,0,0,1]))
    elif b[4]==3:tx(bytes([2,4,2,0,0,3]));full=True;continue
   elif op==6:
    assert b[:5]==bytes([1,6,2,0,2]),b
    if b[5]==1 and not m1_short:m1_short=True;tx(bytes([2,6,0]))
    else:tx(bytes([2,6,1,0,0]))
   else:raise AssertionError(b)
   if full:hostseq=(hostseq+1)&7
  # Ordinary runtime STP frame after matrix must still have synchronized seq.
  hostseq=(hostseq+7)&7;tx(b'status',task=4)
  proc.terminate();out,err=proc.communicate(timeout=5)
  assert proc.returncode==0,(out,err)
  report=gps_out.read_text()
  assert 'NAME=M0_READ_HW r_hw=0 reg_hw=0x8a11 r_sync=0 reg_sync=0x4434' in report,report
  assert 'NAME=M1_LONG_LISTEN wr=0 func_on=-1' in report and 'err=on:len/' in report,report
  assert 'NAME=M2_SYNC_PMTK wr=0 func_on=0 tx_rc=0 rx_frames=2' in report and 'tmask=0x4' in report,report
  assert 'NAME=M3_DSP_BIN_PING wr=0 func_on=0 tx_rc=0 rx_frames=2' in report and '$PMTK705' in report,report
  assert (0x80050110,0x4000,0x7000) in reg_writes and (0x80050110,0x3000,0x7000) in reg_writes,reg_writes
  assert pmtk==[b'$PMTK605*31\r\n',b'$PMTK817,0*20\r\n',bytes([4,0x24,9,0,1,0,0,9,13,10]),b'$PMTK000*32\r\n'],pmtk
  print('PASS: WMT GPS probe matrix cmd[4]=1, orig_sync restore, task=2 RX, and txseq recovery')
 finally:
  if proc.poll() is None:proc.kill();proc.communicate()
  os.close(slave);os.close(master)

with tempfile.TemporaryDirectory() as td:
 exe=str(Path(td)/'wmt');subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p/'radio/pd10-wmt.c'),'-o',exe],check=True)
 assert crc(b'123456789')==0xbb3d
 for rev,case in [(0x8a10,'ok'),(0x8a11,'ok'),(0x8a30,'ok'),(0x8a10,'wrong-chip'),(0x8a00,'wrong-rev'),(0x8a10,'patch-nack'),(0x8a30,'bad-crc')]:emulate(exe,rev,case)
 emulate(exe,0x8a11,'serve')
 if not Path('/dev/vhci').exists():emulate(exe,0x8a11,'serve-no-vhci')
 else:print('SKIP: absence-of-VHCI test; this host has a real /dev/vhci (not touched)')
 bp=subprocess.run([exe,'bt-probe'],capture_output=True,text=True,check=True)
 assert 'BT_IOCTL' in bp.stdout,bp.stdout
 emulate_gps_probe(exe,td)
