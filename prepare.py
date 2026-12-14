from PIL import Image
import struct,pathlib
root=pathlib.Path('gfx')
with open('romfs/sprites','wb') as f:
 for name in ['element_icons','ui_art','logo','creatures','font_px']:
  files=(root/(name+'.t3s')).read_text().splitlines()[1:] if name!='font_px' else ['font_px.png']
  files=[x.strip() for x in files if x.strip()]
  print(name,len(files))
  f.write(struct.pack('<I',len(files)))
  for x in files:
   im=Image.open(root/x).convert('RGBA')
   f.write(struct.pack('<II',*im.size)+im.tobytes())
