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
    stub=d/'mock.c'
    stub.write_text(r"""#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <assert.h>
#include <sys/ioctl.h>
static int fake_ioctl(int,unsigned long,...);
#define ioctl fake_ioctl
#define main sgx_cli
#include "pd10-sgx-test.c"
#undef main
static unsigned live,mode;
static uint32_t mem[3][1024*609];
static int fake_ioctl(int fd,unsigned long op,...)
{
 va_list ap;va_start(ap,op);assert(fd==42);
 if(op==DRM_IOCTL_PD10_SGX_GET_CAPS){
  va_arg(ap,struct pd10_sgx_caps*)->flags=PD10_SGX_CAP_FRAME;
 }else if(op==DRM_IOCTL_PD10_SGX_BO_CREATE){
  struct drm_pd10_sgx_bo_create *b=va_arg(ap,struct drm_pd10_sgx_bo_create*);
  assert(live<3 && b->size<=sizeof mem[0]);
  b->handle=++live;
 }else if(op==DRM_IOCTL_PD10_SGX_BO_WRITE){
  struct pd10_sgx_upload *u=va_arg(ap,struct pd10_sgx_upload*);
  assert(u->handle==3 && u->size<=sizeof mem[2]);
  memcpy(mem[2],(void*)(uintptr_t)u->user_ptr,u->size);
 }else if(op==DRM_IOCTL_PD10_SGX_FRAME){
  struct pd10_sgx_frame *f=va_arg(ap,struct pd10_sgx_frame*);
  uint32_t *p=mem[f->triangle.handle-1];
  unsigned *v=f->triangle.xy;
  memset(p,0xa5,sizeof mem[0]);
  for(unsigned i=0;i<f->width*f->height;i++){
   unsigned x=i%f->width,y=i/f->width;
   unsigned bg=f->texture_handle?mem[2][i]:f->background;
   p[i]=bg;
   if(x>=v[0]&&y>=v[3]&&x+y<v[0]+v[1]){
    unsigned a=f->flags&PD10_FRAME_BLEND?f->alpha:255;
    p[i]=0;
    for(unsigned k=0;k<=16;k+=8){
     unsigned s=(f->triangle.rgb>>k)&255,d=(bg>>k)&255;
     p[i]|=((s*a+d*(255-a)+127)/255)<<k;
    }
   }
  }
  f->irq=mode!=1;
  if(mode==2)p[f->width*f->height]=0;
  if(mode==3)p[0]^=255;
  if(mode==4)f->bif_status=0xc002;
 }else if(op==DRM_IOCTL_PD10_SGX_BO_READ){
  struct drm_pd10_sgx_bo_read *r=va_arg(ap,struct drm_pd10_sgx_bo_read*);
  assert(r->size<=sizeof mem[0]);
  memcpy((void*)(uintptr_t)r->user_ptr,mem[r->handle-1],r->size);
 }else {assert(op==PD10_DRM_IOCTL_GEM_CLOSE&&live);live--;}
 va_end(ap);return 0;
}
int main(void)
{
 static uint32_t image[TA_BYTES/4];
 const struct pd10_rect rect={1,2,3,4,0xff884400};
 struct ta_packet packet;
 struct ta_program plan={4,0,4,512,4,0,48,TA_MTE_WORDS,32,16,48};
 for(unsigned i=0;i<256;i++){
  uint32_t va=0x400000+i*4096;
  plan.pds_base=va+TA_STATE_PDS;
  assert(ta_pack(image,sizeof image,va,&rect,1,&plan,false,&packet));
  const uint32_t *s=image+TA_STREAM/4,*vp=image+TA_VERTEX_PDS/4;
  assert(plan.pds_base+((s[6]&0xffffff)<<4)==va+TA_VERTEX_PDS);
  assert(vp[0]==packet.vertex_va&&vp[4]==10&&vp[8]==0x67800072);
  assert(image[TA_USE/4+1]==0x28a13001&&image[TA_USE/4+3]==0xfb275000);
  const uint32_t expected[]={0xd4c1,0x1d00000,0x0c000700,0x20030001,0x10000708,0x8000003f,37,0x4001000,65536,0,0};
  assert(!memcmp(image+TA_STATE_DATA/4,expected,sizeof expected));
  assert(image[TA_END_PDS/4+8]==0x80a&&image[TA_FLUSH_PDS/4]==0x40a);
  image[packet.first]^=1;
  assert(!ta_links_ok(image,packet.first,packet.pages));
 }
 assert(!ta_pack(image,sizeof image-1,0x4ff000,&rect,1,&plan,false,&packet));
 plan.vertex_bytes=16;
 assert(!ta_pack(image,sizeof image,0x4ff000,&rect,1,&plan,false,&packet));
 for(mode=1;mode<=4;mode++){
  assert(frame_run(42,AT_FDCWD,0)==(mode==3?2:1));
  assert(!live&&access("sgx-wall.rgb565",F_OK)!=0);
 }
 mode=0;
 for(unsigned flags=0;flags<4;flags++)
  assert(!frame_run(42,AT_FDCWD,flags)&&!live);
}
""")
    subprocess.run([*cc,'-I',root/'gpu',stub,'-o',exe],check=True)
    subprocess.run([exe],cwd=d,check=True,stdout=subprocess.PIPE)
    assert (d/'sgx-wall.rgb565').stat().st_size==1024*600*2
    init = (root/'init').read_text()
    fragment = init[init.index(' sgx_record()'):init.index(' if [ -d /sys/firmware/devicetree/base/vcodec@')]
    # The VCODEC probe now sits between the SGX summary and its ready flag.
    ready_start = init.index(' if [ "$eight" = PASS ] && [ "$safe" = 1 ]; then', init.index(' sgx_summary COMPLETE'))
    fragment += init[ready_start:init.index(" mesa_smoke_bin=''", ready_start)]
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
 --stage8|--blend|--texture)
   if [ "$1" = --blend ] && [ "$EFFECT" = compare ];then exit 2;fi
   if [ "$1" = --stage8 ] && [ "$EFFECT" = fault ];then exit 1;fi
   echo FRAME_RESULT=PASS ;;
 --reference) echo CPU_REFERENCE=PASS ;;
