#!/usr/bin/env python3
from pathlib import Path
import subprocess
p=Path(__file__).resolve().parents[1]
b=(p/'rebuild.sh').read_text();i=(p/'init').read_text();c=(p/'cache/prepare-cache.sh').read_text()
assert 'PD10_IMAGE_MODE:-emmc' in b and '.pd10-recovery-cache-' in c
assert 'pd10_copy_changed "$stage/system-rootfs.cpio" "$bootstrap"' in b
assert 'cmp "$bootstrap" linux/usr/initramfs_inc_data' in b
assert 'pd10_pack_recovery /work/pack-v22.py' in b
assert 'pd10_pack_recovery "$p/emmc/pack-normal.py"' in b
assert 'out-v32.6-recovery' in b and 'out-v32.6-candidate' in b
assert 'emmc_state_rw=1' not in i
assert 'static bool emmc_state_rw;' in (p/'module/pd10-extra-mmc.c').read_text()
subprocess.run(['bash','-n',str(p/'rebuild.sh')],check=True)
print('PASS: full RAM root, original Recovery packer, independent cache, default eMMC RO and separate artifact routing (source checks)')
