#!/bin/sh
# poser.sh : recompile ce qui a changé, lie, copie neo98 dans la VM
D=$(cd "$(dirname "$0")/.." && pwd); $D/essais/objets.sh $(cat $D/build/toutes.txt); $D/essais/lier.sh 2>&1 | grep -E "error|undefined" ; llvm-strip-19 -o $D/build/neo98 $D/build/neo98-cli
gzip -1 -c $D/build/neo98 | $D/vm/vm.sh ssh 'cat > /root/neo98.gz; cd /root; gunzip -f neo98.gz; chmod +x neo98; paxctl +ma neo98'
