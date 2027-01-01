#!/bin/bash
# objects.sh: compile Neo98 with the port, for NetBSD/i386, into build/obj (only what changed; J jobs at a time)
D=$(cd "$(dirname "$0")/.." && pwd); export D N=${NEO98:-$D/neo98} O=${OBJ:-$D/build/obj}; mkdir -p "$O"; cd "$N" || exit 1
python3 "$D/scripts/sources.py" "$N" > "$D/build/sources.txt" || exit 1
one() {
	s=$1; b=$(basename "$s"); o=$O/${b%.*}.o
	[ -f "$o" ] && [ -z "$(find "$s" src/*.h tools/*.h $(grep -oE '"[^"]+\.inc"' "$s" | tr -d '"' | sed 's#^#src/#' | xargs -r ls 2>/dev/null) -newer "$o" -print -quit)" ] && exit 0
	x=; [ "$b" = registry.cpp ] && x=-DNEO98_NO_REGISTRY_IMAGE
	if "$D/scripts/cxx.sh" "$o" -c -DNEO98_RUNTIME_CONTENT -g0 -O2 -w $x "$s" > "$O/$b.err" 2>&1; then rm "$O/$b.err"
	else rm -f "$o"; echo "FAILED $b $(grep -m1 error "$O/$b.err")"; exit 1; fi
}
export -f one; nice xargs -P"${J:-$(nproc)}" -I{} bash -c 'one {}' < "$D/build/sources.txt"
