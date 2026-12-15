#!/usr/bin/env python3
"""Resolver policy tests; synthetic fixtures cannot establish audible output."""
import hashlib, importlib.util, subprocess, sys, tempfile
from pathlib import Path

spec=importlib.util.spec_from_file_location('resolve',Path(__file__).with_name('resolve-audio.py'))
r=importlib.util.module_from_spec(spec);spec.loader.exec_module(r)

def fails(call):
    try:call()
    except (ValueError,OSError):return
    raise AssertionError('invalid audio profile unexpectedly accepted')

def manifest(directory,names):
    (directory/'SHA256SUMS').write_text(''.join(hashlib.sha256((directory/name).read_bytes()).hexdigest()+'  '+name+'\n' for name in names))

with tempfile.TemporaryDirectory() as t:
    w=Path(t);p=w/'patch-v31.2-unified'
    (p/'native').mkdir(parents=True);(p/'module').mkdir()
    def cli(*args,ok=True):
        out=subprocess.run([sys.executable,str(Path(r.__file__)),str(w),str(p),*args],capture_output=True,text=True)
        assert (out.returncode==0)==ok,(args,out)
        return out
    assert not r.choose(w,p)
    assert r.select(w,p,'auto')==0 and r.selected_kind(p)==r.DISABLED_KIND
    fails(lambda:r.select(w,p,'1'))
    fails(lambda:r.select(w,p,'live'))
    fails(lambda:r.select(w,p,'source'))
    # Selection-only fixture: not register evidence or a compilable driver.
    source=p/'module'/r.SOURCE
    source.write_text('/* Resolver fixture only. */\n#define PD10_AUDIO_SOURCE_PROFILE_VERSION 1\n#define PD10_AUDIO_SOURCE_PROFILE_RATE 48000\n#define PD10_AUDIO_SOURCE_PCM_READY 0\n')
    (p/'module'/r.REGS).write_text('stale live register table')
    assert cli('--select','source').stdout=='1\n'
    assert not (p/'module'/r.REGS).exists()
    assert not (p/'native'/'last-profile-path').exists()
    assert cli('--describe').stdout==r.SOURCE_KIND+'\n'
    assert cli('--pcm-ready').stdout=='0\n'
    pending_source=source.read_text()
    source.write_text(pending_source.replace('PCM_READY 0','PCM_READY 1'))
    assert cli('--pcm-ready').stdout=='1\n' and cli('--describe').stdout==r.SOURCE_KIND+'\n'
    source.write_text(pending_source)
    assert 'active stock PCM capture' not in (p/'module'/r.HEADER).read_text()
    # Source code cannot silently change legacy auto/forced-live modes.
    assert r.select(w,p,'auto')==0 and r.selected_kind(p)==r.DISABLED_KIND
    fails(lambda:r.select(w,p,'1'))
    r.select(w,p,'source')
    selected=(p/'module'/r.HEADER).read_bytes();source_text=source.read_text()
    for bad in (source_text.replace('VERSION 1','VERSION 2'),source_text.replace('RATE 48000','RATE 44100'),''):
        source.write_text(bad)
        fails(lambda:r.select(w,p,'source'))
        assert (p/'module'/r.HEADER).read_bytes()==selected
    source.write_text(source_text)
    (p/'module'/r.REGS).write_text('unexpected live table')
    fails(lambda:r.selected_kind(p))
    r.select(w,p,'source')
    # Source output cannot become a checksummed live cache by supplying fake
    # live-table bytes and recomputing the published manifest.
    source_out=w/'out-v32-source';source_out.mkdir()
    (source_out/r.HEADER).write_text(r.SOURCE_HEADER)
    (source_out/r.REGS).write_text('fake live table')
    (source_out/'build-report.txt').write_text('native audio=1 (48000 Hz)\nAUDIO_PROFILE_KIND=SOURCE_DERIVED_UNVERIFIED\n')
    manifest(source_out,[r.HEADER,r.REGS,'build-report.txt'])
    assert not r.choose(w,p)
    assert cli('--select','source','--capture',str(w/'missing'),ok=False).stdout==''
    assert r.select(w,p,'0',str(w/'missing'))==0
    old=w/'patch-v30.18-unified';(old/'native').mkdir(parents=True)
    (old/'native'/'last-profile-path').write_text(str(w/'nonexistent'))
    assert not r.choose(w,p)

    capture=w/'pd10-active-audio-test';capture.mkdir()
    a={k:0 for k in r.m.AFE|r.m.ABB}
    a.update(AFE_DAC_CON0=3,AFE_DL1_BASE=0x10000000,AFE_DL1_CUR=0x10000040,
             AFE_DL1_END=0x10001fff,Audio_on=1,Speech_on=0,Record_on=0,
             BGS_on=0,TTY_on=0,VT_on=0,AFE_CONN3=0x570,AUDIO_LDO0=0x1030)
    (capture/'audio-flinger.txt').write_text('Output thread 0x1234:\n  Standby: no\n  Sample rate: 44100\n  Format: 1\n  Channel count: 2\n')
    for n,cur in enumerate((0x10000040,0x10000100),1):
        a['AFE_DL1_CUR']=cur
        (capture/f'audio-playing-{n}.txt').write_text('\n'.join(f'{k} = 0x{v:x}' for k,v in a.items()))
    assert r.choose(w,p);assert '44100' in (p/'module'/r.HEADER).read_text()
    assert r.choose(w,p,str(capture));assert not r.choose(w,p,str(w/'missing'))
    assert r.selected_kind(p)==r.LIVE_KIND
    assert cli('--pcm-ready').stdout=='1\n'
    assert cli('--select','1').stdout=='1\n'
    assert cli('--select','live').stdout=='1\n'
    # Explicit live data override a source default; invalid explicit data fail.
    assert cli('--select','source','--capture',str(capture)).stdout=='1\n'
    assert r.selected_kind(p)==r.LIVE_KIND
    r.select(w,p,'source')
    assert r.selected_kind(p)==r.SOURCE_KIND
    assert r.choose(w,p) and r.selected_kind(p)==r.LIVE_KIND
    # Idle or stationary samples are still rejected by the original validator.
    moving=(capture/'audio-playing-2.txt').read_text()
    (capture/'audio-playing-2.txt').write_text((capture/'audio-playing-1.txt').read_text())
    assert cli('--select','source','--capture',str(capture),ok=False).stdout==''
    (capture/'audio-playing-2.txt').write_text(moving)

    published=w/'out-v30.19-unified';published.mkdir();r.from_capture(capture,published)
    (published/'build-report.txt').write_text('USB speed=full; native audio=1 (44100 Hz); WLAN stack=1\n')
    names=[r.HEADER,r.REGS,'build-report.txt'];manifest(published,names)
    for f in capture.iterdir():f.unlink()
    capture.rmdir();assert r.choose(w,p)
    (published/r.REGS).write_text((published/r.REGS).read_text()+'unexpected\n')
    assert not r.choose(w,p)
    # Even a recomputed checksum cannot bless injected generated C.
    manifest(published,names)
    assert not r.choose(w,p)
with tempfile.TemporaryDirectory() as t:
    work=Path(t);patch=work/'patch-source';(patch/'native').mkdir(parents=True)
    (patch/'module').mkdir()
    actual=Path(r.__file__).resolve().parents[1]/'module'/r.SOURCE
    (patch/'module'/r.SOURCE).write_bytes(actual.read_bytes())
    assert r.select(work,patch,'source')==1
    assert r.selected_kind(patch)==r.SOURCE_KIND and r.pcm_ready(patch)==1
    assert not (patch/'module'/r.REGS).exists()
    assert not (patch/'native'/'last-profile-path').exists()
print('PASS: explicit source selection, truthful provenance, source/live cache separation, mode transitions, clean CLI outputs, live validation and tamper rejection (synthetic policy fixtures; no ARM or hardware test).')
