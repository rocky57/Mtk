#!/usr/bin/env python3
"""Offline replacement of the *embedded* raw stage0 /init, preserving every
other uncompressed kernel byte, compressed slot, MTK header and DTB.
No compiler, no hardware access, no automatic flashing. Fail closed.
"""
import fcntl, hashlib, lzma, os, re, stat, struct, sys, tempfile
from pathlib import Path
import bootfix as old
from bootfix import require, sha_file, split_boot, find_pair
HERE=Path(__file__).resolve().parent
XZ_MAGIC=b'\xfd7zXZ\x00'
OLD_ERROR=b'wrong/missing SYSTEM image or loop setup failed'
MAX_IMAGE=64*1024*1024


def xz_slot(z):
    """The 5.19 ARM piggy.S payload is XZ + optional zero padding + LE32
    uncompressed size. head.S references that last word by its fixed address.
    Do not relocate it, even if a different compression ratio is obtained.
    Reject decoy XZ magic in the decompressor and ambiguous streams.
    """
    found=[]; p=0
    while True:
        p=z.find(XZ_MAGIC,p)
        if p<0:break
        start=p;p+=1
        try:
            d=lzma.LZMADecompressor(format=lzma.FORMAT_XZ,memlimit=64*1024**2)
            raw=d.decompress(z[start:],max_length=MAX_IMAGE+1)
        except lzma.LZMAError:continue
        if not d.eof or not 0<len(raw)<=MAX_IMAGE or d.check!=lzma.CHECK_CRC32:continue
        end=len(z)-len(d.unused_data)
        trailer=struct.pack('<I',len(raw))
        # Upstream xz_wrap has no padding; some older PD10 images do.
        at=z.find(trailer,end)
        if at>=end and (at-end)%4==0 and not any(z[end:at]):
            found.append((start,at,raw))
    require(len(found)==1,'Cannot identify exactly one ARM XZ payload with its size trailer')
    return found[0]


def entries_at(raw,start):
    """Read exact newc headers and byte ranges, including special inodes.
    All alignment is relative to the archive, not the beginning of Image.
    """
    pos=start; entries={}
    align=lambda n:start+((n-start+3)&~3)
    for _ in range(128):
        require(raw[pos:pos+6]==b'070701' and pos+110<=len(raw),'not a newc record')
        h=raw[pos+6:pos+110]
        require(re.fullmatch(b'[0-9a-fA-F]{104}',h) is not None,'bad newc fields')
        v=[int(h[i:i+8],16) for i in range(0,104,8)]
        ino,mode,uid,gid,nlink,mtime,size,maj,minor,rmaj,rmin,ns,check=v
        name_start=pos+110
        require(0<ns<=512 and name_start+ns<=len(raw),'bad newc name size')
        name=raw[name_start:name_start+ns]
        require(name.endswith(b'\0') and b'\0' not in name[:-1],'bad newc name')
        name=name[:-1].decode('ascii').lstrip('/')
        body=align(name_start+ns);end=body+size
        require(end<=len(raw),'truncated newc data')
        if name=='TRAILER!!!':
            require(size==0,'bad trailer');return entries,align(end)
        require(name not in entries and uid==gid==0,'bad bootstrap archive')
        entries[name]=(mode,body,end)
        pos=align(end)
    raise ValueError('Too many entries for minimal stage0')


def find_stage(raw,marker):
    # The exact first entry of make-stage0.py is dir /bin. Other CPIO magic
    # strings in the executable or modules must not be interpreted as archives.
    p=0; found=[]
    required={'bin','lib','lib/pd10','dev','proc','sys','pd10-lower','pd10-state','pd10-root',
              'dev/console','dev/null','bin/busybox','bin/pd10-stage','init','pd10-system-id',
              'lib/pd10/clk-mt6575-pd10.ko','lib/pd10/gpio-mt6575-pd10.ko',
              'lib/pd10/pd10-extra-mmc.ko','lib/pd10/pd10-mt6575-display.ko'}
    while True:
        at=raw.find(b'070701',p)
        if at<0:break
        p=at+1
        if raw[at+110:at+114]!=b'bin\0' and raw[at+110:at+115]!=b'/bin\0':continue
        try:
            e,end=entries_at(raw,at)
            if set(e)!=required:continue
            md,a,b=e['pd10-system-id']
            if md!=stat.S_IFREG|0o444 or raw[a:b]!=(marker+'\n').encode():continue
            md,a,b=e['init']
            if md!=stat.S_IFREG|0o755 or not raw[a:b].startswith(b'#!/bin/busybox sh\n'):continue
            if OLD_ERROR not in raw[a:b]:continue
            found.append((at,end,e,a,b))
        except (ValueError,UnicodeError):continue
    require(len(found)==1,'Exact matching embedded v32 stage0 archive not found')
    return found[0]


