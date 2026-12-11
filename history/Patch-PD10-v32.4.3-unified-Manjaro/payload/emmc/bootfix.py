#!/usr/bin/env python3
"""Patch ONLY the external initramfs of an existing verified PD10 v32 image.
No compiler, no hardware access, no automatic flashing. Keep original pair.
"""
import fcntl, gzip, hashlib, importlib.util, os, re, stat, struct, sys, tempfile
from pathlib import Path
HERE=Path(__file__).resolve().parent

def load(name):
    s=importlib.util.spec_from_file_location(name,HERE/(name+'.py'));m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
normal=load('pack-normal');fs=load('make-system')
def require(ok,msg):
    if not ok: raise ValueError(msg)

def sha_file(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for b in iter(lambda:f.read(1024*1024),b''): h.update(b)
    return h.hexdigest()

def record(name,body=b'',mode=0,ino=1):
    name=name.encode()+b'\0'
    values=(ino,mode,0,0,1,0,len(body),0,0,0,0,len(name),0)
    data=b'070701'+b''.join(f'{v:08x}'.encode() for v in values)+name
    data+=b'\0'*(-len(data)%4)+body
    return data+b'\0'*(-len(data)%4)

def bootstrap(init):
    require(init.startswith(b'#!/bin/busybox sh\n') and b'\0' not in init,'invalid bootfix init')
    data=record('init',init,stat.S_IFREG|0o755)+record('TRAILER!!!',ino=2)
    require(fs.parse_cpio(data)=={'init':(stat.S_IFREG|0o755,init,None)},'newc roundtrip failed')
    return data

def split_boot(data):
    # Existing verified converter validates both MTK headers, SHA1, page size,
    # exact image length and 6 MiB bound. Require known PD10 load addresses too.
    normal.rename_ramdisk(data,b'ROOTFS',b'RECOVERY')
    ks,ka,rs,ra,ss,sa,ta,pg,dt,unused=struct.unpack_from('<10I',data,8)
    require((ka,ra,sa,ta)==(0x10008000,0x11000000,0x10f00000,0x10000100),'unexpected PD10 boot addresses')
    rp=pg+((ks+pg-1)//pg)*pg
    return pg,rp,ks,rs

def patch_boot(data,init,config):
    require('CONFIG_BLK_DEV_INITRD=y' in config.splitlines(),'kernel has no external initramfs support')
    require('CONFIG_INITRAMFS_FORCE=y' not in config.splitlines(),'kernel ignores external initramfs; no BOOT-only fix possible')
    pg,rp,ks,rs=split_boot(data)
    old=data[rp+512:rp+rs]
    require(len(old)==65536 and old.startswith(b'\x1f\x8b'),'unexpected legacy ramdisk envelope')
    require(fs.parse_cpio(gzip.decompress(old))=={},'external ramdisk was not empty; refusing to discard files')
    cpio=bootstrap(init)
    if 'CONFIG_RD_GZIP=y' in config.splitlines():
        payload=gzip.compress(cpio,compresslevel=9,mtime=0)
    else:
        # Raw newc also works when CONFIG_RD_GZIP is disabled.
        payload=cpio
    require(len(payload)<=len(old),'bootfix exceeds original ramdisk envelope')
    b=bytearray(data);b[rp+512:rp+rs]=payload.ljust(len(old),b'\0')
    k=b[pg:pg+ks];r=b[rp:rp+rs]
    b[576:596]=hashlib.sha1(k+struct.pack('<I',ks)+r+struct.pack('<I',rs)+struct.pack('<I',0)).digest()
    out=bytes(b);require(split_boot(out)==(pg,rp,ks,rs),'boot layout changed')
    require(len(out)==len(data) and data[pg:rp+512]==out[pg:rp+512],'kernel/DTB/MTK header changed')
    require(data[:576]==out[:576] and data[596:pg]==out[596:pg] and data[rp+rs:]==out[rp+rs:],'unexpected boot header/padding changes')
    result=out[rp+512:rp+rs]
    if result.startswith(b'\x1f\x8b'):result=gzip.decompress(result)
    require(fs.parse_cpio(result)=={'init':(stat.S_IFREG|0o755,init,None)},'patched ramdisk verification failed')
    return out

def find_pair(start,version):
    dirname=f'out-v{version}-unified'
    start=start.resolve()
    if start.name==dirname and (start/'SHA256SUMS').is_file(): return start
    if (start/dirname/'SHA256SUMS').is_file(): return start/dirname
    roots=[]
    for r in (start,Path.home()):
        r=r.resolve()
        if r not in roots:roots.append(r)
    # Prefer the current directory; do not scan all of HOME unnecessarily.
    for root in roots:
        pairs=set()
        for current,dirs,files in os.walk(root,followlinks=False):
            cur=Path(current)
            if cur.name.startswith('TabletOS-Nano-PD10-v29.2-'):
                d=cur/dirname
                if (d/'SHA256SUMS').is_file():pairs.add(d.resolve())
                dirs[:]=[];continue
            if len(cur.relative_to(root).parts)>=5:dirs[:]=[]
            else:dirs[:]=[d for d in dirs if not d.startswith('.') and not (cur/d).is_symlink()]
        if pairs:
            require(len(pairs)==1,'Multiple v32 build directories found. Run from the specific out-v'+version+'-unified directory.')
            return pairs.pop()
    raise ValueError(f'No published v{version} pair found. Run in original build directory or {dirname}.')

def make(pair,version):
    bn=f'boot-pd10-nano-v{version}-EXPERIMENTAL.img';sn=f'system-pd10-nano-v{version}.img'
    names=(bn,sn,'kernel.config','system-id.txt','system-rootfs.cpio')
    manifest={}
    for line in (pair/'SHA256SUMS').read_text().splitlines():
        s=line.split(maxsplit=1)
        if len(s)!=2:continue
        digest,name=s[0],s[1].lstrip('*')
        if name in names:
            require(name not in manifest and re.fullmatch('[a-f0-9]{64}',digest) is not None,'bad/duplicate candidate manifest entry')
            manifest[name]=digest
    require(set(manifest)==set(names),'incomplete published manifest')
    for n in names:require(sha_file(pair/n)==manifest[n],'SHA256 mismatch: '+n)
    marker=(pair/'system-id.txt').read_text().strip()
    require(marker==manifest['system-rootfs.cpio'],'BOOT/SYSTEM archive identifier mismatch')
    system=pair/sn
    require(system.stat().st_size==fs.CAP,'SYSTEM wrong raw partition length')
    with system.open('rb') as f:
        sb=f.read(96)
        require(sb[:4]==b'hsqs' and struct.unpack_from('<HH',sb,28)==(4,0) and 96<=struct.unpack_from('<Q',sb,40)[0]<=fs.SQUASH_LIMIT,'SYSTEM local header invalid')
        f.seek(fs.STATE_OFFSET+1024);fs.check_state_header(f.read(1024),marker)
    original=(pair/bn).read_bytes();config=(pair/'kernel.config').read_text()
    data=patch_boot(original,(HERE/'bootfix-init').read_bytes(),config)
    dest=pair.parent/f'out-v{version}-bootfix';dest.mkdir(mode=0o700,exist_ok=True)
    out=dest/f'boot-pd10-nano-v{version}-BOOTFIX-RO-EXPERIMENTAL.img'
    if out.exists():require(out.read_bytes()==data,'existing BOOTFIX differs; preserve it and move it before retry')
    else:
        with tempfile.NamedTemporaryFile(dir=dest,prefix='.bootfix-',delete=False) as f:
            tmp=Path(f.name);f.write(data);f.flush();os.fsync(f.fileno())
        os.replace(tmp,out)
    digest=sha_file(out)
    (dest/'SHA256SUMS').write_text(f'{digest}  {out.name}\n')
    (dest/'SOURCE-PAIR.txt').write_text(f'{pair}\n{manifest[bn]}  {bn}\n{manifest[sn]}  {sn}\nSYSTEM unchanged. BOOTFIX mounts eMMC read-only, state=ram.\n')
    print('PASS: original image-pair SHA256, exact unchanged zImage/DTB, bounded ramdisk and boot header SHA1')
    print('BOOTFIX:',out)
    print('ONLY flash BOOTIMG (same confirmed address mode). SYSTEM is unchanged.')
    print('Legacy linear 0x00DE0000; EMMC_USER-relative 0x007E0000. Do not mix modes.')
    print('Experimental external initramfs override; requires bootloader to pass initrd. If not, old failure remains. Keep original Recovery.')

if __name__=='__main__':
    try:
        version=os.environ.get('PD10_REPAIR_VERSION','32.2')
        require(version in ('32.2','32.3','32.4'),'unsupported PD10_REPAIR_VERSION')
        pair=find_pair(Path(sys.argv[1]) if len(sys.argv)==2 else Path.cwd(),version)
        print('Existing pair:',pair,flush=True)
        with (pair.parent/'.pd10-patch.lock').open('a') as lock:
            try:fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            except BlockingIOError:raise ValueError('PD10 build lock busy; do not run concurrently')
            make(pair,version)
    except (OSError,ValueError,AssertionError) as e:sys.exit('BOOTFIX aborted safely: '+str(e))
