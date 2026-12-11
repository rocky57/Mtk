#!/usr/bin/env python3
"""Build and validate a raw, read-only SquashFS system partition (no disk access)."""
import hashlib, os, stat, struct, subprocess, sys, tempfile
from pathlib import Path, PurePosixPath
CAP = 0x20000000
OFFSET = 0x02ee4000
SYSTEM = 'system-pd10-nano-v32.0.img'
BOOT = 'boot-pd10-nano-v32.0-EXPERIMENTAL.img'

def check(ok, msg):
    if not ok: raise ValueError(msg)

def digest(data): return hashlib.sha256(data).hexdigest()

def parse_cpio(data):
    """Strict newc (Linux gen_init_cpio); preserve hard links, modes and symlinks."""
    pos=0; entries={}; hard={}; seen_trailer=False
    while pos < len(data):
        check(data[pos:pos+6] in (b'070701', b'070702'), 'invalid CPIO header')
        check(pos+110<=len(data),'truncated CPIO header')
        vals=[int(data[pos+6+8*i:pos+14+8*i],16) for i in range(13)]
        ino,mode,uid,gid,nlink,mtime,size,maj,minor,rmaj,rmin,ns,checksum=vals
        pos+=110; check(ns>0 and pos+ns<=len(data) and data[pos+ns-1]==0,'invalid CPIO path')
        name=os.fsdecode(data[pos:pos+ns-1]);pos=(pos+ns+3)&~3
        check(pos+size<=len(data),'truncated CPIO payload'); body=data[pos:pos+size];pos=(pos+size+3)&~3
        if name=='TRAILER!!!':
            check(not any(data[pos:]),'unexpected data after CPIO trailer'); seen_trailer=True;break
        name=name.lstrip('/'); path=PurePosixPath(name)
        check('..' not in path.parts and '\x00' not in name,'unsafe CPIO path')
        name=str(path); check(uid==gid==0,'expected root-owned base CPIO: '+name)
        typ=stat.S_IFMT(mode); check(typ in (stat.S_IFREG,stat.S_IFDIR,stat.S_IFLNK,stat.S_IFCHR,stat.S_IFBLK,stat.S_IFIFO),'unsupported inode: '+name)
        if typ in (stat.S_IFCHR,stat.S_IFBLK,stat.S_IFIFO):
            check(name.startswith('dev/'),'unexpected special inode outside /dev: '+name)
            # /dev is replaced by devtmpfs before PID1 runs.
            continue
        check(name not in entries,'duplicate CPIO entry: '+name)
        key=(maj,minor,ino) if typ==stat.S_IFREG and nlink>1 else None
        if key is not None:
            if body: check(key not in hard or hard[key]==body,'conflicting CPIO hard link');hard[key]=body
        entries[name]=(mode,body,key)
    check(seen_trailer,'missing CPIO trailer')
    for name,(mode,body,key) in list(entries.items()):
        if key is not None: entries[name]=(mode,hard.get(key,b''),key)
        if name!='.':
            for parent in PurePosixPath(name).parents:
                k=str(parent)
                if k in entries: check(stat.S_ISDIR(entries[k][0]),'non-directory ancestor: '+k)
    return entries

def expected_tree(data, system_id):
    entries=parse_cpio(data)
    for n in ('dev','proc','sys','run','tmp','mnt','etc','bin','lib','sbin'):
        if n not in entries: entries[n]=(stat.S_IFDIR|(0o1777 if n=='tmp' else 0o755),b'',None)
        check(stat.S_ISDIR(entries[n][0]),'required mount directory is not a directory: '+n)
    for n in ('init','bin/busybox','bin/nano-home','bin/pd10-media','bin/wpa_supplicant','lib/pd10/wlan_mt6620.ko'):
        check(n in entries and stat.S_ISREG(entries[n][0]),'missing full system file: '+n)
    check('etc/pd10-system-id' not in entries,'unexpected existing system marker')
    entries['etc/pd10-system-id']=(stat.S_IFREG|0o444,(system_id+'\n').encode(),None)
    # gen_init_cpio typically includes all directories, but add implicit ancestors.
    for n in list(entries):
        for parent in PurePosixPath(n).parents:
            entries.setdefault(str(parent),(stat.S_IFDIR|0o755,b'',None))
    entries.setdefault('.',(stat.S_IFDIR|0o755,b'',None))
    return entries

