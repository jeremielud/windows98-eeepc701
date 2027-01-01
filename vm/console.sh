#!/bin/sh
# console.sh arguments de win98… : les fait lancer par l'utilisateur de la console de la VM (par son .profile, connexion automatique)
D=$(cd "$(dirname "$0")" && pwd)
$D/vm.sh ssh "cat > /home/${VM_USER:-user}/.profile; pkill neo98-console; sleep 1; pkill -t ttyE0 login; true" <<F
if [ "\$(tty)" = /dev/ttyE0 ]; then $ENVV win98 $*; fi
F
sleep "${DEPART:-4}"
