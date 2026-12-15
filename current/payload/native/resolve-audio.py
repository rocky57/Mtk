#!/usr/bin/env python3
"""Select a live-validated or source-derived PD10 profile without conflating them."""
import argparse, contextlib, hashlib, importlib.util, re, sys, tempfile
from pathlib import Path
spec=importlib.util.spec_from_file_location('pd10_profile',Path(__file__).with_name('audio-profile.py'))
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
HEADER='pd10-audio-profile.h'; REGS='pd10-audio-profile-regs.h'
SOURCE='pd10-audio-source-profile.h'
SOURCE_KIND='SOURCE_DERIVED_UNVERIFIED'
LIVE_KIND='LIVE_CAPTURE_VALIDATED_OUTPUT_UNVERIFIED'
DISABLED_KIND='DIAGNOSTIC_ONLY'
SOURCE_HEADER=('/* Source-derived playback candidate; hardware output unverified. */\n'
               '#define PD10_AUDIO_PROFILE_READY 1\n'
               '#define PD10_AUDIO_PROFILE_SOURCE 1\n'
               '#define PD10_AUDIO_RATE 48000\n')
DISABLED_HEADER=('/* Native playback disabled by the selected build mode. */\n'
                 '#define PD10_AUDIO_PROFILE_READY 0\n'
                 '#define PD10_AUDIO_RATE 48000\n')

def write_changed(path,body):
    path.parent.mkdir(parents=True,exist_ok=True)
    if not path.is_file() or path.read_text()!=body:path.write_text(body)

def check_source(path):
    # This is checked-in executable driver code, not a purported device capture.
    # Its exact bytes are hashed in the ARM build report and published manifest.
    text=path.read_text()
    for macro,value in (('PD10_AUDIO_SOURCE_PROFILE_VERSION','1'),
                        ('PD10_AUDIO_SOURCE_PROFILE_RATE','48000')):
        if not re.search(r'^#define '+macro+r' '+value+r'$',text,re.M):
            raise ValueError('unsupported or incomplete source-derived audio profile: '+macro)
    ready=re.search(r'^#define PD10_AUDIO_SOURCE_PCM_READY ([01])$',text,re.M)
    if not ready:raise ValueError('source-derived profile lacks explicit normal PCM readiness')
    return int(ready.group(1))

def from_source(patch):
    out=patch/'module'
    ready=check_source(out/SOURCE)
    write_changed(out/HEADER,SOURCE_HEADER)
    # A previous live table must never accidentally be used by the source path.
    (out/REGS).unlink(missing_ok=True)
    print('SELECTED: source-derived audio candidate; '+SOURCE_KIND+
          f'; PCM_ROUTE_READY={ready}; audible output is unverified.',file=sys.stderr)

def disable(patch):
    write_changed(patch/'module'/HEADER,DISABLED_HEADER)
    (patch/'module'/REGS).unlink(missing_ok=True)

def from_capture(path,out):
    rate,a=m.validate([f.read_text(errors='replace') for f in sorted(path.glob('audio-playing-*.txt'))],(path/'audio-flinger.txt').read_text(errors='replace'))
    with contextlib.redirect_stdout(sys.stderr):m.emit(rate,a,out)

def check_live_headers(hdr,regs):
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
        t=Path(td)
        with contextlib.redirect_stdout(sys.stderr):m.emit(int(mat.group(1)),a,t)
        if (t/HEADER).read_text()!=hdr or (t/REGS).read_text()!=regs: raise ValueError('unexpected generated register table')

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
    check_live_headers(hdr,regs)
    out.mkdir(parents=True,exist_ok=True)
    for name,body in ((HEADER,hdr),(REGS,regs)):
        write_changed(out/name,body)

def selected_kind(patch):
    """Validate the selected compile branch; do not infer playback success."""
    out=patch/'module';hdr=(out/HEADER).read_text()
    if hdr==SOURCE_HEADER:
        check_source(out/SOURCE)
        if (out/REGS).exists():raise ValueError('source profile retains an unexpected live register table')
        return SOURCE_KIND
    if re.search(r'^#define PD10_AUDIO_PROFILE_READY 0$',hdr,re.M):
        return DISABLED_KIND
    check_live_headers(hdr,(out/REGS).read_text())
    return LIVE_KIND

def pcm_ready(patch):
    kind=selected_kind(patch)
    if kind==SOURCE_KIND:return check_source(patch/'module'/SOURCE)
    return int(kind==LIVE_KIND)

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

def select(work,patch,mode,capture=None):
    """One policy for the wrapper and direct builder; source mode is explicit."""
    if mode=='live':mode='1'
    if mode not in ('auto','source','0','1'):raise ValueError('audio mode must be auto, source, live, 0, or 1')
    if mode=='0':
        disable(patch);return 0
    if capture:
        if not choose(work,patch,capture):raise ValueError('explicit PD10_STOCK_AUDIO is not a valid active profile')
    elif mode=='source':
        from_source(patch)
    elif not choose(work,patch):
        if mode=='1':raise ValueError('audio mode live/1 requires a validated live profile; use source for the source-derived candidate')
        disable(patch)
        print('WARNING: auto found no validated live profile; diagnostic audio only.',file=sys.stderr)
        return 0
    selected_kind(patch)
    return 1

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('work',type=Path);a.add_argument('patch',type=Path);a.add_argument('--capture')
    g=a.add_mutually_exclusive_group()
    g.add_argument('--select',choices=('auto','source','live','0','1'))
    g.add_argument('--describe',action='store_true')
    g.add_argument('--pcm-ready',action='store_true')
    a=a.parse_args()
    try:
        if a.describe or a.pcm_ready:
            if a.capture:raise ValueError('profile inspection cannot be combined with --capture')
            print(selected_kind(a.patch) if a.describe else pcm_ready(a.patch))
        elif a.select is not None:print(select(a.work,a.patch,a.select,a.capture))
        else:sys.exit(0 if choose(a.work,a.patch,a.capture) else 1)
    except (ValueError,OSError) as exc:
        print('ERROR: '+str(exc),file=sys.stderr);sys.exit(1)
