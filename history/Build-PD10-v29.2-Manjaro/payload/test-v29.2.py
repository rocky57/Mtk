#!/usr/bin/env python3
from pathlib import Path
p=Path(__file__).parent
s=(p/'regulator-mt6329-pd10.c').read_text()
assert '.set_voltage_sel=pd10_rail_set_voltage_sel' in s
assert 'data->constraints.apply_uV=false' in s and '.of_match=' not in s
assert 'config.of_node=child;config.init_data=data' in s
assert 'case VMCH: mask=BIT(4)' in s and 'case VGP: mask=BIT(3)' in s
assert 'case VGP2: mask=BIT(2)' in s and 'case VUSB: reg=3;mask=BIT(1)' in s
assert s.index('if(on||(v&(SW_EN|ON_CTRL)))')<s.index('regmap_update_bits(m,reg,VSEL,sel<<4)')
assert 'if(((v&VSEL)>>4)!=sel)return -EIO' in s
assert '.disable=' not in s and 'PD10 PMIC READY: 4 rails registered' in s
sd=(p/'pd10-msdc-pio.c').read_text();touch=(p/'pd10-gt827.c').read_text()
assert sd.index('regulator_set_voltage(h->vqmmc,3300000,3300000)')<sd.index('regulator_enable(h->vqmmc)')
assert sd.index('regulator_set_voltage(h->vmmc,3300000,3300000)')<sd.index('regulator_enable(h->vmmc)')
assert touch.index('regulator_set_voltage(t->supply,3000000,3000000)')<touch.index('regulator_enable(t->supply)')
assert 'screen_status' in (p/'init').read_text()
assert 'musb_ep_select(musb->mregs,0)' in (p/'ports/v29/musb/pd10-musb.c').read_text()
print('PASS: PMIC source checks, per-consumer voltage ordering, live-rail guards, stock status mapping, MUSB regression and compact screen')
