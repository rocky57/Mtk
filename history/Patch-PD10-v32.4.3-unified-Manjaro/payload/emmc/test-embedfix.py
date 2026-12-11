#!/usr/bin/env python3
import gzip, hashlib, lzma, stat, struct, tempfile
from pathlib import Path
import embedfix as m
from bootfix import record

def bad(fn):
    try:fn()
    except (ValueError, AssertionError, lzma.LZMAError):return
    raise AssertionError('unsafe input accepted')

p=Path(__file__).resolve().parent
init=(p/'embedded-init').read_bytes()
assert len(init)<4385 and b'V32 EMBEDFIX' in init and b'emmc_state_rw=0' in init and b'attach-state' not in init and b'--setrw' not in init
old=(p/'init').read_bytes()
assert m.OLD_ERROR in old and len(init)<len(old)
archive=record('TRAILER!!!');marker=hashlib.sha256(archive).hexdigest()
files={name:(stat.S_IFDIR|0o755,b'') for name in ('bin','lib','lib/pd10','dev','proc','sys','pd10-lower','pd10-state','pd10-root')}
files.update({name:(stat.S_IFCHR|0o600,b'') for name in ('dev/console','dev/null')})
files.update({name:(stat.S_IFREG|0o755,b'ELF-fixture\x00'*100) for name in ('bin/busybox','bin/pd10-stage','lib/pd10/clk-mt6575-pd10.ko','lib/pd10/gpio-mt6575-pd10.ko','lib/pd10/pd10-extra-mmc.ko','lib/pd10/pd10-mt6575-display.ko')})
files['init']=(stat.S_IFREG|0o755,old);files['pd10-system-id']=(stat.S_IFREG|0o444,(marker+'\n').encode())
cpio=b''.join(record(n,b,mode,i+1) for i,(n,(mode,b)) in enumerate(files.items()))+record('TRAILER!!!',ino=20)
raw=b'\x11\x22\x33\x44'*200+b'070701\x00'+cpio+b'\x99'*4096
at,end,e,a,b=m.find_stage(raw,marker)
new=m.rewrite_stage(raw,marker,init)
assert new[:a]==raw[:a] and new[b:]==raw[b:] and new[a:a+len(init)]==init
bad(lambda:m.rewrite_stage(raw,'0'*64,init))
bad(lambda:m.rewrite_stage(raw,marker,init+b'X'*10000+b'\n'))
bad(lambda:m.find_stage(raw+cpio,marker))
filters=[{'id':lzma.FILTER_ARM},{'id':lzma.FILTER_LZMA2,'dict_size':32*1024**2}]
compressed=lzma.compress(raw,check=lzma.CHECK_CRC32,filters=filters)
# Preserve original trailer address; exercise padding already present in slot.
head=bytearray(1024);head[36:40]=bytes.fromhex('18286f01');head[80:86]=m.XZ_MAGIC
z=bytes(head)+compressed+b'\0'*1024+struct.pack('<I',len(raw))+b'\x88'*32
assert m.xz_slot(z)==(1024,1024+len(compressed)+1024,raw)
dtb=bytes.fromhex('d00dfeed')+struct.pack('>I',12)+b'\0'*4
pg=2048;k=bytearray(512);k[:4]=bytes.fromhex('88168858');struct.pack_into('<I',k,4,len(z)+len(dtb));k[8:14]=b'KERNEL';k=bytes(k)+z+dtb
r=bytearray(512+65536);r[:4]=bytes.fromhex('88168858');struct.pack_into('<I',r,4,65536);r[8:14]=b'ROOTFS';r[512:]=gzip.compress(record('TRAILER!!!'),mtime=0).ljust(65536,b'\0')
h=bytearray(pg);h[:8]=b'ANDROID!';struct.pack_into('<10I',h,8,len(k),0x10008000,len(r),0x11000000,0,0x10f00000,0x10000100,pg,0,0)
h[576:596]=hashlib.sha1(k+struct.pack('<I',len(k))+r+struct.pack('<I',len(r))+struct.pack('<I',0)).digest()
orig=bytes(h)+bytes(k).ljust((len(k)+pg-1)//pg*pg,b'\0')+bytes(r).ljust((len(r)+pg-1)//pg*pg,b'\0')
config='CONFIG_KERNEL_XZ=y\nCONFIG_INITRAMFS_COMPRESSION_NONE=y\n'
out=m.patch_boot(orig,z,dtb,config,marker,init)
assert out!=orig and len(out)==len(orig)
assert m.xz_slot(out[pg+512:pg+512+len(z)])[2]==new
bad(lambda:m.patch_boot(orig,z,dtb,'CONFIG_KERNEL_GZIP=y\n',marker,init))
bad(lambda:m.patch_boot(orig,z,dtb,config,'0'*64,init))
bad(lambda:m.patch_boot(orig,z,dtb+b'\0',config,marker,init))
print('PASS: embedded exact CPIO replacement, XZ roundtrip, fixed trailer and image layout; wrong marker/config/archive rejected')
with tempfile.TemporaryDirectory() as d:
    work=Path(d)/'TabletOS-Nano-PD10-v29.2-test';pair=work/'out-v32.2-unified';pair.mkdir(parents=True)
    boot=pair/'boot-pd10-nano-v32.2-EXPERIMENTAL.img';boot.write_bytes(orig)
    system=pair/'system-pd10-nano-v32.2.img'
    (pair/'system-rootfs.cpio').write_bytes(archive);(pair/'system-id.txt').write_text(marker+'\n');(pair/'kernel.config').write_text(config)
    (pair/'zImage').write_bytes(z);(pair/'unified.dtb').write_bytes(dtb)
    sh=bytearray(96);sh[:4]=b'hsqs';struct.pack_into('<HH',sh,28,4,0);struct.pack_into('<Q',sh,40,4096)
    sb=bytearray(1024);sb[56:58]=b'\x53\xef';struct.pack_into('<I',sb,24,2);struct.pack_into('<I',sb,4,m.old.fs.STATE_SIZE//4096)
    struct.pack_into('<III',sb,92,4,0x42,3);sb[104:120]=bytes.fromhex(marker[:32]);sb[120:130]=b'PD10_STATE'
    with system.open('wb') as f:f.truncate(m.old.fs.CAP);f.write(sh);f.seek(m.old.fs.STATE_OFFSET+1024);f.write(sb)
    paths=(boot,system,pair/'system-rootfs.cpio',pair/'system-id.txt',pair/'kernel.config',pair/'zImage',pair/'unified.dtb')
    hashes={x:m.sha_file(x) for x in paths};(pair/'SHA256SUMS').write_text(''.join(f'{v}  {x.name}\n' for x,v in hashes.items()))
    m.make(pair,'32.2');dest=work/'out-v32.2-embedfix';result=dest/'boot-pd10-nano-v32.2-EMBEDFIX-RO-EXPERIMENTAL.img'
    assert result.read_bytes()==out and (dest/'SYSTEM-first4096.bin').read_bytes()==bytes(sh).ljust(4096,b'\0')
    assert all(m.sha_file(x)==h for x,h in hashes.items())
    print('PASS: offline BOOT-only production path on synthetic published pair; original pair unchanged')
