import struct,sys,glob
hole=[];n=0
for p in glob.glob(sys.argv[1]+'/**/*',recursive=True):
    try: d=open(p,'rb').read()
    except OSError: continue
    if d[:2]!=b'MZ' or len(d)<64: continue
    e=struct.unpack_from('<I',d,60)[0]
    if d[e:e+4]!=b'PE\0\0': continue
    n+=1; ch=struct.unpack_from('<H',d,e+22)[0]; base=struct.unpack_from('<I',d,e+52)[0]; size=struct.unpack_from('<I',d,e+80)[0]; rel=struct.unpack_from('<II',d,e+24+96+40)
    if base<0x70000000 and base+size>0x28000000: hole.append((base,size,bool(ch&1) or not rel[1],p.split('/')[-1]))
print(n,'PE,',len(hole),'dans le trou,',sum(h[2] for h in hole),'non deplacables')
for h in sorted(hole): 
    if h[2] or 'MFC' in h[3].upper(): print('%08x %6x %s %s'%(h[0],h[1],'FIXE' if h[2] else 'mobile',h[3]))
