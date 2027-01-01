#!/bin/sh
# link-console.sh: build/neo98-console (the whole screen of the console), its launcher win98, the helpers and the utilities
D=$(cd "$(dirname "$0")/.." && pwd); cd "${NEO98:-$D/neo98}" || exit 1; O=${OBJ:-$D/build/obj}
"$D/scripts/cxx.sh" "$O/neo98_console.o" -c -DNEO98_RUNTIME_CONTENT -g0 -O2 -w tools/neo98_console.cpp || exit 1
L=$(for s in $(cat "$D/build/sources.txt"); do b=$(basename $s); case $b in host_state_alloc_linux.cpp|neo98_cli.cpp) ;; *) echo "$O/${b%.*}.o";; esac; done)
"$D/scripts/cxx.sh" "$D/build/neo98-console.g" "$O/neo98_console.o" $L || exit 1
llvm-strip-19 -o "$D/build/neo98-console" "$D/build/neo98-console.g"
R=${SYSROOT:-$D/sysroot}
netbsd() { N=$1; shift; clang-19 --target=i486-unknown-netbsdelf --sysroot="$R" -B"$R/usr/lib" -L"$R/usr/lib" -fuse-ld=lld-19 -march=pentium-m -std=gnu99 -O2 -Wall -Wextra -s -o "$D/build/$N" "$@" -li386 -lm -lgcc -lc; }
netbsd win98 "$D/console/win98.c" && netbsd host98 "$D/utilities/host98.c" && netbsd eee98 "$D/console/eee98.c" && "$D/utilities/build.sh" || exit 1
ls -la "$D/build/neo98-console" "$D/build/win98" "$D/build/host98" "$D/build/eee98" "$D"/build/*.EXE
