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
 assert(hw_key_hold(&s,7999)==HW_NONE);
 assert(hw_key_hold(&s,8000)==HW_POWEROFF);
 assert(hw_key_hold(&s,8500)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,9000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,1,10000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,11200)==HW_MENU);
 s.suppress=1;s.power_down=1;
 assert(hw_key_hold(&s,20000)==HW_NONE);
 assert(hw_key_event(&s,KEY_POWER,0,20000)==HW_NONE);
 assert(hw_key_event(&s,KEY_VOLUMEUP,1,21000)==HW_UP);
 assert(hw_key_event(&s,KEY_VOLUMEUP,2,21074)==HW_NONE);
 assert(hw_key_event(&s,KEY_VOLUMEUP,2,21075)==HW_UP);
 assert(hw_key_event(&s,KEY_VOLUMEDOWN,1,21201)==HW_DOWN);
 assert(hw_key_event(&s,KEY_VOLUMEDOWN,0,21300)==HW_NONE);
 assert(hw_key_event(&s,KEY_A,1,22000)==HW_NONE);
 for(int i=0;i<=HW_MAX_GAIN;i++){assert(hw_gain_step(i,1)==(i==HW_MAX_GAIN?HW_MAX_GAIN:i+1));assert(hw_gain_step(i,-1)==(i==0?0:i-1));}
 return 0;
}'''
SAVE_C=r'''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static pid_t hw_save_pid;
static int hw_save_pending=-1,save_pipe[2];
static char last_hint[64],last_log[64];
static void hw_show(const char*s,uint64_t now){snprintf(last_hint,sizeof last_hint,"%s",s);(void)now;}
static void hw_log(const char*s){snprintf(last_log,sizeof last_log,"%s",s);}
static int hw_save_gain(int gain){
 struct timespec delay={.tv_nsec=250000000};nanosleep(&delay,NULL);
 assert(write(save_pipe[1],&gain,sizeof gain)==sizeof gain);
 return gain!=3;
}
'''
SAVE_FUNCS=(P/'hardware-keys.h').read_text()
SAVE_FUNCS=SAVE_FUNCS[SAVE_FUNCS.index('static void hw_save_start('):SAVE_FUNCS.index('static int hw_alarm(')]
SAVE_TEST=r'''
static uint64_t now_ms(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;}
static void wait_worker(void){
 uint64_t end=now_ms()+2000;
 while(hw_save_pid>0&&now_ms()<end){struct timespec delay={.tv_nsec=1000000};hw_save_poll(now_ms());nanosleep(&delay,NULL);}
 assert(hw_save_pid==0);
}
int main(void){
 assert(pipe(save_pipe)==0);int flags=fcntl(save_pipe[0],F_GETFL);assert(flags>=0&&fcntl(save_pipe[0],F_SETFL,flags|O_NONBLOCK)==0);
 uint64_t start=now_ms();hw_save_request(1,start);assert(now_ms()-start<100);
 hw_save_request(2,now_ms());hw_save_request(8,now_ms());assert(hw_save_pending==8);
 wait_worker();int values[2];assert(read(save_pipe[0],values,sizeof values)==sizeof values);
 assert(values[0]==1&&values[1]==8);
 hw_save_request(3,now_ms());wait_worker();
 assert(!strcmp(last_hint,"Blad zapisu glosnosci")&&!strcmp(last_log,"volume-save-failed"));
 close(save_pipe[0]);close(save_pipe[1]);return 0;
}'''
with tempfile.TemporaryDirectory() as tmp:
 t=Path(tmp);source=t/'keys.c';source.write_text(C)
 subprocess.run(CC+['-std=c99','-Wall','-Wextra','-Werror','-I',str(P),str(source),'-o',str(t/'keys')],check=True)
 subprocess.run([str(t/'keys')],check=True)
 print('PASS: short/long Power, repeat filtering, lost synchronization and gain bounds')
 source.write_text(SAVE_C+SAVE_FUNCS+SAVE_TEST)
 subprocess.run(CC+['-std=c99','-Wall','-Wextra','-Werror','-Wno-unused-function',str(source),'-o',str(t/'save-worker')],check=True)
 subprocess.run([str(t/'save-worker')],check=True,timeout=5)
 print('PASS: async volume save stays nonblocking, coalesces rapid changes, and reports write failure')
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
