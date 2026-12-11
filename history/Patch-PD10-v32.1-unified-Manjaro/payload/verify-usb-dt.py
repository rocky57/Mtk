#!/usr/bin/env python3
"""Verify speed on the exact controller node in the compiled DT, not just cpp."""
import re,sys
from pathlib import Path
s=Path(sys.argv[1]).read_text();speed=sys.argv[2];assert speed in ('full','high')
m=re.search(r'(?m)^\s*usb@c1210000\s*\{',s);assert m,'USB controller not found'
start=m.end();depth=1;end=start
for end in range(start,len(s)):
 if s[end]=='{':depth+=1
 if s[end]=='}':depth-=1
 if depth==0:break
assert depth==0,'Unclosed USB DT node'
node=s[start:end];assert re.search(r'dr_mode\s*=\s*"peripheral";',node)
assert re.findall(r'maximum-speed\s*=\s*"([^"]+)";',node)==[speed+'-speed'],node
print('PASS: compiled PD10 peripheral DT maximum-speed = '+speed+'-speed')
