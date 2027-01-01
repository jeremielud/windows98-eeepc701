#!/bin/sh
# stick.sh: start the USB stick build/stick.img in QEMU, much as the 701 would (USB 2, SSE2 without NX, 512 MB, one processor)
# STICK=file or none; DISK=image of the internal disk; KEEP=1: changes of that disk stay
D=$(cd "$(dirname "$0")/.." && pwd); V=$D/vm; S=; U=
[ -z "${DISK:-}" ] || S="-drive file=$DISK,format=raw,if=ide,index=0,snapshot=$([ -n "${KEEP:-}" ] && echo off || echo on)"
[ "${STICK:-}" = none ] || U="-drive file=${STICK:-$D/build/stick.img},format=raw,if=none,id=stick,cache=unsafe -device usb-storage,drive=stick,bootindex=0"
setsid nohup qemu-system-i386 -accel kvm -cpu pentium3,+sse2,+clflush -m 512 -smp 1 $S -device usb-ehci $U \
 -nic user,model=e1000,hostfwd=tcp:127.0.0.1:2243-:22 -vga std -device usb-tablet -display none ${EXTRA:-} -pidfile $V/qemu.pid \
 -monitor unix:$V/mon.sock,server,nowait -qmp unix:$V/qmp.sock,server,nowait -serial file:$V/serial.log > $V/qemu.log 2>&1 < /dev/null &
