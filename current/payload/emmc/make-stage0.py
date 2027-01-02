#!/usr/bin/env python3
from pathlib import Path
import hashlib,sys
p=Path(sys.argv[1]);archive=Path(sys.argv[2]);data=archive.read_bytes()
base=p/'unified-rootfs.list'
# Explicitly select only bootstrap dependencies from the already-verified full manifest.
need={'/bin/busybox','/lib/pd10/clk-mt6575-pd10.ko','/lib/pd10/gpio-mt6575-pd10.ko','/lib/pd10/pd10-extra-mmc.ko','/lib/pd10/pd10-mt6575-display.ko'}
entries={}
for line in base.read_text().splitlines():
    a=line.split()
    if len(a)>1 and a[1] in need:
        assert a[0]=='file' and len(a)>=6 and a[1] not in entries,line
        entries[a[1]]=' '.join(a[:6])
assert set(entries)==need, 'Bootstrap dependency missing: '+str(need-set(entries))
(p/'emmc/system-id.txt').write_text(hashlib.sha256(data).hexdigest()+'\n')
lines=['dir '+d+' 0755 0 0' for d in ('/bin','/lib','/lib/pd10','/dev','/proc','/sys','/pd10-lower','/pd10-state','/pd10-root')]
lines+=['nod /dev/console 0600 0 0 c 5 1','nod /dev/null 0666 0 0 c 1 3']
lines+=list(entries.values())
lines += [f'file /init {p}/emmc/init 0755 0 0',f'file /bin/pd10-stage {p}/emmc/pd10-stage 0755 0 0',f'file /pd10-system-id {p}/emmc/system-id.txt 0444 0 0']
history=p/'emmc/prior-state.ids'
if history.exists():
    import re
    if not re.fullmatch(rb'([0-9a-f]{64}\n){1,30}',history.read_bytes()):
        raise ValueError('Bad prior state identifier list')
    lines.append(f'file /pd10-prior-state.ids {history} 0444 0 0')
(p/'emmc/stage0.list').write_text('\n'.join(lines)+'\n')
print('PASS: stage0 includes exact original BusyBox and only four hardware modules')
