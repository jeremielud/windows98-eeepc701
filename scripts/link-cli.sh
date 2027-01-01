#!/bin/sh
# link-cli.sh: build/neo98-cli, the command line version of Neo98: it runs Windows' own Setup, and the tests
set -e
D=$(cd "$(dirname "$0")/.." && pwd); cd "${NEO98:-$D/neo98}"; O=${OBJ:-$D/build/obj}
L=$(for s in $(cat "$D/build/sources.txt"); do b=$(basename $s); [ $b = host_state_alloc_linux.cpp ] || echo "$O/${b%.*}.o"; done)
"$D/scripts/cxx.sh" "$D/build/neo98-cli" $L "$@"
llvm-strip-19 "$D/build/neo98-cli"
