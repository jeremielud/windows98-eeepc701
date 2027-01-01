#!/bin/sh
# poser.sh [dossier Applications] : à lancer en root dans le dossier du paquet, sur la machine NetBSD.
# Pose Neo98 et son lanceur. Ne touche ni au noyau, ni à la SDL de ScummVM. « poser.sh retirer [dossier] » enlève tout.
set -eu
export PATH=/sbin:/usr/sbin:/bin:/usr/bin; O=/opt/platine
if [ "${1:-}" = retirer ]; then
	rm -f $O/libexec/neo98-platine $O/lib/neo98/libSDL2-2.0.so.3200 "${2:-/Applications}/Windows 98" \
	    $O/assets/icones/app-windows98-16.argb $O/assets/icones/app-windows98-32.argb $O/assets/icones/menu/app-windows98.xpm
	rmdir $O/lib/neo98 2>/dev/null || true; echo retire; exit 0
fi
A=${1:-/Applications}
[ -d "$A" ] || { echo "dossier introuvable : $A"; exit 1; }
mkdir -p $O/libexec $O/lib/neo98 $O/assets/icones/menu
pose() { cp "$1" "$2.neuf"; chown root:wheel "$2.neuf"; chmod "$3" "$2.neuf"; [ -z "${4:-}" ] || paxctl "$4" "$2.neuf"; mv "$2.neuf" "$2"; }
pose neo98-platine $O/libexec/neo98-platine 755 +ma
pose libSDL2-2.0.so.3200 $O/lib/neo98/libSDL2-2.0.so.3200 644
for i in app-windows98-16.argb app-windows98-32.argb menu/app-windows98.xpm; do pose icones/$i $O/assets/icones/$i 644; done
pose platine-windows98 "$A/Windows 98" 755
ldd $O/libexec/neo98-platine | grep 'not found' && exit 1
echo pose
