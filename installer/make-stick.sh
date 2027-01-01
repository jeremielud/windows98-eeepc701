#!/bin/sh
# make-stick.sh: write the USB stick that starts and installs Windows 98 on an Eee PC 701.
# As root on NetBSD 11/i386 (a virtual machine will do) with at least 1 GB of memory. ALL OF THE DISK IS ERASED.
#
#   make-stick.sh -d sd0 -s SETS -p win98-netbsd-i386.tgz -k netbsd-win98 -i win98.iso [-l fr] [-u user]
#
#   -d  disk to write, 4 GB or more; also the image of one, through vnconfig (vnd0)
#   -s  folder with the sets of NetBSD 11.1/i386: base etc misc modules kern-GENERIC (.tgz)
#   -p  package of console/package.sh, or of a release       -k  kernel of kernel/build.sh
#   -i  your own Windows 98 Second Edition CD, in any language Neo98 knows: English, German, Spanish, French, Russian
#   -l  language and keyboard of the menu: en fr de es it    -u  name of the account (win98); it has no password
# The product key is not asked here: the stick asks for it on the 701.
set -eu
PATH=/sbin:/usr/sbin:/bin:/usr/bin:/usr/pkg/bin; export PATH
D= SETS= PACKAGE= KERNEL= CD= LANGUAGE=en USER98=win98
while getopts d:s:p:k:i:l:u: o; do case $o in
d) D=$OPTARG;; s) SETS=$OPTARG;; p) PACKAGE=$OPTARG;; k) KERNEL=$OPTARG;; i) CD=$OPTARG;; l) LANGUAGE=$OPTARG;; u) USER98=$OPTARG;; *) exit 2;; esac; done
for f in "$D" "$SETS" "$PACKAGE" "$KERNEL" "$CD"; do [ -n "$f" ] || { sed -n '2,15s/^# \{0,1\}//p' "$0"; exit 2; }; done
[ "$(id -u)" = 0 ] || { echo "run this as root"; exit 1; }
[ "$D" != "$(sysctl -n kern.root_device)" ] || { echo "$D is the disk this system runs from"; exit 1; }
printf 'Everything on %s will be erased. Type %s to go on: ' "$D" "$D"; read -r A; [ "$A" = "$D" ] || exit 1

