#!/bin/sh
# essai.sh programme [VAR=val…] : copie un binaire dans la VM, lève PaX MPROTECT, l'exécute (45 s au plus)
D=$(cd "$(dirname "$0")" && pwd); P=$1; N=$(basename $P); shift
gzip -1 -c $P | $D/vm.sh ssh "cat > /root/$N.gz" && $D/vm.sh ssh "cd /root && gunzip -f $N.gz && chmod +x $N && paxctl +ma $N && env $* timeout 45 ./$N 2>&1 | tail -${LIGNES:-25}; echo fin"
