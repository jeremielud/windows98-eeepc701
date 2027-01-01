#!/bin/sh
# install.sh: as root on NetBSD/i386, in the folder of the package. "install.sh remove" takes it away again.
set -eu
PATH=/sbin:/usr/sbin:/bin:/usr/bin; export PATH
L=/usr/local/libexec; B=/usr/local/bin; S=/etc/sysctl.conf
[ "$(id -u)" = 0 ] || { echo "run this as root"; exit 1; }
if [ "${1:-}" = remove ]; then
	rm -f $L/neo98-console $B/win98
	echo "removed; machdep.user_ldt in $S and ~/win98 are left as they are"; exit 0
fi
cd "$(dirname "$0")"
mkdir -p $L $B
cp neo98-console $L/neo98-console.new; chown root:wheel $L/neo98-console.new; chmod 755 $L/neo98-console.new
paxctl +ma $L/neo98-console.new	# it writes code, and needs its addresses
mv $L/neo98-console.new $L/neo98-console
cp win98 $B/win98.new; chown root:wheel $B/win98.new; chmod 4755 $B/win98.new; mv $B/win98.new $B/win98
# segments for users other than root
sysctl -w machdep.user_ldt=1 >/dev/null
grep -q '^machdep.user_ldt' $S 2>/dev/null || echo 'machdep.user_ldt=1' >> $S
if ldd $L/neo98-console | grep 'not found'; then exit 1; fi
echo "installed. Put drive C: of Windows 98 in ~/win98/C, then start: win98"
