#!/usr/bin/env python3
"""Offline unit tests for the image-size changes; no target ARM build."""
import importlib.util, lzma, os, struct, subprocess, tempfile
from pathlib import Path
p=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('verify_zimage',p/'verify-zimage.py')
v=importlib.util.module_from_spec(spec);spec.loader.exec_module(v)
with tempfile.TemporaryDirectory() as d:
 t=Path(d);k=t/'linux';usr=k/'usr';boot=k/'arch/arm/boot';comp=boot/'compressed'
 usr.mkdir(parents=True);comp.mkdir(parents=True)
 cpio=b'070701'+b'CPIO-fixture\0'*400
 image=(b'\x00\x00\x00\xea'*1024)+cpio+(b'TabletOS firmware fixture\0'*250)
 for file in ('initramfs_data.cpio','initramfs_inc_data'):(usr/file).write_bytes(cpio)
 (boot/'Image').write_bytes(image)
 # Run the actual XZ helper using the pinned kernel wrapper's arguments.
 for args in ('--lzma2=,dict=32MiB','--lzma2=dict=32MiB'):
  xz=subprocess.run([str(p/'xz-compact.sh'),'--check=crc32','--arm',args],input=image,stdout=subprocess.PIPE,check=True).stdout
  assert lzma.decompress(xz)==image
  assert lzma.LZMADecompressor().decompress(xz)==image
  piggy=xz+struct.pack('<I',len(image));(comp/'piggy_data').write_bytes(piggy)
  zimage=b'fake boot stub'+piggy+b'alignment';(boot/'zImage').write_bytes(zimage)
  assert v.verify(k)==(len(cpio),len(image),len(zimage))
  # Reject corrupted final payload, trailer, raw CPIO and embedding.
  for f,bad in [(comp/'piggy_data',piggy[:-4]+struct.pack('<I',0)),(boot/'zImage',b'missing'),(usr/'initramfs_inc_data',b'wrong'),(boot/'Image',image+b'bad')]:
   old=f.read_bytes();f.write_bytes(bad)
   try:
    try:v.verify(k)
    except (ValueError,lzma.LZMAError):pass
    else:raise AssertionError(f'accepted corrupt {f}')
   finally:f.write_bytes(old)
 # Non-kernel invocation must remain a functional ordinary xz command.
 xz=subprocess.run([str(p/'xz-compact.sh'),'--check=crc32','--lzma2=dict=1MiB'],input=image,stdout=subprocess.PIPE,check=True).stdout
 assert lzma.decompress(xz)==image
 print('PASS: real XZ helper, both kernel-wrapper argument variants, normal fallback, roundtrip and zImage byte-integrity rejection (synthetic images)')
 # Exercise exact packer command interface and errors with a controlled stub.
 packer=t/'pack-v22.py';packer.write_text('''import os,sys\nfrom pathlib import Path\nmode=os.environ['PACK_TEST_MODE'];out=Path(sys.argv[4])\nif mode=='overflow':\n out.write_bytes(b'partial');raise ValueError('recovery partition 6 MiB overflow')\nif mode=='bad':\n out.write_bytes(b'partial');raise ValueError('invalid boot header')\nif mode=='missing':sys.exit(0)\nwith out.open('wb') as f:f.truncate(6291457 if mode=='oversize' else 6291456 if mode=='exact' else 4194304)\n''')
 base=t/'base';base.write_bytes(b'base');dtb=t/'dtb';dtb.write_bytes(b'dtb');output=t/'recovery.img';report=t/'report.txt';z=boot/'zImage'
 for mode,status,size in [('fit',0,4194304),('exact',0,6291456),('overflow',42,0),('bad',1,0),('missing',1,0),('oversize',1,0)]:
  output.write_bytes(b'old output')
  r=subprocess.run(['bash','-c','source "$1"; pd10_pack_recovery "$2" "$3" "$4" "$5" "$6" "$7" test','test',str(p/'recovery.sh'),str(packer),str(base),str(z),str(dtb),str(output),str(report)],env={**os.environ,'PACK_TEST_MODE':mode},capture_output=True,text=True)
  assert r.returncode==status,(mode,r.returncode,r.stdout,r.stderr)
  if size:assert output.stat().st_size==size
  else:assert not output.exists(),mode
 assert 'free=0 bytes' in report.read_text()
 print('PASS: mocked original packer exact 6 MiB boundary, overflow-only retry and fail-closed output handling')
