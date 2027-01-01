#!/bin/sh
# lier.sh : lie neo98-cli pour NetBSD/i386
D=$(cd "$(dirname "$0")/.." && pwd); L=$(for s in $(cat $D/build/toutes.txt); do b=$(basename $s); [ $b = host_state_alloc_linux.cpp ] || echo $D/build/obj/${b%.*}.o; done)
exec $D/essais/compiler.sh $D/build/neo98-cli $L "$@"
