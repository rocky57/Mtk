#!/usr/bin/env python3
import importlib.util,tempfile,sys
from pathlib import Path
p=Path(__file__).parent
spec=importlib.util.spec_from_file_location('profile',p/'audio-profile.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
# Synthetic fixture solely for testing parser/compilation, never shipped as a real profile.
a={k:0 for k in m.AFE|m.ABB};a.update(AFE_DAC_CON0=3,AFE_DL1_BASE=0x10000000,AFE_DL1_CUR=0x10000040,AFE_DL1_END=0x10001fff,Audio_on=1,Speech_on=0,Record_on=0,BGS_on=0,TTY_on=0,VT_on=0,AFE_CONN3=0x570,AUDIO_LDO0=0x1030)
def dump(d):return '\n'.join(f'{k} = 0x{v:x}' for k,v in d.items())
b=dict(a,AFE_DL1_CUR=0x10000100);fl='Output thread 0x1234:\n  Standby: no\n  Sample rate: 44100\n  Format: 1\n  Channel count: 2\n'
rate,parsed=m.validate([dump(a),dump(b)],fl);assert rate==44100
for invalid in ([dump(a),dump(a)], [dump(dict(a,Audio_on=0)),dump(b)], [dump(a),dump(dict(b,AFE_DAC_CON0=7))], [dump(a),dump(dict(b,AFE_CONN3=0))], [dump(dict(a,AFE_DL1_CUR=0)),dump(b)]):
 try:m.validate(invalid,fl)
 except ValueError:pass
 else:raise AssertionError('Invalid playback accepted')
try:m.validate([dump(a),dump(b)],'Sample rate: 44100\nSample rate: 48000')
except ValueError:pass
else:raise AssertionError('Ambiguous rate accepted')
with tempfile.TemporaryDirectory() as td:
 m.emit(rate,parsed,Path(td));assert '0xd1140000' not in (Path(td)/'pd10-audio-profile-regs.h').read_text();assert 'PD10_AUDIO_RATE 44100' in (Path(td)/'pd10-audio-profile.h').read_text()
if len(sys.argv)==2:m.emit(rate,parsed,Path(sys.argv[1]))
print('PASS: live stock profile parser: moving cursor, correct active stream, stable route, ambiguous rate and idle rejection (synthetic fixture only)')
