#!/bin/sh
# build.sh: build/WIFI.EXE, EEEPC.EXE, CAMERA.EXE and EEEMENU.EXE, with clang, lld-link, llvm-dlltool and llvm-rc 19 (no Windows SDK)
set -eu
D=$(cd "$(dirname "$0")" && pwd); O=$D/../build/utilities; mkdir -p "$O"; cd "$O"
python3 "$D/texts.py" "$D/texts.txt" texts.h
# the import libraries, from what common.h declares; the number is the size of the arguments
python3 - "$D/common.h" "$D/eeemenu.c" <<'P'
import re, sys
s = ''.join(open(f).read() for f in sys.argv[1:]); dll = {'KERNEL32': [], 'USER32': [], 'GDI32': [], 'COMCTL32': []}
kernel = 'GetModuleHandleA ExitProcess CreateFileA ReadFile WriteFile CloseHandle SetFilePointer WinExec GetFileAttributesA LoadLibraryA FindResourceExA GetProcAddress GetTickCount GetUserDefaultLangID GetCommandLineA GlobalAddAtomA GlobalAlloc GlobalLock GlobalUnlock'.split()
gdi = 'GetStockObject CreateCompatibleDC CreateCompatibleBitmap SelectObject DeleteObject DeleteDC CreateSolidBrush GetDeviceCaps SetDIBitsToDevice'.split()
for name, args in re.findall(r'API\([^)]*\)\s*(\w+)\(([^)]*)\)', s):
    n = 0 if args.strip() == 'void' else 4 * len(args.split(','))
    where = 'KERNEL32' if name in kernel else 'GDI32' if name in gdi else 'COMCTL32' if name == 'InitCommonControls' or name.startswith('ImageList') else 'USER32'
    dll[where].append(f'{name}@{n}')
for d, names in dll.items(): open(d + '.def', 'w').write(f'LIBRARY {d}.dll\nEXPORTS\n' + '\n'.join(names) + '\n')
P
for d in KERNEL32 USER32 GDI32 COMCTL32; do llvm-dlltool-19 -m i386 -k -d $d.def -l $d.lib; done
for n in wifi eeepc camera eeemenu; do
	N=$(echo $n | tr a-z A-Z)
	python3 "$D/icon.py" ${n%menu}$([ $n = eeemenu ] && echo pc) $n.ico; echo "1 ICON \"$n.ico\"" > $n.rc; llvm-rc-19 /FO $n.res $n.rc
	clang-19 --target=i686-pc-windows-msvc -Os -ffreestanding -fno-stack-protector -mno-sse -march=i586 -Wall -Wextra -I. -I"$D" -c "$D/$n.c" -o $n.obj
	# sections at pages, an address of its own: Windows 98 wants both
	lld-link-19 /out:$N.EXE /machine:x86 /subsystem:windows,4.0 /osversion:4.0 /entry:start /nodefaultlib /safeseh:no /nxcompat:no /dynamicbase:no /fixed $n.obj $n.res KERNEL32.lib USER32.lib GDI32.lib COMCTL32.lib
	cp $N.EXE "$D/../build/$N.EXE"
done
