#!/bin/sh
# frappe.sh (VM) : appels système et temps pendant 100 lettres
cd /root; export PLATINE_ASSETS=/root/platine/assets PLATINE_POLICES=/root/platine/polices PLATINED_SOCKET=/tmp/k.sock HOME=/root/h SDL_AUDIODRIVER=dummy LD_LIBRARY_PATH=/opt/platine/lib/sdl2-platine
rm -f /tmp/k.sock /tmp/kt; ./platine/platined --backend headless --taille 800x480 --socket /tmp/k.sock --polices /root/platine/polices >/dev/null 2>&1 & P=$!
sleep 1; ./neo98-platine --quiet --exe 'C:\WINDOWS\NOTEPAD.EXE' --drive-c /root/e/C >/tmp/k.log 2>&1 & N=$!
sleep 3; ./gestes98 /tmp/k.sock clic:200,200 texte:abc
u() { ps -o utime= -o time= -o minflt= -o majflt= -p $N; }; u; ps -o time= -p $N
[ -n "$1" ] && ktrace -t csu -f /tmp/kt -p $N
./gestes98 /tmp/k.sock texte:$(printf 'abcdefghij%.0s' 1 2 3 4 5 6 7 8 9 10)
[ -n "$1" ] && { ktrace -C; kdump -f /tmp/kt | awk '$4=="CALL"{split($5,a,"(");n[a[1]]++} /PSIG|SIG[A-Z]/{s[$5" "$6]++} END{for(i in n)print n[i],i; for(i in s)print s[i],"SIGNAL",i}' | sort -rn | head -20; rm -f /tmp/kt; }
u; ps -o time= -p $N; kill $N; wait $N 2>/dev/null; kill $P
