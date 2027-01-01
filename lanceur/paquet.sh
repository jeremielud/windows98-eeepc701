#!/bin/sh
# paquet.sh : build/windows98-platine.tgz (la VM doit tourner, lanceur et SDL y sont compilés)
set -eu
D=$(cd "$(dirname "$0")/.." && pwd); T=$(mktemp -d); mkdir -p $T/windows98-platine/icones; cd $T/windows98-platine
cp $D/build/neo98-platine $D/lanceur/poser.sh .; cp -r $D/lanceur/icones/. icones/
cp $D/build/sdl/libSDL2-2.0.so.3200 .; $D/vm/vm.sh ssh 'cat /root/lanceur/platine-windows98' > platine-windows98
[ -s libSDL2-2.0.so.3200 ] && [ -s platine-windows98 ]
tar -C $T -czf $D/build/windows98-platine.tgz windows98-platine; rm -rf "$T"; ls -la $D/build/windows98-platine.tgz
