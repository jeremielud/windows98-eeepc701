#!/bin/sh
# poser-console.sh [win98] : copie win98 (et neo98-console, sauf si « win98 » est donné) dans la VM, et redonne la console à l'utilisateur
D=$(cd "$(dirname "$0")/.." && pwd); V=$D/vm/vm.sh
[ "${1:-}" = win98 ] || gzip -1c "$D/build/neo98-console" | $V ssh 'L=/usr/local/libexec; mkdir -p $L /usr/local/bin; rm -f $L/neo98-console.n; gunzip -c > $L/neo98-console.n; chmod 755 $L/neo98-console.n; paxctl +ma $L/neo98-console.n; mv $L/neo98-console.n $L/neo98-console'
$V ssh 'B=/usr/local/bin/win98; cat > $B.n; chown root:wheel $B.n; chmod 4755 $B.n; mv $B.n $B; pkill neo98-console; sleep 1; pkill -t ttyE0 login; true' < "$D/build/win98"
