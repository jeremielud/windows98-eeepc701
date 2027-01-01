#!/usr/bin/env python3
"""son.py ENREGISTREMENT ORIGINAL.WAV : retrouve l'original dans l'enregistrement de la VM, par tranches de 0,1 s."""
import sys, wave
import numpy as np
b=np.frombuffer(open(sys.argv[1],'rb').read()[44:],'<i2'); b=b[:len(b)//2*2].reshape(-1,2).mean(1); F=44100
w=wave.open(sys.argv[2]); r=w.getframerate(); c=w.getnchannels(); L=w.getsampwidth(); d=w.readframes(w.getnframes())
o=np.frombuffer(d,'<i2').astype(float) if L==2 else (np.frombuffer(d,'u1').astype(float)-128)*256
o=o.reshape(-1,c).mean(1); o=np.interp(np.arange(int(len(o)*F/r))*r/F,np.arange(len(o)),o)
n=1<<int(np.ceil(np.log2(len(b)+len(o)))); x=np.fft.irfft(np.fft.rfft(b,n)*np.conj(np.fft.rfft(o,n)),n)[:len(b)]
at=int(x.argmax()); print(f'original {len(o)/F:.2f} s, trouve a {at/F:.2f} s dans {len(b)/F:.2f} s')
T=F//10; res=[]
for i in range(0,len(o)-T,T):
    q=o[i:i+T]
    if q.std()<50: continue
    best=(0,0)
    for s in range(-4000,4001,2):
        j=at+i+s
        if j<0 or j+T>len(b): continue
        p=b[j:j+T:7]; v=q[::7]
        k=float((p*v).sum()/np.sqrt((p*p).sum()*(v*v).sum()+1)); best=max(best,(k,s))
    res.append(best)
print('tranches',len(res),'correlation min %.3f moyenne %.3f'%(min(r[0] for r in res),sum(r[0] for r in res)/len(res)),'decalages (ms)',[round(r[1]/44.1) for r in res])
