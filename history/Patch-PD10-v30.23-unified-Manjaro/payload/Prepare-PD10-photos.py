#!/usr/bin/env python3
"""Convert photographs to the small renderer's exact P6 format. Never format a card."""
import argparse,os,tempfile
from pathlib import Path
from PIL import Image,ImageOps
p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path);p.add_argument('card',type=Path);a=p.parse_args()
if not a.source.is_dir() or not a.card.is_dir():p.error('source and card must be existing directories')
marker=a.card/'PD10-LOG.OK'
if not marker.is_file() or marker.read_text().strip()!='PD10-LOG-CARD':p.error('card must already have the PD10-LOG.OK marker')
files=sorted(f for f in a.source.iterdir() if f.is_file() and f.suffix.lower() in {'.jpg','.jpeg','.png','.webp','.bmp','.tif','.tiff'})
out=a.card/'TabletOS-photos';out.mkdir(exist_ok=True)
if out.is_symlink():p.error('photo directory must not be a symlink')
for i,f in enumerate(files[:128]):
 try:
  with Image.open(f) as im: data=ImageOps.fit(ImageOps.exif_transpose(im).convert('RGB'),(1024,600),Image.Resampling.LANCZOS).tobytes()
  target=out/f'{i+1:04d}.ppm'
  if target.exists(): print('SKIP existing',target.name);continue
  with tempfile.NamedTemporaryFile(dir=out,delete=False) as temp:
   name=temp.name;temp.write(b'P6\n1024 600\n255\n'+data)
  os.replace(name,target);print('OK',f.name,'->',target.name)
 except (OSError,ValueError) as e: print('SKIP',f.name,e)
print('Done. Safely unmount the card before removing it.')
