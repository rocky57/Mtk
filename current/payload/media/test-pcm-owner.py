#!/usr/bin/env python3
"""Exercise the production PCM lock with real processes; no audio device needed."""
import os, select, shlex, subprocess, tempfile
from pathlib import Path
source = Path(__file__).with_name('pd10-media.c').read_text()
a = source.index('static int pcm_owner_acquire(')
b = source.index('static struct snd_interval *ival(', a)
code = """#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/file.h>
""" + source[a:b] + """
int main(int argc,char **argv){
 if(argc!=4)return 2;
 int fd=pcm_owner_acquire(argv[1],argv[2],argv[3][0]=='1');
 if(fd<0)return 75;
 puts("LOCKED");fflush(stdout);(void)getchar();close(fd);return 0;
}
"""
with tempfile.TemporaryDirectory(prefix='pd10-pcm-owner-') as td:
    d=Path(td); c=d/'test.c'; exe=d/'test'; lock=d/'lock'; priority=d/'priority'
    c.write_text(code)
    cc=shlex.split(os.environ.get('HOSTCC',os.environ.get('CC','cc')))
    subprocess.run(cc+['-std=c11','-O2','-Wall','-Wextra','-Werror',str(c),'-o',str(exe)],check=True,timeout=30)
    def run(alarm):
        return subprocess.run([exe,lock,priority,str(alarm)],input='',text=True,capture_output=True,timeout=5).returncode
    hold=subprocess.Popen([exe,lock,priority,'0'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
    try:
        assert select.select([hold.stdout],[],[],5)[0] and hold.stdout.readline().strip()=='LOCKED'
        assert run(0)==75 and run(1)==75
        priority.touch()
        assert run(0)==75 and run(1)==75
    finally:
        hold.kill();hold.communicate(timeout=5)
    assert run(0)==75 and run(1)==0
    priority.unlink();assert run(0)==0
    lock.chmod(0o644);assert run(0)==75
    lock.unlink();target=d/'target';target.write_text('preserve');lock.symlink_to(target)
    assert run(0)==75 and target.read_text()=='preserve'
print('PASS: real PCM process exclusion, alarm priority, crash release and symlink protection')
