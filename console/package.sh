#!/bin/sh
# package.sh: build/win98-netbsd-i386.tgz, after essais/lier-console.sh
set -eu
D=$(cd "$(dirname "$0")/.." && pwd); T=$(mktemp -d); mkdir "$T/win98"
cp "$D/build/neo98-console" "$D/build/win98" "$D/console/install.sh" "$D/COPYING" "$T/win98"
tar -C "$T" --owner=0 --group=0 -czf "$D/build/win98-netbsd-i386.tgz" win98; rm -rf "$T"; ls -la "$D/build/win98-netbsd-i386.tgz"