def rewrite_stage(raw,marker,init):
    require(init.startswith(b'#!/bin/busybox sh\n') and b'\0' not in init and init.endswith(b'\n'),'invalid replacement init')
    at,end,e,a,b=find_stage(raw,marker)
    require(len(init)<=b-a,'replacement init exceeds original CPIO record')
    # Keep CPIO file length, archive boundaries, kernel section addresses and
    # all other bytes. Trailing shell comment is inert.
    padding=b-a-len(init)
    body=init+(b'#'+b' '*(padding-1) if padding else b'')
    result=raw[:a]+body+raw[b:]
    require(len(result)==len(raw),'Image length changed')
    e2,end2=entries_at(result,at)
    require(e2==e and end2==end,'CPIO metadata changed')
    require(result[:a]==raw[:a] and result[b:]==raw[b:],'non-init kernel bytes changed')
    require(result[a:b]==body and OLD_ERROR not in result[a:b],'old init still present')
    return result


def encode_slot(raw,capacity):
    # Linux single-call XZ decoder accepts ARM BCJ or plain LZMA2, CRC32.
    # Use the same 32 MiB dictionary limit as upstream scripts/xz_wrap.sh.
    for preset,bcj in ((6,True),(9,True),(9|lzma.PRESET_EXTREME,True),(9|lzma.PRESET_EXTREME,False)):
        filters=([{'id':lzma.FILTER_ARM}] if bcj else [])+[{'id':lzma.FILTER_LZMA2,'preset':preset,'dict_size':32*1024**2}]
        c=lzma.compress(raw,format=lzma.FORMAT_XZ,check=lzma.CHECK_CRC32,filters=filters)
        print(f'XZ preset={preset} ARM={bcj}: {len(c)} / {capacity} bytes',flush=True)
        if len(c)<=capacity and (capacity-len(c))%4==0:
            pad=c.ljust(capacity,b'\0')
            require(lzma.decompress(pad,format=lzma.FORMAT_XZ,memlimit=64*1024**2)==raw,'XZ roundtrip failed')
            return pad
    raise ValueError('Replacement cannot fit original XZ slot. Nothing published; original intact.')


def patch_boot(data,z,dtb,config,marker,init):
    pg,rp,ks,rs=split_boot(data)
    require('CONFIG_KERNEL_XZ=y' in config.splitlines() and 'CONFIG_INITRAMFS_COMPRESSION_NONE=y' in config.splitlines(),'not a raw-initramfs XZ kernel')
    require(z[36:40]==bytes.fromhex('18286f01') and dtb[:4]==bytes.fromhex('d00dfeed') and struct.unpack_from('>I',dtb,4)[0]==len(dtb),'invalid zImage or DTB')
    require(data[pg+512:pg+ks]==z+dtb,'published zImage/DTB mismatch BOOTIMG')
    a,b,raw=xz_slot(z)
    require(b+4<=len(z),'bad XZ slot')
    print(f'Existing XZ: {b-a} bytes; decoded Image: {len(raw)} bytes',flush=True)
    newraw=rewrite_stage(raw,marker,init)
    newz=z[:a]+encode_slot(newraw,b-a)+z[b:]
    require(len(newz)==len(z) and newz[:a]==z[:a] and newz[b:]==z[b:],'ARM decompressor or size trailer changed')
    aa,bb,decoded=xz_slot(newz)
    require((aa,bb)==(a,b) and decoded==newraw,'replacement zImage failed exact verification')
    out=bytearray(data);out[pg+512:pg+512+len(z)]=newz
    k=out[pg:pg+ks];r=out[rp:rp+rs]
    out[576:596]=hashlib.sha1(k+struct.pack('<I',ks)+r+struct.pack('<I',rs)+struct.pack('<I',0)).digest()
    out=bytes(out)
    require(split_boot(out)==(pg,rp,ks,rs),'BOOTIMG header verification failed')
    require(len(out)==len(data) and data[:576]==out[:576] and data[596:pg+512]==out[596:pg+512] and data[pg+512+len(z):]==out[pg+512+len(z):],'unexpected image layout change')
    return out


