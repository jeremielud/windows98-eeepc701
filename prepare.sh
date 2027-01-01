#!/bin/sh
# prepare.sh: fetch Neo98 at the commit this port is based on, and apply the port to it (in neo98/)
set -eu
cd "$(dirname "$0")"
URL=${NEO98_URL:-https://github.com/horvath456/neo98}
COMMIT=e6031b5747d6900c2a49c9546e65bc2f38e084e2
[ ! -e neo98 ] || { echo "neo98/ already exists, remove it first"; exit 1; }
git clone -q "$URL" neo98
git -C neo98 checkout -q -B netbsd-i386 "$COMMIT"
git -C neo98 apply ../port/neo98-netbsd-i386.patch
cp port/src/* neo98/src/
cp port/tools/* neo98/tools/
# a table that Neo98 generates in its own build
(cd neo98 && python3 -c "import sys; sys.path.insert(0, 'tools'); import arm64_sdk; arm64_sdk.generate_table()")
echo "neo98/ is ready"
