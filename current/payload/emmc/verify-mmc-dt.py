#!/usr/bin/env python3
"""Check actual decoded DT controller-specific experimental flags."""
import re,sys
from pathlib import Path

def verify(text,emmc,sdio,wide):
    for node,dma,buswide in [('mmc@c1220000',emmc,wide),('mmc@c1240000',sdio,0)]:
        matches=re.findall(r'^\s*'+node+r'\s*\{([^{}]*)\};',text,re.M)
        if len(matches)!=1: raise ValueError(f'Expected unique {node}, got {len(matches)}')
        data=matches[0]
        for name,value in [('msdc-dma',dma),('emmc-wide',buswide)]:
            count=len(re.findall(r'^\s*yecon,'+name+r'\s*;',data,re.M))
            if count!=value: raise ValueError(f'{node}: {name} expected {value}, got {count}')
if __name__=='__main__':
    if len(sys.argv)!=5 or any(x not in ('0','1') for x in sys.argv[2:]): raise SystemExit('usage: verify-mmc-dt.py DTS EMMC_DMA SDIO_DMA EMMC_WIDE')
    verify(Path(sys.argv[1]).read_text(),*map(int,sys.argv[2:]))
    print('PASS: independent eMMC/SDIO DMA and eMMC bus-width controller flags')
