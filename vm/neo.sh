#!/bin/sh
# neo.sh 'C:\PROG.EXE' [options neo98 ; VARS=… devant via ENVV] : lance neo98 dans la VM
D=$(cd "$(dirname "$0")" && pwd); P=$1; shift
$D/vm.sh ssh "cd /root; HOME=/root/h; export HOME; time env $ENVV timeout ${T:-40} ./neo98 --exe '$P' --drive-c /root/e/C --time-limit 30 $* 2>&1 | tail -${LIGNES:-40}; echo fin"
