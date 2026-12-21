#!/usr/bin/env python3
import os, subprocess, tempfile
from pathlib import Path
P=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'health.c'; exe=Path(d)/'health'
 p.write_text(r"""
#include <assert.h>
#include "pd10-ncp1851-health.h"
#include "pd10-i2c-read-policy.h"
int main(void) {
 /* Sense flags: an idle/disabled NTC must never produce a healthy battery. */
 assert(pd10_ncp1851_health(0,0)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(128,0)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,16)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,32)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,128)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,160)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,7)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(0,240)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(64,0)==PD10_NCP_OVERVOLTAGE);
 assert(pd10_ncp1851_health(0,8)==PD10_NCP_OVERHEAT);
 assert(pd10_ncp1851_health(128,248)==PD10_NCP_OVERHEAT);
 /* One Linux HEALTH value: voltage fault has priority over simultaneous TSD. */
 assert(pd10_ncp1851_health(64,8)==PD10_NCP_OVERVOLTAGE);
 assert(pd10_ncp1851_health(320,8)==PD10_NCP_UNKNOWN);
 assert(pd10_ncp1851_health(64,264)==PD10_NCP_UNKNOWN);
 /* The real adapter policy allows individual sense reads, not IRQ clearing. */
 assert(pd10_aux_read_ok(0x36,8,1));
 assert(pd10_aux_read_ok(0x36,9,1));
 assert(pd10_aux_read_ok(0x36,0x0e,1));
 for(unsigned int reg=3;reg<=6;reg++)assert(!pd10_aux_read_ok(0x36,reg,1));
 assert(!pd10_aux_read_ok(0x36,8,2));
 /* Status mapping: CHG_EN=0 forces NOT_CHARGING; STATE 2..5 CHARGING, 6 FULL, 0/1/7 NOT_CHARGING. */
 for(unsigned int st=0;st<16;st++)
  assert(pd10_ncp1851_status(st<<4,0x11)==PD10_NCP_STATUS_NOT_CHARGING);
 assert(pd10_ncp1851_status(0x04,0x51)==PD10_NCP_STATUS_NOT_CHARGING);
 assert(pd10_ncp1851_status(0x19,0x51)==PD10_NCP_STATUS_NOT_CHARGING);
 assert(pd10_ncp1851_status(0x29,0x51)==PD10_NCP_STATUS_CHARGING);
 for(unsigned int st=3;st<=5;st++)
  assert(pd10_ncp1851_status(st<<4,0x51)==PD10_NCP_STATUS_CHARGING);
 assert(pd10_ncp1851_status(0x60,0x51)==PD10_NCP_STATUS_FULL);
 assert(pd10_ncp1851_status(0x70,0x51)==PD10_NCP_STATUS_NOT_CHARGING);
 for(unsigned int st=8;st<16;st++)
  assert(pd10_ncp1851_status(st<<4,0x51)==PD10_NCP_STATUS_UNKNOWN);
 assert(pd10_ncp1851_status(256,0x51)==PD10_NCP_STATUS_UNKNOWN);
 assert(pd10_ncp1851_status(0x29,256)==PD10_NCP_STATUS_UNKNOWN);
 /* Allowlisted NCP1851 write policy: ONLY stock PD10 profile + 4.20V VBAT_SET + TCHG_RST kick. */
 unsigned int wr_ok=0;
 for(unsigned int reg=0;reg<256;reg++)for(unsigned int val=0;val<256;val++){
  int ok=pd10_ncp1851_write_ok(0x36,reg,val);
  int exp=(reg==0x01&&(val==0x4c||val==0x4e))||(reg==0x02&&val==0x23)||(reg==0x0e&&val==0x24)||(reg==0x0f&&val==0x66)||(reg==0x10&&val==0x77);
  assert(ok==exp);
  if(ok)wr_ok++;
  assert(!pd10_ncp1851_write_ok(0x18,reg,val));
  assert(!pd10_ncp1851_write_ok(0x60,reg,val));
 }
 assert(wr_ok==6);
 /* Explicit safety guards: OTG, REG_RST, WDTO_DIS, CHGTO_DIS, FCTRY_MOD, VBAT_SET != 4.20V, IRQ banks denied. */
 assert(!pd10_ncp1851_write_ok(0x36,0x01,0x4c|0x80));
 assert(!pd10_ncp1851_write_ok(0x36,0x01,0x4c|0x20));
 assert(!pd10_ncp1851_write_ok(0x36,0x02,0x23|0x80));
 assert(!pd10_ncp1851_write_ok(0x36,0x02,0x23|0x40));
 assert(!pd10_ncp1851_write_ok(0x36,0x02,0x23|0x08));
 assert(!pd10_ncp1851_write_ok(0x36,0x0e,0x0c));
 assert(!pd10_ncp1851_write_ok(0x36,0x0e,0x25));
 assert(!pd10_ncp1851_write_ok(0x36,0x0e,0x28));
 for(unsigned int reg=3;reg<=6;reg++)assert(!pd10_ncp1851_write_ok(0x36,reg,0));
 /* MT6329 battery presence: valid VBAT ADC overrides floating BATON/NTC during STATE=4. */
 assert(pd10_mt6329_battery_present(0,3850)==1);
 assert(pd10_mt6329_battery_present(0,2500)==1);
 assert(pd10_mt6329_battery_present(0,4600)==1);
 assert(pd10_mt6329_battery_present(-1,3900)==1);
 assert(pd10_mt6329_battery_present(0,2499)==0);
 assert(pd10_mt6329_battery_present(0,4601)==0);
 assert(pd10_mt6329_battery_present(0,-1)==0);
 assert(pd10_mt6329_battery_present(1,-1)==1);
 assert(pd10_mt6329_battery_present(-1,-1)==-1);
 return 0;
}
""")
 subprocess.run([os.environ.get('CC','cc'),'-std=c99','-Wall','-Wextra','-Werror','-I',str(P),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('PASS: NCP1851 voltage/thermal-shutdown faults; NTC remains unknown; IRQ banks denied')
