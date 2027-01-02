"""Run the real stage0 migration in an isolated tree, without device access."""
from pathlib import Path
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
src = (here / 'init').read_text()
body = src[src.index('prepare_state(){'):src.index("state_loop=''")]
with tempfile.TemporaryDirectory() as td:
    root = Path(td)
    old = root / 'upper/etc'
    old.mkdir(parents=True)
    name = 'pd10-web-pass'
    (old / name).write_text('fixture')
    (old / 'unrelated').write_text('skip')
    script = root / 'test.sh'
    body = body.replace('/pd10-state', '"$ROOT"').replace('/pd10-previous', '"$ROOT/previous"')
    script.write_text('BB=bb\nbb(){ if [ "$1" != sync ]; then "$@"; fi; }\nlog(){ :; }\n'
                      + body + '\nprepare_state\n')
    def execute():
        return subprocess.run(['sh',str(script)],env=dict(os.environ,ROOT=td)).returncode
    dest = root / 'settings-v1/upper/etc'
    assert execute() == 0 and not dest.exists()
    (root / 'previous').touch()
    (old / 'nano-home.conf').symlink_to(old / name)
    assert execute() != 0 and not dest.exists()
    (old / 'nano-home.conf').unlink()
    assert execute() == 0
    assert (dest / name).read_text() == 'fixture'
    assert (dest / name).stat().st_mode & 0o777 == 0o600
    assert not (dest / 'unrelated').exists()
    (dest / name).write_text('new')
    assert execute() == 0 and (dest / name).read_text() == 'new'
    assert (old / name).read_text() == 'fixture'
print('PASS: isolated state, file filter, symlink rejection, modes and restart')
