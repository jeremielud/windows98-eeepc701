# Installe l'ISO française avec neo98-cli (version Linux officielle) et nos scripts ; 
# Usage : installer-fr.py image.iso fichier-cle   (une ligne, 25 caracteres)
import sys, re, os
from pathlib import Path
D=Path(__file__).resolve().parents[1]; A=D/'linux/app/NEO98.AppDir/usr'
iso, cle = map(Path, sys.argv[1:3])
os.environ.update(NEO98_TOOLKIT=str(A/'lib/neo98/toolkit'), NEO98_CLI=str(A/'bin/neo98-cli'), HOME=str(D/'linux/home'),
                  XDG_STATE_HOME=str(D/'linux/home/state'), TMPDIR=str(D/'linux/tmp'))
for d in ('home','tmp','travail'): (D/'linux'/d).mkdir(exist_ok=True)
sys.path.insert(0,str(D/'neo98/tools'))
import setup_win98 as s, direct_setup
def no_qemu(*a,**k): raise RuntimeError("repli QEMU desactive : l'installation directe a echoue")
s.require_commands=no_qemu
key=cle.read_text().strip()
sys.exit(s.setup(iso, folder=D/'linux/C', work_root=D/'linux/travail', product_key=key, user=True))