def make(pair,version):
    bn=f'boot-pd10-nano-v{version}-EXPERIMENTAL.img';sn=f'system-pd10-nano-v{version}.img'
    names=(bn,sn,'zImage','unified.dtb','kernel.config','system-id.txt','system-rootfs.cpio')
    manifest={}
    for line in (pair/'SHA256SUMS').read_text().splitlines():
        s=line.split(maxsplit=1)
        if len(s)!=2:continue
        digest,name=s[0],s[1].lstrip('*')
        if name in names:
            require(name not in manifest and re.fullmatch('[a-f0-9]{64}',digest) is not None,'bad/duplicate manifest entry')
            manifest[name]=digest
    require(set(manifest)==set(names),'incomplete published manifest')
    for n in names:require(sha_file(pair/n)==manifest[n],'SHA256 mismatch: '+n)
    marker=(pair/'system-id.txt').read_text().strip()
    require(marker==manifest['system-rootfs.cpio'],'BOOT/SYSTEM archive identifier mismatch')
    system=pair/sn
    require(system.stat().st_size==old.fs.CAP,'SYSTEM wrong raw partition length')
    with system.open('rb') as f:
        prefix=f.read(4096);sb=prefix[:96]
        require(sb[:4]==b'hsqs' and struct.unpack_from('<HH',sb,28)==(4,0) and 96<=struct.unpack_from('<Q',sb,40)[0]<=old.fs.SQUASH_LIMIT,'SYSTEM local header invalid')
        f.seek(old.fs.STATE_OFFSET+1024);old.fs.check_state_header(f.read(1024),marker)
    data=patch_boot((pair/bn).read_bytes(),(pair/'zImage').read_bytes(),(pair/'unified.dtb').read_bytes(),(pair/'kernel.config').read_text(),marker,(HERE/'embedded-init').read_bytes())
    dest=pair.parent/f'out-v{version}-embedfix';dest.mkdir(mode=0o700,exist_ok=True)
    out=dest/f'boot-pd10-nano-v{version}-EMBEDFIX-RO-EXPERIMENTAL.img'
    def save(path,data):
        if path.exists():require(path.read_bytes()==data,'existing result differs: '+str(path));return
        with tempfile.NamedTemporaryFile(dir=dest,prefix='.embedfix-',delete=False) as f:
            tmp=Path(f.name);f.write(data);f.flush();os.fsync(f.fileno())
        os.replace(tmp,path)
    save(out,data)
    save(dest/'SYSTEM-first4096.bin',prefix)
    (dest/'SHA256SUMS').write_text(f'{sha_file(out)}  {out.name}\n{sha_file(dest/"SYSTEM-first4096.bin")}  SYSTEM-first4096.bin\n')
    (dest/'READBACK-PL.txt').write_text(f'BOOTIMG: {out.name}\nReadback length 0x{len(data):X}\nLegacy linear 0x00DE0000 / EMMC_USER relative 0x007E0000\nSYSTEM: readback length 0x1000\nLegacy linear 0x034E4000 / EMMC_USER relative 0x02EE4000\nPorownaj BOOTIMG przez cmp z wlasciwym obrazem, a SYSTEM przez cmp z SYSTEM-first4096.bin.\nSYSTEM-first4096.bin jest wzorcem odczytu, NIE obrazem do flashowania.\nNie mieszaj adresowania. Nie zapisuj RECOVERY.\n')
    print('PASS: exact embedded init replacement; every other decoded kernel byte, XZ slot, decompressor, DTB and external ramdisk unchanged')
    print('BOOTIMG ONLY:',out)
    print(f'BOOTIMG readback length: 0x{len(data):X}; SYSTEM readback length: 0x1000 (compare SYSTEM-first4096.bin, NEVER flash it)')
    print('See READBACK-PL.txt. New error marker: V32 EMBEDFIX (RO). Hardware unverified.')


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
    except (OSError,ValueError,AssertionError,lzma.LZMAError) as e:sys.exit('EMBEDFIX aborted safely: '+str(e))
