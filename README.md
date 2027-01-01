# Windows 98 on the Eee PC 701

Windows 98 programs on the whole screen of an **ASUS Eee PC 701** (2007: 32-bit Celeron M, 512 MB of memory, 800×480
screen), under plain **NetBSD/i386**: no virtual machine, no emulated processor, no X, no desktop. Log in on the console, type
`win98`.

This is a port of [Neo98](https://github.com/horvath456/neo98), which runs Windows 98 programs on Apple Silicon Macs and
64-bit Linux. The Eee PC 701 can run neither of these: its processor is 32-bit only. The port adds a 32-bit engine for
NetBSD/i386, and a front end that works directly on the NetBSD console. It needs nothing but the NetBSD base system.

![Windows 98 Notepad](docs/notepad.png)

![The Windows 98 File Manager](docs/file-manager.png)

*Captured in the NetBSD virtual machine used for development, at the size of the 701's screen.*

## Status

**Work in progress. It runs on a real Eee PC 701**, started from a USB stick: Program Manager fills the 800×480 screen, in the
right colours. The speed has not been measured there yet. Everything in the table was checked in a NetBSD 11.1/i386 virtual
machine with 512 MB and one processor.

| | |
| --- | --- |
| Notepad, File Manager, Program Manager, Sound Recorder | Start on the console; Notepad was used most |
| 32-bit and 16-bit Windows programs | Both run |
| Keyboard | Follows the layout of NetBSD (`wsconsctl encoding`), with accents and dead keys; checked with a French one |
| Mouse | PS/2 mouse and USB tablet work. Touchpad scrolling and palm rejection are written but not tried |
| Picture | Same pixels as Neo98 on Linux for Calculator, Notepad, CD Player, Program Manager, WinVer, WinHelp and RegEdit (command line version) |
| Sound | A WAV file plays without gaps |
| Memory | About 52 MB for Notepad |
| Paint, WordPad | Stop with an OLE error, on Linux too: the test installation is incomplete |
| Explorer | Crashes with that same installation, on Linux too |
| Microphone, saved states | Not available |
| Network, DOS programs, 3D | Not tried |

There is no sandbox: a Windows program runs inside an ordinary NetBSD process with your rights. Only run programs you trust.

## What you need

- Your own Windows 98 Second Edition CD and its product key. **This repository contains no Microsoft file and no key.**
- NetBSD 11.1/i386, with a kernel that has `options USER_LDT`. `GENERIC` has it. For 16-bit programs with several code
  segments, the kernel also needs the patch in `noyau/segments-utilisateur.patch`.
- A console with a frame buffer of 16 or 32 bits per pixel. The Intel driver gives one on the 701. Without a graphics
  driver, put `vesa 800x600x32` before `boot` in `/boot.cfg`.

## Building

The build runs on a Linux PC and cross-compiles with clang 19, lld 19 and llvm-strip 19.

```sh
./prepare.sh          # fetches Neo98 at the right commit and applies the port, in neo98/
```

Create `sysroot/` with the NetBSD 11.1/i386 `base` and `comp` sets unpacked in it. Then:

```sh
essais/objets.sh $(cat build/toutes.txt)   # compile Neo98
essais/lier-console.sh                     # build/neo98-console and build/win98
console/package.sh                         # build/win98-netbsd-i386.tgz
```

`essais/lier.sh` also builds `neo98-cli`, the command line version of Neo98, which the tests use.

## Installing and using it

On NetBSD, as root, unpack the package and run `sh win98/install.sh`. It installs two programs in `/usr/local` and sets
`machdep.user_ldt=1`, now and in `/etc/sysctl.conf`, so that users other than root may have the segments Windows needs.
`sh win98/install.sh remove` removes the programs.

There is no Windows installer on NetBSD: install Windows 98 with Neo98 on Linux or a Mac, and copy its `C` folder to
`~/win98/C` (or name another folder in `WIN98_C`). Then log in on the console:

```sh
win98                               # Program Manager
win98 notepad                       # C:\WINDOWS\NOTEPAD.EXE
win98 'C:\GAMES\GAME.EXE'           # any program
```

- Closing the last program brings you back to the text console.
- **Ctrl+Alt+Backspace** asks every program to close. Pressed again two to ten seconds later, it ends Windows.
- `NEO98_POINTER_SPEED`, from 1 to 5, sets the speed of the pointer. The default is 3.
- The Intel driver shows the console of the 701 much too light. `win98` corrects this there by itself. `win98 -g 1.3` makes the
  picture lighter than the usual 1.5, `win98 -g 1.8` darker.
- Messages go to `~/win98.log`.

`win98` is setuid root because only root may open the console's keyboard and mouse. It opens them, gives up root for good,
and only then starts Windows. It refuses to run from a network login, and it brings the text console back even if Windows crashes.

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
| `port/tools/neo98_console.cpp`, `netbsd_console.h`, `netbsd_audio.h` | The front end: frame buffer, keyboard, mouse, sound |
| `console/` | The `win98` launcher, the installer and the package script |
| `noyau/` | The NetBSD kernel patch |
| `essais/`, `vm/` | Build and test scripts, for a NetBSD virtual machine in QEMU. In French, and written for one setup: expect to adapt them |

## Next steps

1. Speed measurements on the real Eee PC 701.
2. A complete Windows installation, then Paint, WordPad and Explorer again.

## License and credits

Neo98 is the work of [horvath456 and its contributors](https://github.com/horvath456/neo98). Like Neo98, this port is under the
GNU GPL, version 2 or later ([COPYING](COPYING)). Parts of the console code come from
[Platine](https://github.com/jeremielud/platine), by the same author; Platine is not needed. This is an independent project, not affiliated with Neo98, Microsoft or ASUS. Windows is
a trademark of Microsoft.

The port was written with the help of Claude (Anthropic).
