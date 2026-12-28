#!/usr/bin/env python3
"""Build immutable SquashFS + journaled ext4 state in the stock ANDROID extent."""
import hashlib, os, stat, struct, subprocess, sys, tempfile, uuid
from pathlib import Path, PurePosixPath
CAP = 0x20000000
# Stock-MBR-relative offset, never a raw EMMC_USER write address.
STOCK_MBR_RELATIVE_OFFSET = 0x02ee4000
SQUASH_LIMIT = 128 * 1024**2
SCRATCH_SIZE = 1024**2
STATE_OFFSET = SQUASH_LIMIT + SCRATCH_SIZE
STATE_SIZE = CAP - STATE_OFFSET
assert STATE_SIZE == 383 * 1024**2
SYSTEM = 'system-pd10-nano-v32.6.img'
BOOT = 'boot-pd10-nano-v32.6-EXPERIMENTAL.img'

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
        # Linux 5.19 usr/gen_init_cpio.c includes strlen(target)+1 in
        # symlink c_filesize. GNU cpio may omit the terminator. Normalize
        # only that single trailing NUL; never alter the original archive
        # or its build ID, and reject embedded NUL or empty targets.
        if typ==stat.S_IFLNK:
            if body.endswith(b'\0'): body=body[:-1]
            check(bool(body) and b'\0' not in body,'invalid CPIO symlink target: '+name)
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

def expected_tree(data, system_id, allow_slim_sgx=False):
    entries=parse_cpio(data)
    for n in ('dev','proc','sys','run','tmp','mnt','etc','bin','lib','sbin'):
        if n not in entries: entries[n]=(stat.S_IFDIR|(0o1777 if n=='tmp' else 0o755),b'',None)
        check(stat.S_ISDIR(entries[n][0]),'required mount directory is not a directory: '+n)
    required=('init','bin/busybox','bin/nano-home','bin/wpa_supplicant','lib/pd10/wlan_mt6620.ko')
    required+=('bin/pd10-sgx-test','lib/pd10/drm.ko') if allow_slim_sgx else ('bin/pd10-media',)
    for n in required:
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
        if not stat.S_ISLNK(mode):
            actual_mode=stat.S_IMODE(st.st_mode); expected_mode=stat.S_IMODE(mode)
            check(actual_mode==expected_mode, f'mode mismatch {name}: expected {expected_mode:04o}, got {actual_mode:04o}')
        if stat.S_ISREG(mode): check(f.read_bytes()==body,'byte mismatch '+name)
        if stat.S_ISLNK(mode): check(os.fsencode(os.readlink(f))==body,'symlink mismatch '+name)
    for name,(mode,body,key) in entries.items():
        if key is not None:
            others=[n for n,(_,_,k) in entries.items() if k==key]
            check(all(os.path.samestat((root/name).stat(),(root/n).stat()) for n in others),'hard link mismatch '+name)

def extract_squashfs(image, extracted):
    # unsquashfs 4.x clears umask itself only for root. Our launcher uses
    # umask 077; when run as a normal user it masks ordinary file modes,
    # including BusyBox 0755 -> 0700, even when the image is correct.
    # Set umask ONLY for this child, inside our private 0700 temporary dir.
    # Keep the caller's restrictive mask and the strict tree verification.
    subprocess.run(['unsquashfs','-no-progress','-processors','2','-d',str(extracted),str(image)],
                   check=True, umask=0)

def check_squashfs(image):
    n=image.stat().st_size
    check(96<=n<=SQUASH_LIMIT and n%512==0,'SquashFS exceeds immutable SYSTEM allocation or is unaligned')
    with image.open('rb') as f: sb=f.read(96)
    check(sb[:4]==b'hsqs' and struct.unpack_from('<HH',sb,28)==(4,0),'invalid raw SquashFS v4')
    check(96<=struct.unpack_from('<Q',sb,40)[0]<=n,'invalid SquashFS byte count')
    check(struct.unpack_from('<H',sb,20)[0]==1,'expected gzip SquashFS')
    return n

