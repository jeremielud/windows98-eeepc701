#!/bin/sh
# cle.sh : démarre l'image de clé USB build/cle.img comme sur le 701 (USB 2, processeur SSE2 sans NX, 512 Mo) ; FAUX_SSD=image : disque interne, jamais modifié
D=$(cd "$(dirname "$0")/.." && pwd); V=$D/vm
[ -z "${FAUX_SSD:-}" ] || S="-drive file=$FAUX_SSD,format=raw,if=ide,index=0,snapshot=on"
setsid nohup qemu-system-i386 -accel kvm -cpu pentium3,+sse2,+clflush -m 512 -smp 1 ${S:-} \
 -device usb-ehci -drive file=$D/build/cle.img,format=raw,if=none,id=cle,cache=unsafe -device usb-storage,drive=cle,bootindex=0 \
 -nic user,model=e1000,hostfwd=tcp:127.0.0.1:2243-:22 -vga std -device usb-tablet -display none -pidfile $V/qemu.pid \
 -monitor unix:$V/mon.sock,server,nowait -qmp unix:$V/qmp.sock,server,nowait -serial file:$V/serie.log > $V/qemu.log 2>&1 < /dev/null &
