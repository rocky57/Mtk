#!/usr/bin/env python3
import hashlib, importlib.util, os, shutil, stat, struct, subprocess, tempfile
from pathlib import Path
p=Path(__file__).resolve().parent

def mod(name):
 s=importlib.util.spec_from_file_location(name,p/(name+'.py'));m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
m=mod('make-system');boot=mod('pack-normal')

def record(name,body=b'',mode=stat.S_IFREG|0o644,ino=1,nlink=1,uid=0,gid=0):
 name=name.encode()+b'\0';vals=(ino,mode,uid,gid,nlink,0,len(body),0,0,0,0,len(name),0)
 data=b'070701'+b''.join(f'{v:08x}'.encode() for v in vals)+name
 data+=b'\0'*(-len(data)%4)+body;return data+b'\0'*(-len(data)%4)

def archive(items):return b''.join(items)+record('TRAILER!!!',mode=0)

def expect_bad(fn):
 try:fn()
 except (ValueError,AssertionError):return
 raise AssertionError('unsafe/malformed input accepted')

with tempfile.TemporaryDirectory() as d:
 t=Path(d)
 # Compile and actually execute the new userspace helper, not the ARM binary.
 subprocess.run(['cc','-Wall','-Wextra','-Werror','-O2',str(p/'stage.c'),'-o',str(t/'stage')],check=True)
 subprocess.run([str(t/'stage'),'self-test'],check=True)
 assert subprocess.run([str(t/'stage'),'switch'],capture_output=True).returncode!=0
 assert subprocess.run([str(t/'stage'),'attach',str(t/'stage')],capture_output=True).returncode!=0
 # Construct a complete, small newc fixture containing directories, a virtual
 # device, regular files, symlinks, and Linux-style hardlinks (data in last).
 files=['init','bin/busybox','bin/nano-home','bin/pd10-media','bin/wpa_supplicant','lib/pd10/wlan_mt6620.ko']
 rows=[record(n,n.encode(),stat.S_IFREG|0o755,ino=i+1) for i,n in enumerate(files)]
 rows+=[record('bin/sh',b'busybox',stat.S_IFLNK|0o777,ino=50),record('dev/null',mode=stat.S_IFCHR|0o666,ino=51),record('lib/hard1',ino=52,nlink=2),record('lib/hard2',b'payload',ino=52,nlink=2),record('proc',mode=stat.S_IFDIR|0o555,ino=53)]
 data=archive(rows);marker=hashlib.sha256(data).hexdigest();entries=m.expected_tree(data,marker)
 assert 'dev/null' not in entries and entries['lib/hard1'][1]==b'payload'
 root=t/'root';root.mkdir();m.materialize(entries,root);m.verify_tree(entries,root)
 for extra in [record('../escape',b'x'),record('bin/sh/child',b'x'),record('etc/x',uid=2),record('etc/device',mode=stat.S_IFCHR|0o600),record('init',b'duplicate')]:expect_bad(lambda extra=extra:m.parse_cpio(archive(rows+[extra])))
 expect_bad(lambda:m.parse_cpio(data[:-5]));expect_bad(lambda:m.parse_cpio(data+b'X'))
 (root/'init').write_bytes(b'wrong');expect_bad(lambda:m.verify_tree(entries,root))
 print('PASS: newc parser, full tree, modes, symlinks, hardlinks, /dev policy and corrupt/path traversal rejection')
 # Exercise exact 512 MiB partition bound using sparse regular files only.
 sb=bytearray(96);sb[:4]=b'hsqs';struct.pack_into('<H',sb,20,1);struct.pack_into('<HH',sb,28,4,0);struct.pack_into('<Q',sb,40,96)
 image=t/'super.img';image.write_bytes(sb)
 with image.open('r+b') as f:f.truncate(m.CAP)
 assert m.check_squashfs(image)==m.CAP
 with image.open('r+b') as f:f.truncate(m.CAP+512)
 expect_bad(lambda:m.check_squashfs(image));image.unlink()
 assert m.OFFSET==96032*512 and m.CAP==1048576*512
 print('PASS: real stock sector offsets and maximum raw SYSTEM length')
 # Synthetic boot image: real packer integration separately exercised against
 # the actual recovered base-v05.img during development.
 k=bytearray(1024);r=bytearray(1024)
 for x,name in ((k,b'KERNEL'),(r,b'RECOVERY')):
  x[:4]=bytes.fromhex('88168858');struct.pack_into('<I',x,4,len(x)-512);x[8:8+len(name)]=name
 hdr=bytearray(2048);hdr[:8]=b'ANDROID!';struct.pack_into('<10I',hdr,8,len(k),0x10008000,len(r),0x11000000,0,0x10f00000,0x10000100,2048,0,0)
 hdr[576:596]=hashlib.sha1(k+struct.pack('<I',len(k))+r+struct.pack('<I',len(r))+struct.pack('<I',0)).digest()
 rec=bytes(hdr)+bytes(k).ljust(2048,b'\0')+bytes(r).ljust(2048,b'\0');normal=boot.rename_ramdisk(rec,b'RECOVERY',b'ROOTFS')
 assert normal[4096+8:4096+14]==b'ROOTFS' and boot.rename_ramdisk(normal,b'ROOTFS',b'RECOVERY')==rec
 expect_bad(lambda:boot.rename_ramdisk(rec,b'ROOTFS',b'RECOVERY'));expect_bad(lambda:boot.rename_ramdisk(rec[:576]+b'0'*20+rec[596:],b'RECOVERY',b'ROOTFS'))
 print('PASS: normal MTK boot header conversion and exact SHA1 verification')
 if shutil.which('mksquashfs') and shutil.which('unsquashfs'):
  candidate=t/'candidate';candidate.mkdir();(candidate/'system-rootfs.cpio').write_bytes(data);(candidate/'system-id.txt').write_text(marker+'\n');(candidate/m.BOOT).write_bytes(normal)
  m.pack(candidate);assert (candidate/m.SYSTEM).is_file();assert '0x02EE4000' in (candidate/'FLASH-LAYOUT.tsv').read_text()
  (candidate/'system-id.txt').write_text('0'*64+'\n');expect_bad(lambda:m.pack(candidate))
 else:print('SKIP: mksquashfs/unsquashfs not installed; real full filesystem creation and extraction are mandatory in the normal Manjaro build')
 i=(p/'init').read_text();main=(p.parent/'init').read_text();b=(p.parent/'rebuild.sh').read_text()
 assert 'c1220000.mmc' in i and '7606528|7634944' in i and 'M4G1FB' in i and 'blockdev --setro' in i and 'mount -t squashfs -o ro' in i
 assert 'cmp /pd10-lower/etc/pd10-system-id /pd10-system-id' in i and 'mount -t overlay' in i and 'exec /bin/pd10-stage switch' in i
 assert 'PD10_EMMC_BOOT' in main and 'already loaded by stage0' in main and '[ ! -d /sys/module/pd10_extra_mmc ]' in main
 assert b.index('gen_init_cpio "$p/unified-rootfs.list"')<b.index('cp "$p/emmc/stage0.list" rootfs.list')<b.index('verify-stage0.py')<b.index('pd10_pack_recovery "$p/emmc/pack-normal.py"')
 assert all(o in b for o in ('BLK_DEV_LOOP','SQUASHFS','SQUASHFS_ZLIB','OVERLAY_FS','TMPFS_XATTR'))
 print('PASS: boot/rootfs ordering, card selection and read-only wiring (source checks)')
