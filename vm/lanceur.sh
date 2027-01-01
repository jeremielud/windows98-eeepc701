#!/bin/sh
# lanceur.sh sortie.png geste… : le lanceur « Windows 98 » dans platined sans écran (VM), joue les gestes, capture
# INIT : commandes à faire avant, dans la VM (HOME=/root/hl)
D=$(cd "$(dirname "$0")" && pwd); S=$1; shift; G=; for g in "$@"; do G="$G '$g'"; done
$D/vm.sh ssh "cd /root; rm -f /tmp/l.sock /tmp/lfin.ppm; mkdir -p hl/.config/platine; export HOME=/root/hl PLATINE_ASSETS=/root/platine/assets PLATINE_POLICES=/root/platine/polices PLATINED_SOCKET=/tmp/l.sock PLATINE_NATIF=1 SDL_AUDIODRIVER=dummy; $INIT
./platine/platined --backend headless --taille 800x480 --socket /tmp/l.sock --polices /root/platine/polices >/tmp/platined.log 2>&1 & PS=\$!
sleep 1; ./lanceur/platine-windows98 >/tmp/lanceur.log 2>&1 & L=\$!
sleep 1; ./gestes98 /tmp/l.sock $G capture:/tmp/lfin.ppm; pgrep -lf '[/]opt/platine/libexec/neo98'; pkill -P \$L; sleep 1; kill \$L; kill \$PS; head -5 /tmp/lanceur.log; cat hl/.config/platine/windows98-programmes 2>/dev/null; gzip -1 -c /tmp/lfin.ppm > /tmp/lfin.gz" && $D/vm.sh ssh 'cat /tmp/lfin.gz' | gunzip | python3 -c "import sys,io;from PIL import Image;Image.open(io.BytesIO(sys.stdin.buffer.read())).save('$S')"
