#!/bin/sh
# kernel/build.sh SOURCE OBJECTS: cross-compile the kernel WIN98 on Linux, from the source of NetBSD 11.1 (syssrc.tgz, src.tgz, sharesrc.tgz, gnusrc.tgz)
set -eu
K=$(cd "$(dirname "$0")" && pwd); S=$(cd "$1" && pwd); mkdir -p "$2"; O=$(cd "$2" && pwd)
for p in "$K"/*.patch; do
	if patch -d "$S" -p1 -R -s -f --dry-run < "$p" >/dev/null 2>&1; then echo "$(basename "$p"): applied already"
	else patch -d "$S" -p1 -N < "$p"; fi	# one that does not fit ends this script: Windows' Setup needs user-segments
done
cp "$K/WIN98" "$S/sys/arch/i386/conf/"
cd "$S" && ./build.sh -U -O "$O" -T "$O/tools" -m i386 -j"$(nproc)" tools kernel=WIN98
ls -l "$O/sys/arch/i386/compile/WIN98/netbsd"
