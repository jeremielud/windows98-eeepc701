#!/bin/bash
# comparer.sh 'C:\X.EXE'… : même programme sous Linux et dans la VM NetBSD, état final et capture comparés
D=$(cd "$(dirname "$0")/.." && pwd); S=${S:-6}; cd $D
for w in "$@"; do b=$(basename "${w//\\//}" .EXE)
 (cd linux; HOME=$PWD/home2 XDG_STATE_HOME=$PWD/home2/s timeout 30 app/NEO98.AppDir/usr/bin/neo98-cli --exe "$w" --drive-c ../essai-c/C --time-limit $S --desktop 800x480 --screenshot ../build/cmp/$b.l.png >../build/cmp/$b.l.log 2>&1) &
 T=40 LIGNES=4000 vm/neo.sh "$w" --time-limit $S --desktop 800x480 --screenshot /tmp/$b.png >build/cmp/$b.n.log 2>&1; vm/vm.sh ssh "cat /tmp/$b.png; rm -f /tmp/$b.png" >build/cmp/$b.n.png 2>/dev/null; wait
 e(){ grep -aE "^NEO98 Linux state|failed:|Guest startup|CRASHREPORT|asser" build/cmp/$b.$1.log | tail -1 | cut -c1-90; }
 python3 - "$b" "$(e l)" "$(e n)" <<'P'
import sys
from PIL import Image,ImageChops
b,l,n=sys.argv[1:]
try:
    x=Image.open(f'build/cmp/{b}.l.png').convert('RGB');y=Image.open(f'build/cmp/{b}.n.png').convert('RGB')
    d=ImageChops.difference(x,y); c=sum(1 for p in d.getdata() if p!=(0,0,0)); r=f'pixels differents: {c} {d.getbbox() or ""}'
except Exception as e: r='pas de capture'
print(f'{b:9} {r}\n   L {l}\n   N {n}')
P
done
