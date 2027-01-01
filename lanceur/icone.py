#!/usr/bin/env python3
"""icone.py : dessine l'icône (un écran de PC et une fenêtre) en .argb 32 et 16 (BGRA prémultiplié)."""
import os, struct
from PIL import Image, ImageDraw
D=os.path.join(os.path.dirname(os.path.abspath(__file__)),'icones')
def ecrire(im,nom):
    w,h=im.size; o=bytearray(b'ARGB'+struct.pack('>HH',w,h))
    for r,g,b,a in im.getdata(): o+=bytes((b*a//255,g*a//255,r*a//255,a))
    open(os.path.join(D,nom),'wb').write(o)
N=(0,0,0,255); G=(204,204,204,255); C=(238,238,238,255); S=(136,136,136,255); V=(0,128,128,255); B=(0,0,128,255); W=(255,255,255,255)
im=Image.new('RGBA',(32,32)); d=ImageDraw.Draw(im)
d.rectangle((2,1,29,23),fill=G,outline=N); d.line((3,2,28,2),fill=W); d.line((3,2,3,22),fill=W); d.line((4,22,28,22),fill=S); d.line((28,3,28,22),fill=S)
d.rectangle((5,4,26,19),fill=V,outline=N)
d.rectangle((9,7,22,16),fill=C,outline=N); d.rectangle((10,8,21,9),fill=B); d.point((21,8),fill=W); d.point((19,8),fill=W)
d.line((11,12,19,12),fill=S); d.line((11,14,17,14),fill=S); d.point((25,21),fill=(0,170,0,255))
d.rectangle((11,24,20,25),fill=S,outline=N)
d.rectangle((3,26,28,30),fill=G,outline=N); d.line((4,27,27,27),fill=W); d.line((19,29,25,29),fill=S)
ecrire(im,'app-windows98-32.argb'); im.save(os.path.join(D,'..','apercu.png'))
im=Image.new('RGBA',(16,16)); d=ImageDraw.Draw(im)
d.rectangle((1,0,14,11),fill=G,outline=N); d.rectangle((3,2,12,9),fill=V); d.rectangle((5,4,10,8),fill=C,outline=N); d.line((6,5,9,5),fill=B)
d.rectangle((1,12,14,15),fill=G,outline=N); d.line((9,14,12,14),fill=S)
ecrire(im,'app-windows98-16.argb')
# la barre des menus de platined lit icones/menu/NOM.xpm
os.makedirs(os.path.join(D,'menu'),exist_ok=True)
w,h=im.size; px=list(im.getdata()); cols=[]
for c in px:
    k=None if c[3]<128 else c[:3]
    if k not in cols: cols.append(k)
if None not in cols: cols.insert(0,None)
L='.abcdefghijklmnopqrstuvwxyz'; cols.sort(key=lambda c:c is not None)
with open(os.path.join(D,'menu','app-windows98.xpm'),'w') as f:
    f.write('/* XPM */\nstatic char *app_windows98[] = {\n"%d %d %d 1",\n'%(w,h,len(cols)))
    for i,c in enumerate(cols): f.write('"%s c %s",\n'%(L[i],'None' if c is None else '#%02x%02x%02x'%c))
    f.write(',\n'.join('"'+''.join(L[cols.index(None if c[3]<128 else c[:3])] for c in px[y*w:y*w+w])+'"' for y in range(h))+'\n};\n')
