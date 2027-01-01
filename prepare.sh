#!/bin/sh
# prepare.sh [TAG]: fetch Neo98 and apply the port to it, in neo98/. Without TAG, the version in port/NEO98.
# With one, port/NEO98 and the patch are written again for that version.
set -eu
cd "$(dirname "$0")"
URL=${NEO98_URL:-https://github.com/horvath456/neo98}
read -r TAG COMMIT < port/NEO98
[ ! -e neo98 ] || { echo "neo98/ already exists, remove it first"; exit 1; }
git clone -q "$URL" neo98
if [ -n "${1:-}" ]; then
	# first as it was, then over to the new version: git merges what Neo98 changed in the same files
	TAG=$1; git -C neo98 checkout -q -B netbsd-i386 "$COMMIT"
	git -C neo98 apply --index ../port/neo98-netbsd-i386.patch
	git -C neo98 -c user.name=port -c user.email=port@localhost commit -qm port
	PORT=$(git -C neo98 rev-parse HEAD); COMMIT=$(git -C neo98 rev-parse "$TAG^{commit}")
	git -C neo98 checkout -q -B netbsd-i386 "$COMMIT"
	git -C neo98 -c user.name=port -c user.email=port@localhost cherry-pick -n "$PORT"
	git -C neo98 diff HEAD --no-ext-diff > port/neo98-netbsd-i386.patch
	echo "$TAG $COMMIT" > port/NEO98
else
	git -C neo98 checkout -q -B netbsd-i386 "$COMMIT"
	git -C neo98 apply ../port/neo98-netbsd-i386.patch
fi
cp port/src/* neo98/src/
cp port/tools/* neo98/tools/
# a table that Neo98 generates in its own build
(cd neo98 && python3 -c "import sys; sys.path.insert(0, 'tools'); import arm64_sdk; arm64_sdk.generate_table()")
echo "neo98/ is ready: $TAG"
