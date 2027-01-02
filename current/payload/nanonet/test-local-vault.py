"""Build the production settings writer and manifest code in a temporary directory."""
import os
from pathlib import Path
import subprocess
import tempfile

source = Path(__file__).with_name('nano-net.c').read_text()
writer = source[source.index('static int settings_atomic('):source.index('static int config_save(')]
path = source[source.index('static int path('):source.index('static int read_bounded(')]
code = '''#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>
''' + path + writer + '''
int main(int argc,char **argv){
 if(argc!=2)return 2;
 return vault_refresh(".",argv[1])<0;
}
'''
with tempfile.TemporaryDirectory() as temp:
    d = Path(temp)
    def refresh(mode='rw',fail=False):
        result = subprocess.run(['./vault',mode],cwd=d)
        assert result.returncode == int(fail)
    db = d/'pd10-vault.db'
    for cc in ('gcc','clang'):
        subprocess.run([cc,'-x','c','-Wall','-Wextra','-Werror','-O2','-o','vault','-'],
                       input=code,text=True,check=True,cwd=d)
        refresh('ram')
        assert not db.exists()
        secret = d/'pd10-web-pass'
        secret.write_text('private fixture')
        refresh()
        assert db.read_text()=='PD10_VAULT=1\nFILES=pd10-web-pass\n'
        before=db.stat()
        assert before.st_mode & 0o777 == 0o600
        refresh()
        assert db.stat().st_ino == before.st_ino
        token = d/'nano-home.spotify-token'
        token.write_text('token fixture')
        refresh()
        assert db.read_text()=='PD10_VAULT=1\nFILES=nano-home.spotify-token pd10-web-pass\n'
        secret.unlink()
        refresh()
        assert 'pd10-web-pass' not in db.read_text()
        db.unlink()
        db.symlink_to(token)
        refresh(fail=True)
        assert token.read_text()=='token fixture'
        db.unlink()
        token.unlink()
print('PASS: eMMC manifest, RAM, permissions, updates, no secrets, symlink rejection')
