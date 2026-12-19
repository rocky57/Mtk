#!/usr/bin/env python3
"""Host policy regression; no hardware or actual audio asserted."""
from pathlib import Path
import os, subprocess, tempfile, shlex, re
P=Path(__file__).resolve().parent
CC=shlex.split(os.environ.get('CC','cc'))
C=r'''
#include <assert.h>
#include "hardware-key-policy.h"
int main(void){
 struct hw_key_policy s={0};
 assert(hw_key_event(&s,KEY_POWER,0,100)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,1,1000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,2,1300)==HW_NONE);
 assert(hw_key_hold(&s,2199)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,2199)==HW_TOGGLE);
 assert(hw_key_event(&s,KEY_POWER,1,3000)==HW_NONE);
 assert(hw_key_hold(&s,4200)==HW_MENU);
 assert(hw_key_hold(&s,5000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,6000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,1,7000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,8200)==HW_MENU);
 s.suppress=1;s.power_down=1;
 assert(hw_key_hold(&s,10000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,10000)==HW_NONE);
 assert(hw_key_event(&s,KEY_VOLUMEUP,1,11000)==HW_UP);
 assert(hw_key_event(&s,KEY_VOLUMEUP,2,11199)==HW_NONE);
 assert(hw_key_event(&s,KEY_VOLUMEUP,2,11200)==HW_UP);
 assert(hw_key_event(&s,KEY_VOLUMEDOWN,1,11201)==HW_DOWN);
 assert(hw_key_event(&s,KEY_VOLUMEDOWN,0,11300)==HW_NONE);
 assert(hw_key_event(&s,KEY_A,1,12000)==HW_NONE);
 for(int i=0;i<=4;i++){assert(hw_gain_step(i,1)==(i==4?4:i+1));assert(hw_gain_step(i,-1)==(i==0?0:i-1));}
 return 0;
}'''
with tempfile.TemporaryDirectory() as tmp:
 t=Path(tmp);source=t/'keys.c';source.write_text(C)
 subprocess.run(CC+['-std=c99','-Wall','-Wextra','-Werror','-I',str(P),str(source),'-o',str(t/'keys')],check=True)
 subprocess.run([str(t/'keys')],check=True)
 print('PASS: short/long Power, repeat filtering, lost synchronization and gain bounds')
 if (P.parent/'test-keypad.c').exists():
  subprocess.run(CC+['-std=c99','-Wall','-Wextra','-Werror',str(P.parent/'test-keypad.c'),'-o',str(t/'kpd')],check=True)
  subprocess.run([str(t/'kpd')],check=True)
 # Test actual exporter guard with shell stubs; no block device or mount.
 storage=P.parent/'usb-storage.sh'
 if storage.exists():
  source=storage.read_text();a=source.index('local_audio_busy() {');b=source.index('start_local() {',a)
  guard=source[a:b]
  shell=r'''set -eu
LOG=$1; BB=command; media_pid=$$; calls=0
export_audio_logs_impl() { calls=$((calls+1)); [ -e "$LOG/sd-log-export-pending" ]; }
export_kernel_logs_impl() { calls=$((calls+1)); [ -e "$LOG/sd-log-export-pending" ]; }
'''+guard+r'''
for state in PLAYING SCANNING DECODING; do
 printf 'WORKER=%s FILES=2\n' "$state" > "$LOG/audio-state.txt"
 export_audio_logs; export_kernel_logs; [ "$calls" = 0 ]
 [ ! -e "$LOG/sd-log-export-pending" ]
done
printf 'WORKER=READY FILES=2\n' > "$LOG/audio-state.txt"
: > "$LOG/audio-toggle"; export_audio_logs; [ "$calls" = 0 ]; rm "$LOG/audio-toggle"
export_audio_logs; export_kernel_logs; [ "$calls" = 2 ]; [ ! -e "$LOG/sd-log-export-pending" ]
export_audio_logs_impl() { calls=$((calls+1)); return 7; }
if export_audio_logs; then exit 90; else [ "$?" = 7 ]; fi
[ ! -e "$LOG/sd-log-export-pending" ]
export_audio_logs_impl() { media_pid=''; return 0; }
export_audio_logs; [ "$preserve_audio_requests" = 1 ]; [ ! -e "$LOG/sd-log-export-pending" ]
'''
  subprocess.run(['sh','-c',shell,'test',str(t)],check=True)
  print('PASS: SD log export defers active/queued audio and removes intent marker on failure')
