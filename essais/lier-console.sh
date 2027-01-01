#!/bin/sh
# lier-console.sh : compile et lie neo98-console (plein écran sur la console) et son lanceur win98
D=$(cd "$(dirname "$0")/.." && pwd); cd "$D/neo98" || exit 1
"$D/essais/compiler.sh" "$D/build/obj/neo98_console.o" -c -DNEO98_RUNTIME_CONTENT -g0 -O2 -w tools/neo98_console.cpp || exit 1
L=$(for s in $(cat "$D/build/toutes.txt"); do b=$(basename $s); case $b in host_state_alloc_linux.cpp|neo98_cli.cpp) ;; *) echo "$D/build/obj/${b%.*}.o";; esac; done)
"$D/essais/compiler.sh" "$D/build/neo98-console.g" "$D/build/obj/neo98_console.o" $L || exit 1
llvm-strip-19 -o "$D/build/neo98-console" "$D/build/neo98-console.g"
R=${SYSROOT:-$D/sysroot}
clang-19 --target=i486-unknown-netbsdelf --sysroot="$R" -B"$R/usr/lib" -L"$R/usr/lib" -fuse-ld=lld-19 -march=pentium-m -std=gnu99 -O2 -Wall -Wextra -s \
 -o "$D/build/win98" "$D/console/win98.c" -li386 -lm -lgcc -lc || exit 1
ls -la "$D/build/neo98-console" "$D/build/win98"
