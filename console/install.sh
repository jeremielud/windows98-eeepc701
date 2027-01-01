#!/bin/sh
# install.sh: as root on NetBSD/i386, in the folder of the package. "install.sh remove" takes it away again.
# "install.sh stick" adds the menu and the installer of the USB stick.
set -eu
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
L=/usr/local/libexec; B=/usr/local/bin; A=/usr/local/sbin; W=/usr/local/share/win98; S=/etc/sysctl.conf
[ "$(id -u)" = 0 ] || { echo "run this as root"; exit 1; }
if [ "${1:-}" = remove ]; then
	rm -f $L/neo98-console $L/neo98-cli $L/host98 $L/eee98 $B/win98 $A/win98-update $A/win98-live /etc/rc.d/win98rc /etc/rc.d/win98live
	rm -rf $W
	echo "removed; $S and ~/win98 are left as they are"; exit 0
fi
cd "$(dirname "$0")"
mkdir -p $L $B $A $W
put() {	# put file folder mode: replace it in one step, also while it runs
	cp "$1" "$2/$1.new"; chown root:wheel "$2/$1.new"; chmod "$3" "$2/$1.new"
	case $1 in neo98-*) paxctl +ma "$2/$1.new";; esac	# it writes code, and needs its addresses
	mv "$2/$1.new" "$2/$1"
}
put neo98-console $L 755; put neo98-cli $L 755; put host98 $L 755; put eee98 $L 4750
put win98 $B 4755; put win98-update $A 755
rm -rf $W/setup $W/slow; cp -R share/* $W/; chown -R root:wheel $W; chmod -R go+rX,go-w $W
put win98rc /etc/rc.d 555
if [ "${1:-}" = stick ]; then
	put win98-live $A 755
	cp win98live.rc /etc/rc.d/win98live; chmod 555 /etc/rc.d/win98live
	grep -q '^win98live=' /etc/rc.conf || echo 'win98live=YES' >> /etc/rc.conf
	: > /etc/win98-live
fi
for v in /dev/video0 /dev/video1; do if [ -e $v ]; then chgrp wheel $v; chmod 660 $v; fi; done
# segments for users other than root
sysctl -w machdep.user_ldt=1 >/dev/null
grep -q '^machdep.user_ldt' $S 2>/dev/null || echo 'machdep.user_ldt=1' >> $S
# scrolling at the edge of the touchpad, with the kernel in kernel/
grep -q 'edge_scroll' $S || echo 'hw.synaptics.edge_scroll?=1' >> $S
if ldd $L/neo98-console | grep 'not found'; then exit 1; fi
echo "installed. Put drive C: of Windows 98 in ~/win98/C, then start: win98"
