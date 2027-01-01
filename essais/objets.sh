#!/bin/bash
# objets.sh : compile en parallèle les sources d'exécution pour NetBSD/i386 dans build/obj (seulement ce qui a changé)
D=$(cd "$(dirname "$0")/.." && pwd); cd $D/neo98; export D O=$D/build/obj; mkdir -p $O; 
un() { s=$1; b=$(basename $s); o=$O/${b%.*}.o; [ -f $o ] && [ -z "$(find $s src/*.h tools/*.h $(grep -oE '"[^"]+\.inc"' $s | tr -d '"' | sed 's#^#src/#' | xargs -r ls 2>/dev/null) -newer $o -print -quit)" ] && exit 0
 x=; [ $b = registry.cpp ] && x=-DNEO98_NO_REGISTRY_IMAGE
 if $D/essais/compiler.sh $o -c -DNEO98_RUNTIME_CONTENT -g0 -O2 -w $x $s > $O/$b.err 2>&1; then rm $O/$b.err; else rm -f $o; echo "ECHEC $b $(grep -m1 'error' $O/$b.err)"; fi; }
export -f un; printf '%s\n' "$@" | nice xargs -P${J:-6} -I{} bash -c 'un {}'
