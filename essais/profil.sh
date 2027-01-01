#!/bin/sh
# profil.sh (VM) PROG DUREE_MS geste… : profil de neo98-platine pendant les gestes
cd /root; cc -O1 -w -shared -fPIC -o libprofil.so profil.c && cc -O2 -w -DSONDE -o sonde profil.c || exit 1
export PLATINE_ASSETS=/root/platine/assets PLATINE_POLICES=/root/platine/polices PLATINED_SOCKET=/tmp/k.sock HOME=/root/h SDL_AUDIODRIVER=dummy
rm -f /tmp/k.sock /tmp/profil.*; ./platine/platined --backend headless --taille 800x480 --socket /tmp/k.sock --polices /root/platine/polices >/dev/null 2>&1 & P=$!
sleep 1; LD_LIBRARY_PATH=/opt/platine/lib/sdl2-platine LD_PRELOAD=/root/libprofil.so ./neo98-platine --quiet --exe "$1" --drive-c /root/e/C >/tmp/k.log 2>&1 & N=$!
D=$2; shift 2; sleep 3; ./gestes98 /tmp/k.sock clic:200,200; pmap $N > /tmp/profil.map; ./sonde $N 150 $D & ./gestes98 /tmp/k.sock "$@"; kill $N; wait $N 2>/dev/null; kill $P; mv /tmp/profil.$N /tmp/profil.bin