esac
''')
    probe.chmod(0o700)
    for state,effect in [('BLOCKED','none'),('FAIL','none'),('PASS','ok'),('PASS','fault'),('PASS','compare')]:
        if state=='FAIL': (d/'gpu').mkdir()
        logs=d/(state+effect)
        logs.mkdir()
        subprocess.run(['sh',script],env=dict(os.environ,STATE=state, EFFECT=effect, LOG=str(logs)),check=True)
        for name in ('probe','stage6','stage7','stage8','stage9','performance','memory','summary'):
            assert 'BUILD_TAG=b158-test' in (logs/('sgx-'+name+'.txt')).read_text()
        summary=(logs/'sgx-summary.txt').read_text()
        assert 'STAGE6='+state in summary and 'RENDERER=CPU' in summary,summary
        full='BLOCKED' if state!='PASS' else 'FAIL' if effect=='fault' else 'PASS'
        assert 'GPU_FULLSCREEN='+full in summary,summary
        if effect=='compare': assert 'GPU_TEXTURE=PASS' in summary and 'GPU_BLEND=FAIL' in summary
        if effect=='fault': assert 'GPU_TEXTURE=BLOCKED' in summary and 'GPU_BLEND=BLOCKED' in summary
        ready=logs/'sgx-ready'
        if effect=='ok': assert 'STAGE7=PASS' in summary and ready.read_text().strip()=='3 b158-test'
        elif effect=='compare': assert ready.read_text().strip()=='2 b158-test'
        else: assert not ready.exists()
        assert ('DYNAMIC_TRIANGLES=PASS' in (logs/'sgx-stage7.txt').read_text()) == (state=='PASS')
print('PASS: CPU texture reference and GPU report transitions')
