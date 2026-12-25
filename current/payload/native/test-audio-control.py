#!/usr/bin/env python3
"""Exercise the real CLI with mock ALSA ioctls; no device or ARM claim."""
import os, shlex, subprocess, tempfile
from pathlib import Path

source=Path(__file__).with_name('pd10-audio-control.c')
compiler=shlex.split(os.environ.get('HOSTCC',os.environ.get('HOST_CC',os.environ.get('CC','cc'))))
with tempfile.TemporaryDirectory() as td:
    root=Path(td);devices=root/'snd';devices.mkdir()
    for name in ('controlC0','controlC7','controlC23','controlCwrong','pcmC0D0p'):
        (devices/name).touch()
    hooks=root/'hooks.h'
    hooks.write_text('#ifndef _GNU_SOURCE\n#define _GNU_SOURCE\n#endif\n#include <sys/ioctl.h>\nint pd10_mock_ioctl(int fd, unsigned long request, ...);\n#define ioctl pd10_mock_ioctl\n')
    mock=root/'mock.c'
    mock.write_text(r'''
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>
static long gain=2;
static bool mode(const char *s) { const char *m=getenv("PD10_TEST_MODE");return m&&!strcmp(m,s); }
int pd10_mock_ioctl(int fd,unsigned long request,...)
{
    char link[64],path[4096];ssize_t n;void *arg;va_list ap;
    snprintf(link,sizeof(link),"/proc/self/fd/%d",fd);
    n=readlink(link,path,sizeof(path)-1);if(n<0)return -1;path[n]=0;
    bool pd10=!mode("absent")&&(strstr(path,"/controlC7")||(mode("multiple")&&strstr(path,"/controlC23")));
    va_start(ap,request);arg=va_arg(ap,void *);va_end(ap);
    if(request==SNDRV_CTL_IOCTL_CARD_INFO){
        struct snd_ctl_card_info *c=arg;memset(c,0,sizeof(*c));
        strcpy((char *)c->driver,pd10?"PD10-native":"Other-audio");return 0;
    }
    if(!pd10){fputs("Wrong card accessed\n",stderr);exit(99);}
    if(request==SNDRV_CTL_IOCTL_ELEM_INFO){
        struct snd_ctl_elem_info *i=arg;unsigned id;
        if(i->id.iface!=SNDRV_CTL_ELEM_IFACE_MIXER){errno=EINVAL;return -1;}
        if(!strcmp((char *)i->id.name,"Speaker Playback Volume"))id=1;
        else if(!strcmp((char *)i->id.name,"PCM Playback Ready"))id=2;
        else if(!strcmp((char *)i->id.name,"Speaker Test Tone"))id=3;
        else {errno=ENOENT;return -1;}
        if(mode("missing")){errno=ENOENT;return -1;}
        i->id.numid=id;i->count=1;
        i->type=id==1?SNDRV_CTL_ELEM_TYPE_INTEGER:SNDRV_CTL_ELEM_TYPE_BOOLEAN;
        if(mode("wrong-type"))i->type=SNDRV_CTL_ELEM_TYPE_BYTES;
        i->access=SNDRV_CTL_ELEM_ACCESS_READ|(id==2?0:SNDRV_CTL_ELEM_ACCESS_WRITE);
        i->value.integer.min=0;i->value.integer.max=id==1?8:1;return 0;
    }
    if(request==SNDRV_CTL_IOCTL_ELEM_READ){
        struct snd_ctl_elem_value *v=arg;
        v->value.integer.value[0]=v->id.numid==1?(mode("readback")?2:gain):
             v->id.numid==2?(mode("pcm-ready")?1:mode("invalid-ready")?2:0):(mode("tone-stuck")?1:0);
        return 0;
    }
    if(request==SNDRV_CTL_IOCTL_ELEM_WRITE){
        struct snd_ctl_elem_value *v=arg;
        if((fcntl(fd,F_GETFL)&O_ACCMODE)!=O_RDWR){errno=EBADF;return -1;}
        FILE *log=fopen(getenv("PD10_TEST_LOG"),"a");if(!log)exit(98);
        fprintf(log,"%u:%ld\n",v->id.numid,v->value.integer.value[0]);fclose(log);
        if(mode("busy")){errno=EBUSY;return -1;}
        if(mode("io-error")){errno=EIO;return -1;}
        if(v->id.numid==1)gain=v->value.integer.value[0];
        else if(v->id.numid!=3||v->value.integer.value[0]!=1){errno=EINVAL;return -1;}
        return 0;
    }
    errno=ENOTTY;return -1;
}
''')
    binary=root/'pd10-audio-control'
    diagnostics=root/'audio_diagnostics'
    diagnostics.write_text('AUDIO_DIAG_VERSION=1\nFIRST_ERROR_ATTEMPT=1 PHASE=tone-analog OP=profile-readback ERRNO=5 BANK=ABB REG=304\n')
    subprocess.run(compiler+['-std=c11','-O2','-Wall','-Wextra','-Werror','-include',str(hooks),
                            '-DPD10_CTL_DIR="'+str(devices)+'"',
                            '-DPD10_AUDIO_DIAGNOSTICS_PATH="'+str(diagnostics)+'"',
                            str(source),str(mock),'-o',str(binary)],check=True)
    log=root/'writes.txt'
    def run(*args,mode='',expected=0,writes='',stderr_contains=''):
        log.write_text('')
        proc=subprocess.run([str(binary),*args],capture_output=True,text=True,
                            env=dict(os.environ,PD10_TEST_MODE=mode,PD10_TEST_LOG=str(log)))
        assert proc.returncode==expected,(args,mode,proc)
        assert log.read_text()==writes,(args,mode,log.read_text())
        assert stderr_contains in proc.stderr,(args,mode,proc.stderr)
        return proc.stdout
    status=run()
    assert 'controlC7' in status and 'PCM Playback Ready=0' in status
    assert 'hardware-output-unverified' in status
    assert 'FIRST_ERROR_ATTEMPT=1 PHASE=tone-analog' in status
    assert 'PCM Playback Ready=1' in run('status',mode='pcm-ready')
    for gain in range(9):
        assert f'Volume={gain}/8' in run('volume',str(gain),writes=f'1:{gain}\n')
    assert 'test completed' in run('tone',writes='3:1\n')
    assert 'Usage:' in run('--help')
    for args in [('volume',),('volume','9'),('volume','10'),('volume','-1'),('volume','1x'),
                 ('volume',' 1'),('volume','1','extra'),('tone','extra'),('invalid',),('status','extra')]:
        run(*args,expected=2)
    for mode in ('absent','multiple','missing','wrong-type','invalid-ready'):
        run('status',mode=mode,expected=1)
    run('volume','3',mode='readback',expected=1,writes='1:3\n')
    run('tone',mode='busy',expected=1,writes='3:1\n')
    run('tone',mode='io-error',expected=1,writes='3:1\n',stderr_contains='ERRNO=5 BANK=ABB REG=304')
    run('volume','3',mode='io-error',expected=1,writes='1:3\n',stderr_contains='ERRNO=5 BANK=ABB REG=304')
    run('tone',mode='tone-stuck',expected=1,writes='3:1\n')
    diagnostics.write_bytes(b'X'*5000)
    assert run('status').count('X')==4096
    diagnostics.unlink();diagnostics.symlink_to(log)
    assert 'AUDIO_KERNEL_DIAGNOSTICS=unavailable' in run('status')
print('PASS: real CLI selects PD10 controlC7, validates volume0..8 and explicit tone, appends bounded kernel diagnostics on status/EIO without following links, and rejects absent/ambiguous/incompatible/busy cards (mock ioctls; no hardware claim).')
