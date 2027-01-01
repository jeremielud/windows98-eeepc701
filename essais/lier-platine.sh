#!/bin/sh
# lier-platine.sh : compile et lie neo98-platine (interface dans une fenêtre de Platine)
D=$(cd "$(dirname "$0")/.." && pwd); P=$D/../platine; cd $D/neo98
$D/essais/compiler.sh $D/build/obj/neo98_platine.o -c -DNEO98_RUNTIME_CONTENT -g0 -O2 -w -I$D/sysroot/SDL2-2.32.10/include tools/neo98_platine.cpp || exit 1
L=$(for s in $(cat $D/build/toutes.txt); do b=$(basename $s); case $b in host_state_alloc_linux.cpp|neo98_cli.cpp) ;; *) echo $D/build/obj/${b%.*}.o;; esac; done)
$D/essais/compiler.sh $D/build/neo98-platine.g $D/build/obj/neo98_platine.o $L ${SDL_LIB:-$P/build/sdl2-platine/libSDL2-2.0.so.0} -Wl,--allow-shlib-undefined -Wl,-rpath,/opt/platine/lib/neo98 || exit 1
llvm-strip-19 -o $D/build/neo98-platine $D/build/neo98-platine.g; ls -la $D/build/neo98-platine
