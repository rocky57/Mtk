"""b158 host tests. Does not require a render node or emulate hardware timing."""
from pathlib import Path
import tempfile, subprocess, os
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d = Path(td)
    exe = d/'test'
    cc = [os.getenv('CC','cc'), '-std=c99','-Wall','-Wextra','-Werror','-Os']
    subprocess.run([*cc, str(root/'gpu/pd10-sgx-test.c'), '-o',exe],check=True)
    assert 'CPU_REFERENCE=PASS' in subprocess.check_output([exe,'--reference'],text=True)
    mock=d/'mock.c'
    mock.write_text(r'''
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <assert.h>
#include <sys/ioctl.h>
int fake_ioctl(int,unsigned long,...);
#define main cli
#define ioctl fake_ioctl
#include "pd10-sgx-test.c"
#undef main
static unsigned mode,live,passes;
static struct pd10_sgx_batch batch;
int fake_ioctl(int fd, unsigned long op, ...){
    va_list ap;
    va_start(ap,op);
    assert(fd==42);
    if(op==DRM_IOCTL_PD10_SGX_GET_CAPS){
        struct pd10_sgx_caps *c=va_arg(ap,struct pd10_sgx_caps*);
        c->flags=1;c->side=64;c->max_jobs=4;
    }else if(op==DRM_IOCTL_PD10_SGX_BO_CREATE){
        va_arg(ap,struct drm_pd10_sgx_bo_create*)->handle=++live;
    }else if(op==DRM_IOCTL_PD10_SGX_RENDER_BATCH){
        struct pd10_sgx_batch *b=va_arg(ap,struct pd10_sgx_batch*);
        assert(b->count==4);
        batch=*b;passes++;
        b->completed=mode==1?3:4;
    }else if(op==DRM_IOCTL_PD10_SGX_BO_READ){
        struct drm_pd10_sgx_bo_read *r=va_arg(ap,struct drm_pd10_sgx_bo_read*);
        struct pd10_sgx_triangle *t=batch.jobs+r->handle-1;
        uint32_t *p=(void*)(uintptr_t)r->user_ptr;
        for(unsigned i=0;i<4096;i++){
            unsigned x=i%64,y=i/64;
            p[i]=x>=t->xy[0]&&y>=t->xy[0]&&x+y<64?t->rgb:255;
        }
        if(mode==2 && passes==4)p[4095]=0;
    }else if(op==DRM_IOCTL_PD10_SGX_GET_STATS){
        va_arg(ap,struct pd10_sgx_stats*)->last_irq=mode!=3;
    }else {assert(op==PD10_DRM_IOCTL_GEM_CLOSE);live--;}
    va_end(ap);return 0;
}
int main(void){
    for(mode=1;mode<=3;mode++){
        passes=0;assert(mosaic(42,AT_FDCWD)==1 && !live);
        assert(access("mosaic.rgb565",F_OK)!=0);
    }
    mode=passes=0;assert(!mosaic(42,AT_FDCWD)&&!live&&passes==4);
}
''')
    subprocess.run([*cc,'-I',root/'gpu',mock,'-o',exe],check=True)
    subprocess.run([exe],cwd=d,check=True,stdout=subprocess.PIPE)
    frame=(d/'mosaic.rgb565').read_bytes()
    assert len(frame)==1024*600*2
    assert frame[:2]==frame[-2:]==bytes([31,0])
    init = (root/'init').read_text()
    fragment = init[init.index(' sgx_record()'):init.index(' sgx_summary COMPLETE')+len(' sgx_summary COMPLETE')]
    fragment = fragment.replace('/sys/firmware/devicetree/base/gpu@c2060000',str(d/'gpu'))
    fragment = fragment.replace('/bin/pd10-sgx-test',str(d/'probe'))
    fragment = fragment.replace('/lib/pd10/',str(d)+'/')
    fragment = fragment.replace('/sys/bus/platform/devices/',str(d)+'/')
    script = d/'worker'
    script.write_text('''set -e
note() { :; }
lab_load() { :; }
bb() {
 case "$1" in
  dmesg) return 0 ;;
  timeout) shift 4; "$@" ;;
  *) "$@" ;;
 esac
}
BB=bb
BUILD_TAG=b158-test
'''+fragment)
    probe = d/'probe'
    probe.write_text('''#!/bin/sh
case "$1" in
 --stage6) echo STAGE6_RENDER_TEST=$STATE; [ "$STATE" = PASS ] ;;
 --stage7) echo DYNAMIC_TRIANGLES=PASS ;;
 --stage8) echo MOSAIC=PASS SIZE=1024x600 ;;
 --reference) echo CPU_REFERENCE=PASS ;;
esac
''')
    probe.chmod(0o700)
    for state in ('BLOCKED','FAIL','PASS'):
        if state=='FAIL': (d/'gpu').mkdir()
        logs=d/state
        logs.mkdir()
        subprocess.run(['sh',script],env=dict(os.environ,STATE=state, LOG=str(logs)),check=True)
        for name in ('probe','stage6','stage7','stage8','stage9','performance','memory','summary'):
            assert 'BUILD_TAG=b158-test' in (logs/('sgx-'+name+'.txt')).read_text()
        summary=(logs/'sgx-summary.txt').read_text()
        assert 'STAGE6='+state in summary and 'RENDERER=CPU' in summary,summary
        assert ('STAGE8=HYBRID_PASS' if state=='PASS' else 'STAGE8=BLOCKED') in summary
        assert 'GPU_FULLSCREEN=UNSUPPORTED' in summary
        assert ('DYNAMIC_TRIANGLES=PASS' in (logs/'sgx-stage7.txt').read_text()) == (state=='PASS')
print('PASS: CPU texture reference and GPU report transitions')
