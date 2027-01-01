#!/bin/sh
# vm.sh start|stop|ssh cmd… : VM NetBSD jetable (surcouche de l'image brute donnée par BUILD_IMG), port 2243
D=$(cd "$(dirname "$0")" && pwd); V="-p 2243 -o StrictHostKeyChecking=no -o UserKnownHostsFile=$D/kh -o BatchMode=yes -o ConnectTimeout=3 -o LogLevel=ERROR"
case $1 in
start) [ -f $D/copie.qcow2 ] || qemu-img create -q -f qcow2 -F raw -b "${BUILD_IMG:?image disque NetBSD/i386}" $D/copie.qcow2
 setsid nohup qemu-system-i386 -accel kvm -cpu ${CPU:-host} -m ${MEM:-2048} -smp ${CPUS:-4} -boot c -drive file=$D/copie.qcow2,format=qcow2,if=ide,index=0 -nic user,model=e1000,hostfwd=tcp:127.0.0.1:2243-:22 -vga std -usb -device usb-tablet -display none ${EXTRA:-} -pidfile $D/qemu.pid -monitor unix:$D/mon.sock,server,nowait -qmp unix:$D/qmp.sock,server,nowait -serial file:$D/serie.log > $D/qemu.log 2>&1 < /dev/null &
 for i in $(seq 1 45); do timeout 4 ssh $V ${VM_HOST:-root@127.0.0.1} true 2>/dev/null && echo prete && exit 0; sleep 1; done; echo "pas de ssh"; exit 1;;
stop) timeout 8 ssh $V ${VM_HOST:-root@127.0.0.1} '/sbin/shutdown -p now' ;;
ssh) shift; exec ssh $V ${VM_HOST:-root@127.0.0.1} "PATH=/sbin:/usr/sbin:/bin:/usr/bin:/usr/pkg/bin; $*";;
esac
