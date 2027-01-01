# Windows 98 on the Eee PC 701

Windows 98 programs in a window on an **ASUS Eee PC 701** (2007: 32-bit Celeron M, 512 MB of memory, 800×480 screen), under
**NetBSD/i386**, without a virtual machine and without emulating a processor.

This is a port of [Neo98](https://github.com/horvath456/neo98), which runs Windows 98 programs on Apple Silicon Macs and
64-bit Linux. The Eee PC 701 has neither: its processor is 32-bit only. The port adds a 32-bit engine for NetBSD/i386 and a
front end for [Platine](https://github.com/jeremielud/platine), the desktop that runs on the 701.

![Windows 98 Notepad in a Platine window](docs/notepad.png)

![The Windows 98 File Manager in a Platine window](docs/file-manager.png)

*Captured in the NetBSD virtual machine used for development, at the size of the 701's screen.*

## Status

**Work in progress. It has not run on a real Eee PC 701 yet.** Everything below was checked in a NetBSD 11.1/i386 virtual
machine, also with 512 MB, one processor and no NX bit, like the 701. The speed on the 701 is unknown.

| | |
| --- | --- |
| Calculator, Notepad, WinVer, File Manager | Work in a Platine window, with keyboard, mouse and wheel |
| 32-bit and 16-bit Windows programs | Both run |
| Picture | Same pixels as Neo98 on Linux for Calculator, Notepad, CD Player, Program Manager, WinVer, WinHelp and RegEdit |
| Sound | A WAV file plays without gaps |
| Memory | About 52 MB for Notepad |
| Paint, WordPad | Stop with an OLE error, on Linux too: the test installation is incomplete |
| Explorer | Crashes with that same installation, on Linux too |
| Saved states, network, DOS programs, 3D | Not tried |

There is no sandbox: a Windows program runs inside an ordinary NetBSD process with your rights. Only run programs you trust.

## What you need

- Your own Windows 98 Second Edition CD and its product key. **This repository contains no Microsoft file and no key.**
- NetBSD 11.1/i386 with Platine.
- A kernel with `options USER_LDT`. `GENERIC` has it; Platine's reduced 701 kernel (`PLATINE`) does **not**, so Neo98 cannot
  start there until that kernel is rebuilt.
- For 16-bit programs with several code segments, also the kernel patch in `noyau/segments-utilisateur.patch`.

## Building

The build runs on a Linux PC and cross-compiles with clang 19, lld 19 and llvm-strip 19.

```sh
./prepare.sh          # fetches Neo98 at the right commit and applies the port, in neo98/
```

Create `sysroot/` with the NetBSD 11.1/i386 `base` and `comp` sets unpacked in it, and the SDL source, for its headers, in
`sysroot/SDL2-2.32.10`. Then:

```sh
essais/objets.sh $(cat build/toutes.txt)     # compile
mkdir -p build/o
essais/lier.sh                               # build/neo98-cli, the command line version
SDL_LIB=/path/to/libSDL2-2.0.so.0 essais/lier-platine.sh   # build/neo98-platine
```

`SDL_LIB` is SDL built with Platine's video driver (`outils/construire-sdl2-platine.sh` in Platine).

On NetBSD, the program must be allowed to write code: `paxctl +ma neo98-platine`. Then:

```sh
neo98-platine --exe 'C:\WINDOWS\NOTEPAD.EXE' --drive-c /path/to/C
```

`--drive-c` is the folder of an installed Windows 98. There is no installer on NetBSD: install Windows with Neo98 on Linux
or a Mac and copy its `C` folder.

`lanceur/` holds the "Windows 98" application for Platine, which lists the programs of drive C:. `vm/` and `essais/` hold the
test scripts; `BUILD_IMG=/path/to/netbsd.img vm/vm.sh start` starts the virtual machine they use, with root SSH access by
key. These scripts and their comments are in French and were written for one machine, so expect to adapt them.

## How it works

- Windows code runs directly on the processor, in the same process as Neo98.
- NetBSD keeps the top gigabyte of the address space, exactly where Windows 98 has KERNEL32 and its shared memory. All guest
  segments therefore get a base of `90010000h` through the LDT. This moves the kernel's gigabyte to guest addresses
  `2FBEF000h`–`6FFFFFFFh`, which almost nothing uses. Of 796 Windows files checked on the French CD, one cannot be moved out
  of the way.
- Calls to the Windows API leave the guest through a far call in 32-bit code, and through `INT3` and a signal in 16-bit code.
- Guest memory lives in memory files, mapped once for the guest and once for Neo98.

| Folder | Contents |
| --- | --- |
| `port/` | The port: a patch to existing Neo98 files, and the new files |
| `port/tools/host_netbsd_cpu.cpp` | The 32-bit engine |
| `port/tools/neo98_platine.cpp` | The Platine window: picture, keyboard, mouse, sound |
| `lanceur/` | The Platine launcher and its package script |
| `noyau/` | The NetBSD kernel patch |
| `essais/`, `vm/` | Build, test and measurement scripts |

## Next steps

1. A 701 kernel with `USER_LDT` and the patch.
2. First run on the real machine, and speed measurements.
3. A complete Windows installation, then Paint, WordPad and Explorer again.

## License and credits

Neo98 is the work of [horvath456 and its contributors](https://github.com/horvath456/neo98). Like Neo98, this port is under the
GNU GPL, version 2 or later ([COPYING](COPYING)). This is an independent project, not affiliated with Neo98, Microsoft or ASUS. Windows is
a trademark of Microsoft.

The port was written with the help of Claude (Anthropic).
