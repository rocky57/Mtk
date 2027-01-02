"""Simulate confirmed flips using the real parent state machine, parse its output."""
import contextlib
import io
import os
from pathlib import Path
import runpy
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
perf = runpy.run_path(str(root / 'tools/pd10-mesa-perf.py'))
src = r'''
#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include <string.h>
#include <assert.h>
struct sgx_view {
 unsigned perf_id,perf_draws,perf_switches,gpu_submit_error;
 uint64_t ui_prepare_us,ui_draw_us,ui_finish_swap_us,gl_us,egl_us,lock_us,fd_us,perf_queue_us,perf_to_queue_us;
 char perf_stats[512];
};
static struct sgx_view sample,*sgx_shared=&sample;
static void sgx_report(const char *name,const char *fmt,const char *log){
 assert(!strcmp(name,"performance") && !strcmp(fmt,"%s") && strlen(log)<64000);
}
#include "mesa-perf.h"
int main(void){
 m12_begin(0);
 for(unsigned i=1;i<=210;i++){
  assert(m12.active && m12.scene==(i-1)/35 && m12.index==(i-1)%35);
  sample.perf_id=m12.frame=i;
  sample.perf_draws=i>35;
  strcpy(sample.perf_stats," 1,1,1,1,1,1,1,1,0,1,8000,0 1,1,1,1,1,1,1,1,0,1,8000,0");
  m12.pending=1;
  m12.start=i*20000-19000;
  m12.expect=i;
  m12_confirm(i,i*20000);
 }
 assert(!m12.active);
 m12_begin(1);
 m12.pending=1;
 m12.expect=211;
 m12_confirm(210,1);
 assert(!m12.active);
 return 0;
}
'''
with tempfile.TemporaryDirectory() as td:
    exe = Path(td)/'test'
    subprocess.run(shlex.split(os.environ.get('CC', 'cc')) + [
        '-Wall', '-Wextra', '-Werror', '-I', str(root/'current/payload/home'),
        '-x', 'c', '-', '-o', str(exe)], input=src, text=True, check=True)
    trace = subprocess.run([exe], capture_output=True, text=True, check=True).stderr
assert trace.count('median_us=20000 p95_us=20000 fps_x100=5000') == 6
assert 'end=KMS_ERROR' in trace
lines = trace.splitlines()
lines = lines[:next(i+1 for i,line in enumerate(lines) if 'end=DONE' in line)]
assert perf['read_run'](lines)[0][1]['kernel_us'] == 2
with contextlib.redirect_stdout(io.StringIO()):
    assert perf['report'](lines)
    assert not perf['report'](lines[:-1])
    assert not perf['report'](lines + ['[m12] begin warmup=5 samples=30'])
    for problem in ('0,0,8000,0', '0,1,8001,0', '0,1,8000,1', '-110,0,8000,0'):
        assert not perf['report']([line.replace('0,1,8000,0', problem) for line in lines])
print('PASS M12 parent, multiple submissions, percentiles, missing IRQ, BIF, timeout and interrupted run')
