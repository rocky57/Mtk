#!/usr/bin/env python3
"""Rebuild an archived Manjaro wrapper from editable source and local assets."""
import argparse, base64, gzip, hashlib, io, json, os, pathlib, re, tarfile, textwrap
P = pathlib.Path

def digest(data): return hashlib.sha256(data).hexdigest()

def repack(snapshot, assets, output, public=False):
    info = json.loads((snapshot/'snapshot.json').read_text())
    files = {}
    for f in (snapshot/'payload').rglob('*'):
        if f.is_symlink(): raise ValueError(f'Symlink not supported in source: {f}')
        if f.is_file() and '__pycache__' not in f.parts and f.suffix not in ('.pyc',):
            files[f.relative_to(snapshot/'payload').as_posix()] = (f.read_bytes(), f.stat().st_mode & 0o777)
    omitted = set()
    for asset in info['local_assets']:
        name, sha = asset['path'], asset['sha256']
        if name in files: raise ValueError(f'Asset conflicts with source: {name}')
        f = assets / sha
        if public and not f.is_file() and ('evidence' in P(name).parts or name.endswith('.log')):
            omitted.add(name)
            continue
        if not f.is_file(): raise FileNotFoundError(f'Missing local asset {name}: {f}. Use private/assets from your backup.')
        data = f.read_bytes()
        if digest(data) != sha: raise ValueError(f'Asset SHA256 mismatch: {name}')
        files[name] = (data, asset['mode'])
    # The original bootstrap validates a per-file manifest. Regenerate it for
    # intentional source edits, but never weaken checks of pinned vendor assets.
    if 'SHA256SUMS-source' in files:
        old, mode = files['SHA256SUMS-source']; lines=[]
        for line in old.decode().splitlines():
            if not line.strip(): continue
            m = re.fullmatch(r'[0-9a-f]{64} [ *](.+)',line)
            if not m: raise ValueError(f'Unknown manifest line: {line!r}')
            key = m[1].removeprefix('./')
            if key in omitted: continue  # non-build diagnostic evidence stays in private archive
            if key not in files: raise ValueError(f'Missing manifest entry: {key}')
            lines.append(f'{digest(files[key][0])}  {m[1]}\n')
        files['SHA256SUMS-source'] = (''.join(lines).encode(),mode)
    buf=io.BytesIO()
    with gzip.GzipFile(fileobj=buf,mode='wb',mtime=0,compresslevel=9,filename='') as gz:
        with tarfile.open(fileobj=gz,mode='w|',format=tarfile.PAX_FORMAT) as tar:
            for name,(body,mode) in sorted(files.items()):
                t=tarfile.TarInfo(name);t.mode=mode;t.size=len(body);t.mtime=0
                tar.addfile(t,io.BytesIO(body))
    data=buf.getvalue()
    wrapper=(snapshot/'wrapper.sh.in').read_text()
    if wrapper.count('__MTK_PAYLOAD_BASE64__')!=1 or wrapper.count('__MTK_PAYLOAD_SHA256__')!=1:
        raise ValueError('Wrapper placeholders missing or ambiguous')
    wrapper=wrapper.replace('__MTK_PAYLOAD_BASE64__','\n'.join(textwrap.wrap(base64.b64encode(data).decode(),76))).replace('__MTK_PAYLOAD_SHA256__',digest(data))
    output.parent.mkdir(parents=True,exist_ok=True)
    if output.exists(): raise FileExistsError(f'Refusing to overwrite: {output}')
    output.write_text(wrapper);output.chmod(0o755)
    print(f'Created {output} ({output.stat().st_size} bytes)')
    return files

def main():
    root=P(__file__).resolve().parents[1]
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('snapshot',nargs='?',default='current',help='current or history/<snapshot-name>')
    p.add_argument('--assets',type=P,default=P(os.environ.get('MTK_ASSETS_DIR',root.parent/'private/assets')))
    p.add_argument('--public',action='store_true',help='Use checked-in build assets; omit only unavailable diagnostic evidence/logs.')
    p.add_argument('--output',type=P)
    a=p.parse_args();snapshot=(root/a.snapshot).resolve();snapshot.relative_to(root)
    info=json.loads((snapshot/'snapshot.json').read_text());repack(snapshot,root/'build-assets' if a.public else a.assets,a.output or (root/'dist'/info['script']),a.public)
if __name__=='__main__':main()
