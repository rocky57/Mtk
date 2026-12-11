#!/usr/bin/env python3
"""Find existing verified PD10 playback data; no adb, no synthetic calibration."""
import argparse, hashlib, importlib.util, re, sys, tempfile
from pathlib import Path
spec=importlib.util.spec_from_file_location('pd10_profile',Path(__file__).with_name('audio-profile.py'))
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
HEADER='pd10-audio-profile.h'; REGS='pd10-audio-profile-regs.h'

def from_capture(path,out):
    rate,a=m.validate([f.read_text(errors='replace') for f in sorted(path.glob('audio-playing-*.txt'))],(path/'audio-flinger.txt').read_text(errors='replace'))
    m.emit(rate,a,out)

def from_published(path,out):
    # Only existing build outputs explicitly marked native audio=1. Verify the
    # recorded file hashes and exact generated format (including all masks).
    report=path/'build-report.txt'
    manifest={}
    for line in (path/'SHA256SUMS').read_text().splitlines():
        match=re.fullmatch(r'([0-9a-f]{64}) [ *](.+)',line)
        if match: manifest[match.group(2)]=match.group(1)
    for name in (HEADER,REGS,'build-report.txt'):
        data=(path/name).read_bytes()
        if hashlib.sha256(data).hexdigest()!=manifest.get(name): raise ValueError('missing/mismatched published checksum')
    if not re.search(r'native audio=1 \((44100|48000) Hz\)',report.read_text()): raise ValueError('native audio was not enabled')
    hdr=(path/HEADER).read_text();regs=(path/REGS).read_text()
    mat=re.fullmatch(r'/\* Generated from active stock PCM capture \*/\n#define PD10_AUDIO_PROFILE_READY 1\n#define PD10_AUDIO_RATE (44100|48000)\n',hdr)
    if not mat: raise ValueError('unexpected header')
    a={}
    for off,mask,value,key in re.findall(r' \{0x([0-9a-f]+),0x([0-9a-f]+),0x([0-9a-f]+)\}, /\* ([A-Za-z0-9_]+) \*/',regs):
        known=(m.AFE|m.ABB).get(key)
        if known is None or known!=(int(off,16),int(mask,16)) or int(value,16)&~int(mask,16) or key in a: raise ValueError('unexpected register')
        a[key]=int(value,16)
    if set(a)!=set(m.AFE)|set(m.ABB): raise ValueError('incomplete register table')
    if not any(a[f'AFE_CONN{i}'] for i in range(5)) or not any(a[f'AUDIO_LDO{i}'] for i in range(3)): raise ValueError('invalid audio route')
    with tempfile.TemporaryDirectory() as td:
        # Re-emit and compare bytes: no injected code, unexpected registers or masks.
        t=Path(td);m.emit(int(mat.group(1)),a,t)
        if (t/HEADER).read_text()!=hdr or (t/REGS).read_text()!=regs: raise ValueError('unexpected generated register table')
    out.mkdir(parents=True,exist_ok=True)
    for name,body in ((HEADER,hdr),(REGS,regs)):
        dest=out/name
        if not dest.is_file() or dest.read_text()!=body:dest.write_text(body)

def choose(work,patch,explicit=None):
    out=patch/'module'; seen=set()
    def attempt(path,kind):
        try:
            path=path.resolve(strict=True)
            if (path,kind) in seen:return False
            seen.add((path,kind))
            (from_capture if kind=='capture' else from_published)(path,out)
            print(f'PASS: reused verified PD10 audio {kind}: {path}',file=sys.stderr)
            if kind=='capture': (patch/'native'/'last-profile-path').write_text(str(path)+'\n')
            return True
        except (ValueError,OSError) as exc:
            print(f'SKIP audio {kind} {path}: {exc}',file=sys.stderr);return False
    if explicit:return attempt(Path(explicit),'capture')
    patches=sorted(work.glob('patch-v*'),key=lambda x:x.stat().st_mtime,reverse=True)
    for d in [patch]+patches:
        try: hint=(d/'native'/'last-profile-path').read_text().strip()
        except OSError: continue
        if hint and attempt(Path(hint),'capture'):return True
    for d in sorted(work.glob('pd10-active-audio-*'),key=lambda x:x.stat().st_mtime,reverse=True):
        if attempt(d,'capture'):return True
    for d in sorted(work.glob('out-v*'),key=lambda x:x.stat().st_mtime,reverse=True):
        if (d/HEADER).is_file() and (d/REGS).is_file() and attempt(d,'published'):return True
    return False
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('work',type=Path);a.add_argument('patch',type=Path);a.add_argument('--capture');a=a.parse_args()
    sys.exit(0 if choose(a.work,a.patch,a.capture) else 1)
