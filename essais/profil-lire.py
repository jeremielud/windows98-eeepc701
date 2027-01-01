#!/usr/bin/env python3
"""profil-lire.py profil.bin neo98-platine.g : échantillons par fonction (la libc, où il attend, est mise à part)"""
import sys,struct,subprocess,bisect,collections
d=open(sys.argv[1],'rb').read(); s=[]
for l in subprocess.run(['llvm-nm-19','-n','-C','--defined-only',sys.argv[2]],capture_output=True,text=True).stdout.splitlines():
    p=l.split(' ',2)
    if len(p)==3 and p[1] in 'tTwW': s.append((int(p[0],16),p[2]))
ad=[a for a,_ in s]; c=collections.Counter(); b=collections.Counter()
for ip,cs in struct.iter_unpack('<2I',d):
    if cs&4 and (cs&0xffff)>>3>=17: c['CODE INVITE']+=1
    elif ad[0]<=ip<ad[-1]+4096: c[s[bisect.bisect(ad,ip)-1][1]]+=1
    else: b[hex(ip)]+=1
T=sum(c.values()); print('total',T+sum(b.values()),'dans neo98',T)
for k,v in c.most_common(22): print('%5.1f%% %s'%(100*v/T,k[:140]))
print('hors programme:',b.most_common(8))
