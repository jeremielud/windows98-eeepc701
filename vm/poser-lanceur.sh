#!/bin/sh
# compile le lanceur dans la VM avec les objets natifs de Platine
D=$(cd "$(dirname "$0")/.." && pwd)
tar -C $D/lanceur -cf - platine-windows98.c icones | $D/vm/vm.sh ssh 'mkdir -p /root/lanceur; cd /root/lanceur; tar -xf - 2>/dev/null; X=/usr/X11R7; P=/root/platine
F="-O2 -std=gnu99 -D_NETBSD_SOURCE -DPTK_SANS_X11 -I$P/toolbox -I$X/include/pixman-1 -I$X/include/freetype2"
[ -s pf.o ] || cc $F -w -c -o pf.o $P/toolbox/ptk_plateforme_platined.c || exit 1
cc -O2 -std=gnu99 -D_NETBSD_SOURCE -Wall -Wextra -DPTK_SANS_X11 -I$P/toolbox -I$X/include/pixman-1 -I$X/include/freetype2 -o platine-windows98 platine-windows98.c $P/ptk_app-n.o $P/ptk_ecran-n.o pf.o $P/ptk-n.o $P/ptk_xpm-n.o $P/ptk_identite-n.o $P/ptk_aide-n.o $P/ptk_cible-n.o $P/ptk_theme-n.o $P/ptk_md-n.o $P/ptk_langue-n.o $P/ptk_image-n.o -L$X/lib -Wl,-R$X/lib -lpixman-1 -lfreetype -lm 2>&1 | head -30; ls -la platine-windows98
mkdir -p /opt/platine/libexec /root/platine/assets/icones/menu; cp icones/menu/*.xpm /root/platine/assets/icones/menu/; ln -f /root/neo98-platine /opt/platine/libexec/neo98-platine; cp icones/*.argb /root/platine/assets/icones/ 2>/dev/null || { mkdir -p /root/platine/assets/icones; cp icones/*.argb /root/platine/assets/icones/; }'
