#!/bin/sh
# package.sh: build/win98-netbsd-i386.tgz, after scripts/link-console.sh and scripts/link-cli.sh. No file of Microsoft is in it.
set -eu
D=$(cd "$(dirname "$0")/.." && pwd); B=$D/build; T=$(mktemp -d); W=$T/win98; mkdir -p "$W/share/setup/tools"
cp "$B/neo98-console" "$B/neo98-cli" "$B/win98" "$B/host98" "$B/eee98" "$D/console/win98rc" "$D/console/win98-update" "$D/console/install.sh" "$D/COPYING" "$W"
cp "$B/WIFI.EXE" "$B/EEEPC.EXE" "$B/CAMERA.EXE" "$B/EEEMENU.EXE" "$W/share"
# Neo98's installer of Windows 98, and what the stick needs to use it
cp "$D/installer/setup98.py" "$D/installer/mbr.bin" "$W/share"; cp -r "$D/installer/slow" "$W/share"; rm -rf "$W/share/slow/__pycache__"
python3 - "$D/neo98" "$W/share/setup" <<'P'
# tools/direct_setup.py and the modules of Neo98 that it and its steps use
import re, shutil, sys
from pathlib import Path
source, target = Path(sys.argv[1]) / 'tools', Path(sys.argv[2]) / 'tools'
seen, todo = set(), ['direct_setup', 'setup_win98', 'win98_import', 'win98_first_boot']
steps = source / 'direct_setup'
words = lambda text: [w.split(' ')[0] for m in re.findall(r'^\s*(?:from|import)\s+([\w, ]+)', text, re.M) for w in re.split(r',\s*', m.strip())] + re.findall(r"['\"/](\w+)\.py", text)
for path in steps.rglob('*.py'): todo += words(path.read_text())
while todo:
    name = todo.pop(); path = source / f'{name}.py'
    if name in seen or not path.is_file(): continue
    seen.add(name); shutil.copy(path, target); todo += words(path.read_text())
for path in source.glob('*.json'): shutil.copy(path, target)
shutil.copytree(steps, target / 'direct_setup', ignore=shutil.ignore_patterns('__pycache__'))
P
iconv -f utf-8 -t iso-8859-1 "$D/installer/win98-live" > "$W/win98-live"; cp "$D/installer/win98live.rc" "$W"
{ echo "$(cut -d' ' -f1 "$D/port/NEO98")-$(git -C "$D" rev-parse --short=7 HEAD)"; } > "$W/share/version"
tar -C "$T" --owner=0 --group=0 -czf "$B/win98-netbsd-i386.tgz" win98; cp "$W/share/version" "$B/version"; rm -rf "$T"
(cd "$B" && sha256sum win98-netbsd-i386.tgz > SHA256); ls -l "$B/win98-netbsd-i386.tgz"; cat "$B/version"
