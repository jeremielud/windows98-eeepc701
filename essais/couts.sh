#!/bin/sh
# couts.sh (dans la VM) : temps processeur de neo98-platine et de platined par geste
cd /root; export PLATINE_ASSETS=/root/platine/assets PLATINE_POLICES=/root/platine/polices PLATINED_SOCKET=/tmp/k.sock HOME=/root/h SDL_AUDIODRIVER=netbsd NEO98_TEST_PLATINE=1 NEO98_NATIVE_STATS=1 LD_LIBRARY_PATH=/opt/platine/lib/sdl2-platine
rm -f /tmp/k.sock; ./platine/platined --backend headless --taille 800x480 --socket /tmp/k.sock --polices /root/platine/polices >/dev/null 2>&1 & P=$!
sleep 1; if [ -n "$CMD" ]; then ${NEO:-./neo98-platine} --quiet --command "$CMD" --exe "$1" --drive-c /root/e/C >/tmp/k.log 2>&1 & else ${NEO:-./neo98-platine} $Q --exe "$1" --drive-c /root/e/C >/tmp/k.log 2>&1 & fi; N=$!
t() { ps -o time= -p $1 | awk -F: '{printf "%.2f", $1*60+$2}'; }
sleep 4; a=$(t $N); b=$(t $P); echo "demarrage      neo $a  platined $b"
shift; for g in "$@"; do n=${g%%=*}; v=${g#*=}; ./gestes98 /tmp/k.sock $(echo "$v" | tr '+' ' '); c=$(t $N); d=$(t $P); echo "$n neo $(echo "$c - $a" | bc)  platined $(echo "$d - $b" | bc)"; a=$c; b=$d; done
kill $N; wait $N 2>/dev/null; grep -a STATS /tmp/k.log; grep PLATINE /tmp/k.log | grep -c frames; kill $P
