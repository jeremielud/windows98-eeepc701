#!/bin/sh
# banc.sh : compile le banc d'essai du moteur et le lance dans la VM
D=$(cd "$(dirname "$0")/.." && pwd); cd $D/neo98 && mkdir -p ../build/o
FIXES="src/x86_cpu.cpp src/x86_address_space.cpp src/jit_memory.cpp"
$D/essais/compiler.sh ../build/test-cpu tools/test_netbsd_cpu.cpp $FIXES tools/host_netbsd_cpu.cpp tools/netbsd_bridge.S 2>&1 | grep -E 'error|undefined|warning' 
exec $D/vm/essai.sh ../build/test-cpu "$@"
