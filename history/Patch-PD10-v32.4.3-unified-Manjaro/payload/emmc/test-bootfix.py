#!/usr/bin/env python3
import gzip,hashlib,importlib.util,stat,struct,subprocess,tempfile
from pathlib import Path
p=Path(__file__).resolve().parent
s=importlib.util.spec_from_file_location('bootfix',p/'bootfix.py');m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
def bad(fn):
    try:fn()
    except (ValueError,AssertionError):return
    raise AssertionError('unsafe input accepted')
init=(p/'bootfix-init').read_bytes()
subprocess.run(['sh','-n',str(p/'bootfix-init')],check=True)
# Construct the actual MTK legacy shape with an empty gzip ramdisk and 64KiB envelope.
pg=2048;k=bytearray(4096);k[:4]=bytes.fromhex('88168858');struct.pack_into('<I',k,4,len(k)-512);k[8:14]=b'KERNEL';k[512+36:512+40]=bytes.fromhex('18286f01')
r=bytearray(512+65536);r[:4]=bytes.fromhex('88168858');struct.pack_into('<I',r,4,65536);r[8:14]=b'ROOTFS';r[512:]=gzip.compress(m.record('TRAILER!!!'),mtime=0).ljust(65536,b'\0')
h=bytearray(pg);h[:8]=b'ANDROID!';struct.pack_into('<10I',h,8,len(k),0x10008000,len(r),0x11000000,0,0x10f00000,0x10000100,pg,0,0)
h[576:596]=hashlib.sha1(k+struct.pack('<I',len(k))+r+struct.pack('<I',len(r))+struct.pack('<I',0)).digest()
orig=bytes(h)+bytes(k)+bytes(r).ljust(((len(r)+pg-1)//pg)*pg,b'\0')
config='CONFIG_BLK_DEV_INITRD=y\nCONFIG_RD_GZIP=y\n# CONFIG_INITRAMFS_FORCE is not set\n'
for cfg in (config,config.replace('CONFIG_RD_GZIP=y','# CONFIG_RD_GZIP is not set')):
    out=m.patch_boot(orig,init,cfg)
    assert len(out)==len(orig) and out[pg:pg+len(k)]==k
    assert out!=orig
bad(lambda:m.patch_boot(orig,init,config+'CONFIG_INITRAMFS_FORCE=y\n'))
bad(lambda:m.patch_boot(orig,init,''))
bad(lambda:m.patch_boot(orig[:576]+b'0'*20+orig[596:],init,config))
bad(lambda:m.patch_boot(orig,b'wrong',config))
bad(lambda:m.patch_boot(orig,init+b'x'*65536,config.replace('CONFIG_RD_GZIP=y','# CONFIG_RD_GZIP is not set')))
# Read-only guards and exact physical/legacy addresses; no writes to the disk.
t=init.decode();assert 'emmc_state_rw=0' in t and '--setrw' not in t and 'attach-state' not in t
assert 'read_super 96032' in t and 'read_super 108320' in t
assert 'cmp /pd10-lower/etc/pd10-system-id /pd10-system-id' in t and 'PD10_EMMC_STATE=ram' in t
assert '2>/pd10-attach.err' in t and 'mount -t squashfs -o ro' in t
assert 96032*512==0x02ee4000 and 108320*512==0x034e4000
print('PASS: bootfix exact kernel preservation, legacy ramdisk, raw/gzip newc, SHA1, failure guards, read-only offset policy')
# End-to-end host repack of a synthetic published pair, including manifest,
# real 512 MiB length, state header, output, and repeat without mutation.
with tempfile.TemporaryDirectory() as d:
    work=Path(d)/'TabletOS-Nano-PD10-v29.2-test';pair=work/'out-v32.2-unified';pair.mkdir(parents=True)
    boot=pair/'boot-pd10-nano-v32.2-EXPERIMENTAL.img';boot.write_bytes(orig)
    system=pair/'system-pd10-nano-v32.2.img'
    data=m.record('TRAILER!!!');marker=hashlib.sha256(data).hexdigest()
    (pair/'system-rootfs.cpio').write_bytes(data);(pair/'system-id.txt').write_text(marker+'\n');(pair/'kernel.config').write_text(config)
    sh=bytearray(96);sh[:4]=b'hsqs';struct.pack_into('<HH',sh,28,4,0);struct.pack_into('<Q',sh,40,4096)
    sb=bytearray(1024);sb[56:58]=b'\x53\xef';struct.pack_into('<I',sb,24,2);struct.pack_into('<I',sb,4,m.fs.STATE_SIZE//4096)
    struct.pack_into('<III',sb,92,4,0x42,3);sb[104:120]=bytes.fromhex(marker[:32]);sb[120:130]=b'PD10_STATE'
    with system.open('wb') as f:f.truncate(m.fs.CAP);f.write(sh);f.seek(m.fs.STATE_OFFSET+1024);f.write(sb)
    paths=(boot,system,pair/'system-rootfs.cpio',pair/'system-id.txt',pair/'kernel.config')
    hashes={x:m.sha_file(x) for x in paths}
    (pair/'SHA256SUMS').write_text(''.join(f'{v}  {x.name}\n' for x,v in hashes.items()))
    assert m.find_pair(Path(d),'32.2')==pair
    assert m.find_pair(pair,'32.2')==pair
    m.make(pair,'32.2');out=work/'out-v32.2-bootfix'/'boot-pd10-nano-v32.2-BOOTFIX-RO-EXPERIMENTAL.img'
    assert out.read_bytes()==m.patch_boot(orig,init,config)
    assert all(m.sha_file(x)==h for x,h in hashes.items())
    (pair/'system-id.txt').write_text('0'*64+'\n');bad(lambda:m.make(pair,'32.2'))
    print('PASS: complete offline repack, original published pair unchanged, bad manifest rejected (synthetic SYSTEM)')
