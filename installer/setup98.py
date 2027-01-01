#!/usr/pkg/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""setup98.py prepare|check|install ISO WORK [TARGET]: Windows 98 from its CD, with Windows' own Setup engine, by
tools/direct_setup.py of Neo98.

prepare   what comes before the product key; it may run long before, on another computer, and WORK be copied
check     whether Windows accepts the product key on standard input; WORK is afterwards as it was
install   the rest, with the product key on standard input, into TARGET; WORK is gone afterwards
Exit code 3: Windows did not accept the key.
"""
import json, os, shutil, subprocess, sys, tempfile
from pathlib import Path
HERE = Path(__file__).resolve().parent
SETUP = Path(os.environ.get('WIN98_SETUP', HERE / 'setup')) / 'tools'
sys.dont_write_bytecode = True
os.environ.setdefault('NEO98_CLI', '/usr/local/libexec/neo98-cli')
os.environ.setdefault('WIN98_SLOW', '15')
slow = str(HERE / 'slow')
os.environ['PYTHONPATH'] = slow; sys.path[:0] = [slow, str(SETUP)]
sys.modules.pop('sitecustomize', None); import sitecustomize   # Python started without this folder
import direct_setup, setup_win98, win98_iso

def check(work, record):
    """Windows' own check, on the prepared tree. An accepted key gets into its registry: that goes back."""
    tree = next(work.glob('direct-*/seeded')).parent
    journal = tree / 'm/C.registry'
    with tempfile.TemporaryDirectory() as away:
        shutil.copy2(journal, away + '/journal')
        os.environ.update(NEO98_DIRECT_CLI=os.environ['NEO98_CLI'], NEO98_DIRECT_PRODUCT=str(record['product_type']))
        try: return subprocess.run([sys.executable, str(tree / 'tools/productkey.py'), str(tree / 'm')], input=sys.stdin.readline(), text=True).returncode
        finally: shutil.copy2(away + '/journal', journal)

def main():
    what, iso, work = sys.argv[1], *map(Path, sys.argv[2:4])
    note = work / 'record.json'
    if what == 'prepare':
        record = setup_win98.check_iso(iso)
        record.setdefault('sha256', 'known-by-content')
        record['product_type'] = record.get('product_type') or win98_iso.product_type(iso)
        reason = direct_setup.unsuited(iso)
        if reason: sys.exit(f'This CD cannot be installed: {reason}')
        # A key of the right form that no CD takes: the steps before the check are done, and stay.
        setup_win98.INSTALL_SPACE = 1300 << 20
        if not list(work.glob('direct-*/seeded')): direct_setup.install(iso, work / 'none', work, 'AAAAA-AAAAA-AAAAA-AAAAA-AAAAA', record, True)
        if not list(work.glob('direct-*/seeded')): sys.exit('not prepared')
        # Neo98 only notes it when Windows' own code stops; without these first sections the rest cannot succeed.
        log = next(work.glob('direct-*/install.log'))
        if b'protection fault' in log.read_bytes(): sys.exit(f'Windows\' Setup stopped with a fault, see {log}')
        note.write_text(json.dumps(record)); (work / 'product').write_text(f"{record['product_type']}\n")
        (work / 'language').write_text(setup_win98.iso_language(record).lower() + '\n')
        return 0
    record = json.loads(note.read_text())
    if what == 'check': return check(work, record)
    # Neo98 asks for 2 GiB, for all the steps; what comes after the key needs the drive once more.
    setup_win98.INSTALL_SPACE = 700 << 20
    return 0 if direct_setup.install(iso, Path(sys.argv[4]), work, sys.stdin.readline().strip().upper(), record, True) else 3
if __name__ == '__main__': sys.exit(main())
