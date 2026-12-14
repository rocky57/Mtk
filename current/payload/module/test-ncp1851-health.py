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
 for(unsigned int reg=3;reg<=6;reg++)assert(!pd10_aux_read_ok(0x36,reg,1));
 assert(!pd10_aux_read_ok(0x36,8,2));
 return 0;
}
""")
 subprocess.run([os.environ.get('CC','cc'),'-std=c99','-Wall','-Wextra','-Werror','-I',str(P),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('PASS: NCP1851 voltage/thermal-shutdown faults; NTC remains unknown; IRQ banks denied')
