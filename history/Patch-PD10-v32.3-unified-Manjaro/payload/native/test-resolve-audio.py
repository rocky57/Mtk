#!/usr/bin/env python3
import hashlib, importlib.util, tempfile
from pathlib import Path
spec=importlib.util.spec_from_file_location('resolve',Path(__file__).with_name('resolve-audio.py'));r=importlib.util.module_from_spec(spec);spec.loader.exec_module(r)
with tempfile.TemporaryDirectory() as t:
 w=Path(t);p=w/'patch-v31.2-unified';(p/'native').mkdir(parents=True);(p/'module').mkdir()
 assert not r.choose(w,p)
 old=w/'patch-v30.18-unified';(old/'native').mkdir(parents=True);(old/'native'/'last-profile-path').write_text(str(w/'nonexistent'))
 assert not r.choose(w,p)
 capture=w/'pd10-active-audio-test';capture.mkdir()
 a={k:0 for k in r.m.AFE|r.m.ABB};a.update(AFE_DAC_CON0=3,AFE_DL1_BASE=0x10000000,AFE_DL1_CUR=0x10000040,AFE_DL1_END=0x10001fff,Audio_on=1,Speech_on=0,Record_on=0,BGS_on=0,TTY_on=0,VT_on=0,AFE_CONN3=0x570,AUDIO_LDO0=0x1030)
 (capture/'audio-flinger.txt').write_text('Output thread 0x1234:\n  Standby: no\n  Sample rate: 44100\n  Format: 1\n  Channel count: 2\n')
 for n,cur in enumerate((0x10000040,0x10000100),1):
  a['AFE_DL1_CUR']=cur;(capture/f'audio-playing-{n}.txt').write_text('\n'.join(f'{k} = 0x{v:x}' for k,v in a.items()))
 assert r.choose(w,p);assert '44100' in (p/'module'/r.HEADER).read_text()
 assert r.choose(w,p,str(capture));assert not r.choose(w,p,str(w/'missing'))
 published=w/'out-v30.19-unified';published.mkdir();r.from_capture(capture,published)
 (published/'build-report.txt').write_text('USB speed=full; native audio=1 (44100 Hz); WLAN stack=1\n')
 names=[r.HEADER,r.REGS,'build-report.txt'];(published/'SHA256SUMS').write_text(''.join(hashlib.sha256((published/name).read_bytes()).hexdigest()+'  '+name+'\n' for name in names))
 for f in capture.iterdir():f.unlink()
 capture.rmdir();assert r.choose(w,p)
 (published/r.REGS).write_text((published/r.REGS).read_text()+'unexpected\n');assert not r.choose(w,p)
print('PASS: no capture -> no profile; stale path ignored; valid existing capture and published checksummed profile reused; modified header rejected (synthetic fixtures only).')
