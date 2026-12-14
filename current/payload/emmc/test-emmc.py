#!/usr/bin/env python3
import argparse, errno, hashlib, importlib.util, os, shutil, stat, struct, subprocess, tempfile
from pathlib import Path
p=Path(__file__).resolve().parent

def mod(name):
 s=importlib.util.spec_from_file_location(name,p/(name+'.py'));m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
m=mod('make-system');boot=mod('pack-normal')
args_parser=argparse.ArgumentParser(description='PD10 eMMC host regression gates')
args_parser.add_argument('--portable-host', action='store_true', help='Allow a host without hardlinks; actual filesystem packaging remains mandatory in Linux CI')
args=args_parser.parse_args()
ci=os.environ.get('GITHUB_ACTIONS','').lower()=='true'
if ci and args.portable_host:
 raise SystemExit('FAIL: portable host mode is forbidden in GitHub Actions')

def hardlink_capability(root):
 # Probe in the actual test filesystem. Only an explicit portable host
 # may defer a known OS/filesystem limitation, never a production bug.
 link=getattr(os,'link',None)
 if link is None:return False,'Python os.link unavailable'
 a=root/'hardlink-probe-source';b=root/'hardlink-probe-target'
 a.write_bytes(b'pd10 hardlink probe')
 try:
  link(a,b)
  if not os.path.samestat(a.stat(),b.stat()):
   raise RuntimeError('hardlink probe did not create an identical inode')
  return True,''
 except OSError as e:
  if e.errno not in (errno.EACCES,errno.EPERM,errno.ENOSYS,errno.EOPNOTSUPP):raise
  return False,str(e)
 finally:
  b.unlink(missing_ok=True);a.unlink(missing_ok=True)

