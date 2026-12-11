#!/usr/bin/env python3
"""Convert verified *live* stock PD10 playback snapshots into a restricted profile.
No register addresses/values from arbitrary input; the whitelist is fixed by the
original MT6575 audio register layout and actual PD10 stock binary.
"""
import argparse, re, sys
from pathlib import Path
AFE={"AFE_DAC_CON1":(0x14,0xffffffff),**{f"AFE_CONN{i}":(0x20+i*4,0xffffffff) for i in range(5)},"AFE_DL_SRC2_1":(0x108,0xffffffff),"AFE_DL_SRC2_2":(0x10c,0xffffffff),"AFE_DL_SDM_CON0":(0x110,0xffffffff),"AFE_SDM_GAIN_STAGE":(0x168,0xff)}
# Exact registers touched by stock LouderSPKSound (analog part only). Actual
# PCM values come from playback, not the special internal tone generator.
ABB={**{f"AUDIO_CON{i}":(0x300+i*4,0xffff) for i in range(11)},"AUDIO_CON14":(0x338,0xffff),"AUDIO_CON17":(0x344,0xffff),"AUDIO_NCP0":(0x400,0xffff),"AUDIO_NCP1":(0x404,0xffff),"AUDIO_LDO0":(0x440,0xffff),"AUDIO_LDO1":(0x444,0xffff),"AUDIO_LDO2":(0x448,0xffff),"AUDIO_GLB0":(0x480,0xffff),"AUDIO_GLB1":(0x484,0xffff),"AUDIO_REG1":(0x4c4,0xffff),"WR_PATH0":(0x100,0x8020)}
ORDER=[k for k in ABB if k.startswith('AUDIO_CON') and k not in ('AUDIO_CON9','AUDIO_CON10')]+['AUDIO_CON9','AUDIO_CON10','AUDIO_NCP0','AUDIO_NCP1','AUDIO_LDO0','AUDIO_LDO1','AUDIO_LDO2','AUDIO_GLB0','AUDIO_GLB1','AUDIO_REG1','WR_PATH0']
assert set(ORDER)==set(ABB)

def parse(s):
 return {k:int(v,0) for k,v in re.findall(r'^\s*([A-Za-z0-9_]+)\s*=\s*(0[xX][0-9a-fA-F]+|[0-9]+)',s,re.M)}

def sample_rate(s):
 # ICS AudioFlinger exposes sample rate in output/record thread blocks.
 # Only a single, unambiguous active playback rate is accepted.
 blocks=re.split(r'(?im)^(?=\s*(?:Output|Playback|Record|Input)\s+thread\b)',s)
 out=[]
 for b in blocks:
  if re.match(r'(?i)\s*(?:Output|Playback)\s+thread\b',b):
   if re.search(r'(?i)\bstandby\s*[:=]\s*(?:yes|true|1)\b',b):continue
   out.append(b)
 if not out:raise ValueError('Brak aktywnego watku wyjsciowego AudioFlinger')
 rates=set();formats=set();channels=set()
 for b in out:
  rates.update(int(x) for x in re.findall(r'(?i)\b(?:mSampleRate|sample\s*rate)\s*[:=]\s*(\d+)',b))
  formats.update(int(x,0) for x in re.findall(r'(?im)^\s*(?:mFormat|format)\s*[:=]\s*(0x[0-9a-f]+|[0-9]+)\b',b))
  channels.update(int(x,0) for x in re.findall(r'(?im)^\s*(?:mChannelCount|channel\s*count)\s*[:=]\s*(0x[0-9a-f]+|[0-9]+)\b',b))
 if len(rates)!=1 or not rates<= {44100,48000}:raise ValueError(f'Niepewna czestotliwosc wyjscia: {sorted(rates)}')
 if formats!={1} or channels!={2}:raise ValueError(f'Niepotwierdzone PCM16 stereo: format={sorted(formats)}, channels={sorted(channels)}')
 return rates.pop()

def validate(texts,flinger):
 rate=sample_rate(flinger)
 need=set(AFE)|set(ABB)|{'AFE_DAC_CON0','AFE_DL1_BASE','AFE_DL1_CUR','AFE_DL1_END','Audio_on','Speech_on','Record_on','BGS_on','VT_on','TTY_on'}
 groups={}
 for t in texts:
  a=parse(t)
  if not need<=a.keys():continue
  # DL1 only, no modem/capture/other memory interface. Stable DMA region,
  # live cursor, no idle snapshots. User confirms speaker (not headphones).
  if a['AFE_DAC_CON0']!=3 or not a['Audio_on'] or any(a[x] for x in ('Speech_on','Record_on','BGS_on','VT_on','TTY_on')):continue
  lo,cur,hi=(a[k] for k in ('AFE_DL1_BASE','AFE_DL1_CUR','AFE_DL1_END'))
  if not 0x01600000<=lo<=cur<=hi<0x1f500000 or hi-lo+1<256 or hi-lo+1>0x40000:continue
  if not (a['AUDIO_LDO0'] or a['AUDIO_LDO1'] or a['AUDIO_LDO2']) or not any(a[f'AFE_CONN{i}'] for i in range(5)):continue
  if any(a[k]>0xffffffff for k in need):continue
  keys=tuple(a[k]&m for k,(_,m) in list(AFE.items())+list(ABB.items()))
  groups.setdefault((lo,hi,keys),[]).append(a)
 for group in groups.values():
  if len({a['AFE_DL1_CUR'] for a in group})>=2:return rate,group[0]
 raise ValueError('Brak dwoch stabilnych, aktywnych zrzutow DL1 z roznym CUR. Poprzednie idle nie sa profilem.')

def emit(rate,a,out):
 out.mkdir(parents=True,exist_ok=True)
 (out/'pd10-audio-profile.h').write_text(f'/* Generated from active stock PCM capture */\n#define PD10_AUDIO_PROFILE_READY 1\n#define PD10_AUDIO_RATE {rate}\n')
 def table(name,regs,order):
  lines=[f'static const struct pd10_reg {name}[]={{']
  for k in order:
   off,mask=regs[k];lines.append(f' {{0x{off:03x},0x{mask:08x},0x{a[k]&mask:08x}}}, /* {k} */')
  if name=='pd10_afe_profile':lines.append(' {0x200,0x40000000,0}, /* disable stock internal tone mode */')
  return '\n'.join(lines+['};'])+'\n'
 (out/'pd10-audio-profile-regs.h').write_text('/* Only known MT6575 playback registers */\n'+table('pd10_afe_profile',AFE,AFE)+table('pd10_abb_profile',ABB,ORDER))
 print(f'PASS: active stock PCM profile {rate} Hz, 2 moving cursor samples, exact audio-only registers')

def main():
 p=argparse.ArgumentParser();p.add_argument('capture',type=Path);p.add_argument('output',type=Path);args=p.parse_args()
 rate,a=validate([f.read_text(errors='replace') for f in sorted(args.capture.glob('audio-playing-*.txt'))],(args.capture/'audio-flinger.txt').read_text(errors='replace'))
 emit(rate,a,args.output)
if __name__=='__main__':
 try:main()
 except (ValueError,OSError) as exc:sys.exit(f'PROFILE FAIL: {exc}')