def materialize(entries, root):
    dirs=[];links={}
    for name,(mode,body,key) in sorted(entries.items(),key=lambda x:(len(PurePosixPath(x[0]).parts),x[0])):
        f=root/name
        if stat.S_ISDIR(mode):
            f.mkdir(parents=True,exist_ok=True);dirs.append((f,mode));continue
        f.parent.mkdir(parents=True,exist_ok=True)
        if stat.S_ISLNK(mode): os.symlink(os.fsdecode(body),f)
        else:
            if key is not None and key in links: os.link(links[key],f)
            else:
                f.write_bytes(body)
                if key is not None: links[key]=f
            f.chmod(stat.S_IMODE(mode))
    for f,mode in reversed(dirs): f.chmod(stat.S_IMODE(mode))

def verify_tree(entries,root):
    actual={'.'}|{str(p.relative_to(root)) for p in root.rglob('*')}
    check(actual==set(entries),'SquashFS extracted path mismatch: '+str(sorted(actual^set(entries))[:10]))
    for name,(mode,body,key) in entries.items():
        f=root/name; st=f.lstat()
        check(stat.S_IFMT(st.st_mode)==stat.S_IFMT(mode),'type mismatch '+name)
        if not stat.S_ISLNK(mode): check(stat.S_IMODE(st.st_mode)==stat.S_IMODE(mode),'mode mismatch '+name)
        if stat.S_ISREG(mode): check(f.read_bytes()==body,'byte mismatch '+name)
        if stat.S_ISLNK(mode): check(os.fsencode(os.readlink(f))==body,'symlink mismatch '+name)
    for name,(mode,body,key) in entries.items():
        if key is not None:
            others=[n for n,(_,_,k) in entries.items() if k==key]
            check(all(os.path.samestat((root/name).stat(),(root/n).stat()) for n in others),'hard link mismatch '+name)

def check_squashfs(image):
    n=image.stat().st_size
    check(96<=n<=CAP and n%512==0,'raw image exceeds ANDROID partition or is unaligned')
    with image.open('rb') as f: sb=f.read(96)
    check(sb[:4]==b'hsqs' and struct.unpack_from('<HH',sb,28)==(4,0),'invalid raw SquashFS v4')
    check(96<=struct.unpack_from('<Q',sb,40)[0]<=n,'invalid SquashFS byte count')
    check(struct.unpack_from('<H',sb,20)[0]==1,'expected gzip SquashFS')
    return n

def pack(stage):
    data=(stage/'system-rootfs.cpio').read_bytes()
    marker=(stage/'system-id.txt').read_text().strip()
    check(marker==digest(data),'BOOT/SYSTEM archive identifier mismatch')
    check(0<(stage/BOOT).stat().st_size<=0x600000,'BOOTIMG overflow')
    entries=expected_tree(data,marker)
    with tempfile.TemporaryDirectory(prefix='.pd10-squash-',dir=stage.parent) as tmp:
        root=Path(tmp)/'root';root.mkdir();materialize(entries,root);verify_tree(entries,root)
        image=Path(tmp)/SYSTEM
        subprocess.run(['mksquashfs',str(root),str(image),'-noappend','-all-root','-no-xattrs','-comp','gzip','-b','131072','-processors','2','-no-progress'],check=True)
        n=check_squashfs(image)
        # Full unpack and comparison, not just superblock validation.
        extracted=Path(tmp)/'extracted'
        subprocess.run(['unsquashfs','-no-progress','-processors','2','-d',str(extracted),str(image)],check=True)
        verify_tree(entries,extracted)
        os.replace(image,stage/SYSTEM)
    (stage/'FLASH-LAYOUT.tsv').write_text('partition\tfile\tlegacy_linear_hex\temmc_user_relative_hex\tmax_bytes\tactual_bytes\n'+
        f'ANDROID\t{SYSTEM}\t0x034E4000\t0x02EE4000\t{CAP}\t{n}\n'+
        f'BOOTIMG\t{BOOT}\t0x00DE0000\t0x007E0000\t6291456\t{(stage/BOOT).stat().st_size}\n')
    print(f'PASS: full SYSTEM SquashFS verified; {n}/{CAP} bytes, {CAP-n} bytes unused in partition')
    print('PASS: BOOTIMG + SYSTEM match exact archive id '+marker)

if __name__=='__main__': pack(Path(sys.argv[1]))
