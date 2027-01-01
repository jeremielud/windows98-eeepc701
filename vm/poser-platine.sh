#!/bin/sh
D=$(cd "$(dirname "$0")/.." && pwd); $D/essais/objets.sh $(grep -v neo98_cli $D/build/toutes.txt); $D/essais/lier-platine.sh 2>&1 | grep -E "error|undefined"
gzip -1 -c $D/build/neo98-platine | $D/vm/vm.sh ssh 'cat > /root/n.gz; cd /root; gunzip -c n.gz > neo98-platine; rm n.gz; chmod +x neo98-platine; paxctl +ma neo98-platine'