# the functions of the installer make the disk; the numbers of the disk come from its label here
mkdir -p /usr/local/share/win98; HERE=$(cd "$(dirname "$0")" && pwd)
WIN98_LIBRARY=1; . "$HERE/win98-live"
set -eu
T=/mnt; LOG=/var/log/win98-stick.log; MBR=$HERE/mbr.bin; : >$LOG
SECTORS=$(disklabel "$D" 2>/dev/null | awk '/^total sectors:/ { print $3 }')
sectors() { echo "$SECTORS"; }
say() { echo "== $*"; }
say "disk"; prepare_disk || { tail $LOG; exit 1; }
trap 'cd /; umount $T/tmp 2>/dev/null; umount $T/dev 2>/dev/null; umount $T' EXIT
say "NetBSD"
for s in base etc misc modules kern-GENERIC; do tar -xzpf "$SETS/$s.tgz" -C $T; done
mv $T/netbsd $T/netbsd.generic; cp "$KERNEL" $T/netbsd; chmod 755 $T/netbsd
mkdir -p $T/home $T/kern $T/proc $T/cd $T/setup98
(cd $T/dev && sh MAKEDEV all)
cat >$T/etc/fstab <<F
ROOT.a	/	ffs	rw,log,noatime	1 1
ROOT.b	none	swap	sw,dp	0 0
tmpfs	/tmp	tmpfs	rw,-m1777,-s64M	0 0
kernfs	/kern	kernfs	rw
ptyfs	/dev/pts	ptyfs	rw
procfs	/proc	procfs	rw,linux
F
cat >$T/etc/rc.conf <<F
. /etc/defaults/rc.conf
rc_configured=YES
hostname=win98
wscons=YES
dhcpcd=YES
dhcpcd_flags="-q -b"
wpa_supplicant=YES
wpa_supplicant_flags="-B -i ath0 -c /etc/wpa_supplicant.conf"
powerd=YES
sshd=NO
postfix=NO
cron=NO
inetd=NO
makemandb=NO
savecore=NO
F
# WIFI.EXE writes the networks here
printf 'ctrl_interface=/var/run/wpa_supplicant\nctrl_interface_group=wheel\nupdate_config=1\n' >$T/etc/wpa_supplicant.conf; chmod 600 $T/etc/wpa_supplicant.conf
texts "$LANGUAGE"; echo "encoding $KEYS" >>$T/etc/wscons.conf; echo "$LANGUAGE" >$T/etc/win98-language
# the files that were read give way first, not the memory of Windows
printf 'vm.filemin=5\nvm.filemax=10\nvm.anonmin=60\nvm.anonmax=95\n' >>$T/etc/sysctl.conf
echo 'vfs.wapbl.flush_disk_cache=0' >>$T/etc/sysctl.conf	# the SSD of the 701; the installer takes it out elsewhere
# the account, logged in on the console by itself
chroot $T useradd -m -G wheel,operator -s /bin/sh "$USER98"
printf '\nwin98:\\\n\t:al=%s:tc=Pc:\n' "$USER98" >>$T/etc/gettytab
sed -i 's|^ttyE0.*|ttyE0	"/usr/libexec/getty win98"	wsvt25	on secure|' $T/etc/ttys
printf 'export PATH=/usr/local/bin:/sbin:/usr/sbin:/bin:/usr/bin\n[ "$(tty)" != /dev/ttyE0 ] || win98\n' >$T/home/$USER98/.profile
cat >$T/boot.cfg <<F
banner=Windows 98 on the Eee PC 701 (NetBSD)
timeout=2
default=1
menu=Windows 98:boot netbsd
menu=Another PC (VESA graphics):vesa 800x600x32;boot netbsd
menu=NetBSD GENERIC:boot netbsd.generic
menu=Single user:boot netbsd -s
F
say "Python, cabextract, nasm"
mount -t null /dev $T/dev; mount -t tmpfs tmpfs $T/tmp
cp -Rp /etc/openssl/certs $T/etc/openssl/ 2>/dev/null || true
cp /etc/resolv.conf $T/etc/resolv.conf
PKG_PATH=https://cdn.netbsd.org/pub/pkgsrc/packages/NetBSD/i386/11.1/All chroot $T pkg_add -I python313 cabextract nasm >>$LOG 2>&1 || { tail $LOG; exit 1; }
rm -rf $T/etc/resolv.conf $T/usr/pkg/lib/python3.13/test $T/usr/pkg/lib/python3.13/idlelib; ln -sf python3.13 $T/usr/pkg/bin/python3
say "Windows 98 on NetBSD"
mkdir $T/tmp/p; tar -xzf "$PACKAGE" -C $T/tmp/p; chroot $T sh /tmp/p/win98/install.sh stick
say "the CD, and Windows' Setup up to the product key"
cp "$CD" $T/cd/win98.iso
chroot $T env PATH=/usr/pkg/bin:$PATH TMPDIR=/var/tmp python3 /usr/local/share/win98/setup98.py prepare /cd/win98.iso /setup98
# the trial runs from what is laid out so far
mkdir -p $T/home/$USER98/win98/C
(cd $T/setup98/direct-*/m/C && find . -path ./NEOINF -prune -o -print | pax -rw -pe -d $T/home/$USER98/win98/C); cp -p $T/setup98/direct-*/m/C.registry $T/home/$USER98/win98/
chroot $T chown -R "$USER98:users" /home/$USER98
say "boot program"; install_boot || { tail $LOG; exit 1; }
say "done"; df -h $T