def must_reject_copy(entries,root):
 # Deliberately create a WRONG tree with independent files. This is a
 # negative fixture only; the production builder remains unchanged.
 copied={n:(mode,body,None) for n,(mode,body,key) in entries.items()}
 root.mkdir();m.materialize(copied,root);m.verify_tree(copied,root)
 try:m.verify_tree(entries,root)
 except ValueError as e:
  if 'hard link mismatch' not in str(e):raise
 else:raise AssertionError('distinct inodes incorrectly accepted as hardlinks')
 print('PASS: strict verifier rejects copied files in place of hardlinks')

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
 subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror',str(p/'test-layout.c'),'-o',str(t/'layout')],check=True)
 subprocess.run([str(t/'layout')],check=True)
 subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror',str(p/'test-stage-layout.c'),'-o',str(t/'stage-layout')],check=True)
 subprocess.run([str(t/'stage-layout')],check=True)
 assert subprocess.run([str(t/'stage'),'switch'],capture_output=True).returncode!=0
 assert subprocess.run([str(t/'stage'),'attach',str(t/'stage')],capture_output=True).returncode!=0
 # Construct a complete, small newc fixture containing directories, a virtual
 # device, regular files, symlinks, and Linux-style hardlinks (data in last).
 files=['init','bin/busybox','bin/nano-home','bin/pd10-media','bin/wpa_supplicant','lib/pd10/wlan_mt6620.ko']
 rows=[record(n,n.encode(),stat.S_IFREG|0o755,ino=i+1) for i,n in enumerate(files)]
 rows+=[record('bin/sh',b'busybox\0',stat.S_IFLNK|0o777,ino=50),record('bin/ash',b'busybox',stat.S_IFLNK|0o777,ino=54),record('dev/null',mode=stat.S_IFCHR|0o666,ino=51),record('lib/hard1',ino=52,nlink=2),record('lib/hard2',b'payload',ino=52,nlink=2),record('proc',mode=stat.S_IFDIR|0o555,ino=53)]
 data=archive(rows);marker=hashlib.sha256(data).hexdigest();entries=m.expected_tree(data,marker)
 assert 'dev/null' not in entries and entries['lib/hard1'][1]==b'payload'
 assert entries['lib/hard1'][1:]==entries['lib/hard2'][1:] and entries['lib/hard1'][2] is not None
 assert entries['bin/sh'][1]==entries['bin/ash'][1]==b'busybox'
 for target in (b'',b'\0',b'ab\0cd',b'busybox\0\0'):
  expect_bad(lambda: m.parse_cpio(archive(rows+[record('bin/bad',target,stat.S_IFLNK|0o777,ino=55)])))
 # Run the complete parser and ordinary file/mode/symlink tests even
 # if Android prohibits hardlink creation.
 supported,reason=hardlink_capability(t)
 if not supported and not args.portable_host:
  raise RuntimeError('Required hardlink capability unavailable: '+reason)
 root=t/'root';root.mkdir()
 ordinary={n:v for n,v in entries.items() if v[2] is None}
 materialized=entries if supported else ordinary
 m.materialize(materialized,root);m.verify_tree(materialized,root)
 must_reject_copy(entries,t/'wrong-hardlinks')
 if supported:
  print('PASS: actual hardlink inode identity and complete materialization')
 else:
  print('DEFERRED TO LINUX CI: actual hardlink materialization ('+reason+')')
 for extra in [record('../escape',b'x'),record('bin/sh/child',b'x'),record('etc/x',uid=2),record('etc/device',mode=stat.S_IFCHR|0o600),record('init',b'duplicate')]:expect_bad(lambda extra=extra:m.parse_cpio(archive(rows+[extra])))
 expect_bad(lambda:m.parse_cpio(data[:-5]));expect_bad(lambda:m.parse_cpio(data+b'X'))
 (root/'init').write_bytes(b'wrong');expect_bad(lambda:m.verify_tree(materialized,root))
 print('PASS: newc parser, file tree, modes, symlinks, hardlink metadata, /dev policy and corrupt/path traversal rejection')
 # Exercise exact 512 MiB partition bound using sparse regular files only.
 sb=bytearray(96);sb[:4]=b'hsqs';struct.pack_into('<H',sb,20,1);struct.pack_into('<HH',sb,28,4,0);struct.pack_into('<Q',sb,40,96)
 image=t/'super.img';image.write_bytes(sb)
 with image.open('r+b') as f:f.truncate(m.SQUASH_LIMIT)
 assert m.check_squashfs(image)==m.SQUASH_LIMIT
 with image.open('r+b') as f:f.truncate(m.SQUASH_LIMIT+512)
 expect_bad(lambda:m.check_squashfs(image));image.unlink()
 assert m.STOCK_MBR_RELATIVE_OFFSET==96032*512 and m.CAP==1048576*512
 assert m.STATE_SIZE==383*1024**2 and m.STATE_OFFSET==129*1024**2
 print('PASS: stock MBR-relative partition offset (not physical USER) and raw SYSTEM length')
 # Synthetic superblock and sparse region fixture, independent of host tools.
 sb=bytearray(1024);sb[56:58]=b'\x53\xef';struct.pack_into('<I',sb,24,2);struct.pack_into('<I',sb,4,m.STATE_SIZE//4096)
 struct.pack_into('<III',sb,92,4,0x42,3);sb[104:120]=bytes.fromhex(marker[:32]);sb[120:130]=b'PD10_STATE'
 m.check_state_header(bytes(sb),marker)
 bad=bytearray(sb);bad[104]^=1;expect_bad(lambda:m.check_state_header(bytes(bad),marker))
 bad=bytearray(sb);struct.pack_into('<I',bad,4,m.STATE_SIZE//4096+1);expect_bad(lambda:m.check_state_header(bytes(bad),marker))
 bad=bytearray(sb);struct.pack_into('<I',bad,96,0xc2);expect_bad(lambda:m.check_state_header(bytes(bad),marker))
 # Exercise exact sparse 512 MiB image composition using fabricated filesystem
 # headers, not a claim that real filesystem tools ran.
 squash=t/'squash';sh=bytearray(4096);sh[:4]=b'hsqs';struct.pack_into('<H',sh,20,1);struct.pack_into('<HH',sh,28,4,0);struct.pack_into('<Q',sh,40,4096);squash.write_bytes(sh)
 state=t/'state';combined=t/'raw'
 with state.open('wb') as f:f.truncate(m.STATE_SIZE);f.seek(1024);f.write(sb);f.seek(m.STATE_SIZE-512);f.write(b'X'*512)
 assert m.combine(squash,state,combined,marker)==4096 and combined.stat().st_size==m.CAP
 with combined.open('rb') as f:f.seek(m.STATE_OFFSET+1024);assert f.read(1024)==sb;f.seek(m.CAP-512);assert f.read(512)==b'X'*512
 combined.unlink();state.unlink();squash.unlink()
 print('PASS: ext4 header/UUID and full 512 MiB sparse region composition (synthetic filesystems)')
 subprocess.run(['cc','-O2','-Wall','-Wextra','-Werror',str(p/'test-write-policy.c'),'-o',str(t/'write-policy')],check=True)
 subprocess.run([str(t/'write-policy')],check=True)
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
 tools=('mksquashfs','unsquashfs','mke2fs','e2fsck')
 missing=[x for x in tools if not shutil.which(x)]
 if ci and missing:raise RuntimeError('Required Linux CI filesystem tools missing: '+', '.join(missing))
 if not args.portable_host and not missing:
  candidate=t/'candidate';candidate.mkdir();(candidate/'system-rootfs.cpio').write_bytes(data);(candidate/'system-id.txt').write_text(marker+'\n');(candidate/m.BOOT).write_bytes(normal)
  m.pack(candidate);assert (candidate/m.SYSTEM).stat().st_size==m.CAP;assert 'emmc_user_relative_hex' not in (candidate/'FLASH-LAYOUT.tsv').read_text();assert '0x034E4000' in (candidate/'FLASH-LAYOUT.tsv').read_text()
  (candidate/'system-id.txt').write_text('0'*64+'\n');expect_bad(lambda:m.pack(candidate))
 elif args.portable_host:print('DEFERRED TO LINUX CI: actual SquashFS/ext4 packaging; synthetic layout/composition tests already passed')
 else:print('NOT RUN: filesystem utilities missing: '+', '.join(missing)+'; mandatory in Linux CI and normal Manjaro build')
 i=(p/'init').read_text();main=(p.parent/'init').read_text();b=(p.parent/'rebuild.sh').read_text()
 assert 'c1220000.mmc' in i and '7606528|7634944' in i and 'M4G1FB' in i and 'blockdev --setro' in i and 'mount -t squashfs -o ro' in i
 assert 'cmp /pd10-lower/etc/pd10-system-id /pd10-system-id' in i and 'mount -t overlay' in i and 'exec /bin/pd10-stage switch' in i
 assert 'PD10_EMMC_BOOT' in main and 'already loaded by stage0' in main and '[ ! -d /sys/module/pd10_extra_mmc ]' in main
 assert b.index('gen_init_cpio -t 0 "$p/unified-rootfs.list"')<b.index('pd10_copy_changed "$stage/stage0.cpio" "$bootstrap"')<b.index('verify-stage0.py')<b.index('pd10_pack_recovery "$p/emmc/pack-normal.py"')
 assert all(o in b for o in ('BLK_DEV_LOOP','SQUASHFS','SQUASHFS_ZLIB','EXT4_FS','OVERLAY_FS','TMPFS_XATTR'))
 assert i.index('cmp /pd10-lower/etc/pd10-system-id')<i.index('attach-state') and 'emmc_state_rw=1' in i and 'mount -t ext4 -o rw,noatime,nodiscard,errors=remount-ro' in i
 assert 'PD10_EMMC_STATE=rw' in i and 'PD10_EMMC_STATE=ram' in i and 'losetup -d' in i
 assert 'PD10_EMMC_STATE:-ram' in main
 assert 'O_DIRECT' in (p/'stage.c').read_text()
 print('PASS: boot/rootfs ordering, card selection, state write probe, ext4 and RAM fallback wiring (source checks)')
