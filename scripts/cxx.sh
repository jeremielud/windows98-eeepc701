#!/bin/sh
# cxx.sh OUTPUT SOURCES… [options]: compile and link C++ for NetBSD/i386 on Linux (clang 19, the sets of NetBSD in sysroot/)
D=$(cd "$(dirname "$0")/.." && pwd); R=${SYSROOT:-$D/sysroot}; G=$R/usr/include/g++; O=$1; shift
exec clang++-19 --target=i486-unknown-netbsdelf --sysroot=$R -B$R/usr/lib -L$R/usr/lib -fuse-ld=lld-19 -nostdinc++ -isystem $G -isystem $G/i486--netbsdelf -isystem $G/backward \
 -stdlib=libstdc++ -march=pentium-m -std=c++17 -O1 -g -fwrapv -fno-strict-aliasing -Wno-unused-command-line-argument -DNEO98_NO_UNICORN -Wl,--image-base=0x70000000 "$@" ${CXXEXTRA:-} -li386 -lpthread -lexecinfo -lgcc_eh -lc -lgcc -o $O