def check_state_header(sb, marker):
    check(len(sb)==1024 and sb[56:58]==b'\x53\xef', 'invalid ext4 superblock')
    check(struct.unpack_from('<I',sb,24)[0]==2, 'expected 4 KiB ext4 blocks')
    check(struct.unpack_from('<I',sb,4)[0]==STATE_SIZE//4096 and struct.unpack_from('<I',sb,0x150)[0]==0, 'incorrect ext4 size')
    compat,incompat,ro_compat=struct.unpack_from('<III',sb,92)
    check(compat&4 and incompat&2 and incompat&0x40 and not incompat&~0x46 and not ro_compat&~0x7f,'unexpected ext4 features')
    check(sb[104:120]==bytes.fromhex(marker[:32]) and sb[120:130]==b'PD10_STATE','state UUID/build ID mismatch')

def check_state(image, marker):
    check(image.stat().st_size==STATE_SIZE,'wrong ext4 image length')
    with image.open('rb') as f:
        f.seek(1024);check_state_header(f.read(1024),marker)

def make_state(image, marker):
    # Explicit, old-kernel-compatible feature set; no lazy initialization,
    # no discard, no unsupported orphan_file/metadata_csum_seed features.
    with image.open('xb') as f:f.truncate(STATE_SIZE)
    subprocess.run(['mke2fs','-q','-F','-t','ext4','-b','4096','-I','256','-N','16384','-m','0',
        '-O','none,has_journal,extent,filetype,dir_index,ext_attr,sparse_super,large_file,dir_nlink,extra_isize',
        '-E','lazy_itable_init=0,lazy_journal_init=0,nodiscard,root_owner=0:0',
        '-L','PD10_STATE','-U',str(uuid.UUID(hex=marker[:32])),str(image)],check=True)
    check_state(image,marker)
    subprocess.run(['e2fsck','-f','-n',str(image)],check=True)

def copy_sparse(source, dest, offset):
    # Write only nonzero chunks to the already zero-filled regular output.
    # Sparse host file still has the complete 512 MiB raw logical length.
    with source.open('rb') as src:
        dest.seek(offset)
        while True:
            block=src.read(1024**2)
            if not block:break
            if block.count(0)==len(block):dest.seek(len(block),os.SEEK_CUR)
            else:dest.write(block)

def verify_region(source, combined, offset):
    with source.open('rb') as src, combined.open('rb') as dst:
        dst.seek(offset)
        while True:
            block=src.read(1024**2)
            if not block:break
            check(dst.read(len(block))==block,'combined SYSTEM region differs')

def combine(squash, state, combined, marker):
    n=check_squashfs(squash);check_state(state,marker)
    with combined.open('xb') as out:
        out.truncate(CAP)
        copy_sparse(squash,out,0)
        copy_sparse(state,out,STATE_OFFSET)
        out.flush();os.fsync(out.fileno())
    check(combined.stat().st_size==CAP,'wrong raw SYSTEM image length')
    verify_region(squash,combined,0);verify_region(state,combined,STATE_OFFSET)
    with combined.open('rb') as f:
        f.seek(n)
        left=STATE_OFFSET-n
        while left:
            block=f.read(min(left,1024**2));check(block and block.count(0)==len(block),'unexpected data in padding/scratch');left-=len(block)
        f.seek(STATE_OFFSET+1024);check_state_header(f.read(1024),marker)
    return n

def pack(stage, version='32.6'):
    check(version == '32.6','v32.6 requires the corrected MMC host, not a historical ARM candidate')
    SYSTEM=f'system-pd10-nano-v{version}.img'
    BOOT=f'boot-pd10-nano-v{version}-EXPERIMENTAL.img' 
    data=(stage/'system-rootfs.cpio').read_bytes()
    marker=(stage/'system-id.txt').read_text().strip()
    check(marker==digest(data),'BOOT/SYSTEM archive identifier mismatch')
    check(0<(stage/BOOT).stat().st_size<=0x600000,'BOOTIMG overflow')
    entries=expected_tree(data,marker)
    with tempfile.TemporaryDirectory(prefix='.pd10-squash-',dir=stage.parent) as tmp:
        root=Path(tmp)/'root';root.mkdir();materialize(entries,root);verify_tree(entries,root)
        image=Path(tmp)/'system.squashfs'
        subprocess.run(['mksquashfs',str(root),str(image),'-noappend','-all-root','-no-xattrs','-comp','gzip','-b','131072','-processors','2','-no-progress'],check=True)
        n=check_squashfs(image)
        extracted=Path(tmp)/'extracted'
        extract_squashfs(image,extracted)
        verify_tree(entries,extracted)
        state=Path(tmp)/'state.ext4';make_state(state,marker)
        combined=Path(tmp)/SYSTEM;combine(image,state,combined,marker)
        os.replace(combined,stage/SYSTEM)
        os.replace(image,stage/'system.squashfs')
    # Raw USER mapping requires the tablet's EXT_CSD, not a guessed constant.
    (stage/'FLASH-LAYOUT.tsv').write_text('partition\tfile\tlegacy_linear_hex\tmax_bytes\tactual_bytes\n'+
        f'ANDROID\t{SYSTEM}\t0x034E4000\t{CAP}\t{CAP}\n'+
        f'BOOTIMG\t{BOOT}\t0x00DE0000\t6291456\t{(stage/BOOT).stat().st_size}\n')
    print(f'PASS: full immutable SYSTEM verified: {n}/{SQUASH_LIMIT} bytes; 1 MiB scratch; {STATE_SIZE} bytes ext4 state; full raw image {CAP} bytes')
    print('PASS: BOOTIMG + SYSTEM + state match exact archive id '+marker)

if __name__=='__main__':
    if len(sys.argv) not in (2,3):sys.exit('Usage: make-system.py CANDIDATE [32.6]')
    pack(Path(sys.argv[1]),sys.argv[2] if len(sys.argv)==3 else '32.6')
