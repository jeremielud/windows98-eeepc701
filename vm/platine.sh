#!/bin/sh
# platine.sh 'C:\PROG.EXE' sortie.png geste… : neo98-platine dans platined sans écran (VM), joue les gestes, rapporte la capture finale
D=$(cd "$(dirname "$0")" && pwd); P=$1; S=$2; shift 2; G=; for g in "$@"; do G="$G '$g'"; done
$D/vm.sh ssh "cd /root; rm -f /tmp/p.sock /tmp/fin.ppm; export PLATINE_ASSETS=/root/platine/assets PLATINE_POLICES=/root/platine/polices
./platine/platined --backend headless --taille 800x480 --socket /tmp/p.sock --polices /root/platine/polices >/tmp/platined.log 2>&1 & PS=\$!
sleep 1; export PLATINED_SOCKET=/tmp/p.sock HOME=/root/h SDL_AUDIODRIVER=${SON:-dummy} ${PENV} NEO98_TEST_PLATINE=1 LD_LIBRARY_PATH=/opt/platine/lib/sdl2-platine; 
timeout 60 ./neo98-platine --exe '$P' --drive-c /root/e/C $OPT >/tmp/neo.log 2>&1 & N=\$!
sleep ${DEPART:-3}; ./gestes98 /tmp/p.sock $G capture:/tmp/fin.ppm; ps -axo rss,time,args | grep "[n]eo98-platine" | grep -v timeout | cut -c1-40; kill \$N 2>/dev/null; wait \$N; echo code=\$?; kill \$PS; grep -aE 'PLATINE|Neo98:|failed|asser|state=' /tmp/neo.log | grep -v "grep:" | tail -${LIGNES:-6}; gzip -1 -c /tmp/fin.ppm > /tmp/fin.gz" && $D/vm.sh ssh 'cat /tmp/fin.gz' | gunzip | python3 -c "import sys,io;from PIL import Image;Image.open(io.BytesIO(sys.stdin.buffer.read())).save('$S')"
