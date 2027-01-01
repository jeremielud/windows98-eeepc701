# Windows 98 on the Eee PC 701

Windows 98 programs on the whole screen of an **ASUS Eee PC 701** (2007: 32-bit Celeron M, 512 MB of memory, 800×480
screen), under plain **NetBSD/i386**: no virtual machine, no emulated processor, no X, no desktop. Log in on the console, type
`win98`.

This is a port of [Neo98](https://github.com/horvath456/neo98), which runs Windows 98 programs on Apple Silicon Macs and
64-bit Linux. The Eee PC 701 can run neither of these: its processor is 32-bit only. The port adds a 32-bit engine for
NetBSD/i386, and a front end that works directly on the NetBSD console. It needs nothing but the NetBSD base system.

![Windows 98 Notepad](docs/notepad.png)

![The Windows 98 File Manager](docs/file-manager.png)

![The settings of the Eee PC, from their group in Program Manager](docs/settings.png)

*Captured in the NetBSD virtual machine used for development, the first two at the size of the 701's screen.*

## Status

**Work in progress. It is installed on the internal disk of a real Eee PC 701**, from the USB stick, in about 50 minutes, and
starts from there. Much else has only been tried in a NetBSD 11.1/i386 virtual machine with 512 MB and one processor; the last
column says what that means for each part.

It is slow on the 701. At 900 MHz the desktop is ready some 8 seconds after Windows starts, and an Explorer window opens in
about 2 seconds. The very first start takes several minutes.

| | | Tried |
| --- | --- | --- |
| Notepad, File Manager, Program Manager, Sound Recorder | Start on the console; Notepad was used most | VM; Program Manager on a 701 |
| 32-bit and 16-bit Windows programs | Both run | VM |
| Keyboard | Follows the layout of NetBSD (`wsconsctl encoding`), with accents and dead keys | VM, French layout |
| Mouse | PS/2 mouse and USB tablet work. Touchpad scrolling and palm rejection are written | VM; touchpad functions not tried |
| Sound | A WAV file plays without gaps | VM |
| Microphone | Recorded with a film of the camera utility | VM, with a silent source |
| Wi-Fi utility | Lists, connects, says when a password is wrong | VM, against a fake `wpa_supplicant`. The card of a 701 connects to a WPA2 network |
| Camera utility | Preview, photos (BMP), films with sound (AVI) | VM, with a test picture. The camera of a 701 is detected |
| Screen resolution | Changes while Windows runs, scaled to the panel, and is kept | VM |
| Processor speed, temperature, fan | Written for the 701's own chips | 701: runs at 900 MHz, temperature and fan are read |
| Brightness, Fn keys | Written for the 701's own chips | **Not tried yet** |
| USB stick: trial, and installation on the internal disk | The installed disk starts by itself | 701 |
| Installation of Windows 98 with a product key | Windows' own Setup engine, driven by Neo98, goes to its end | 701, French OEM CD |
| Explorer: desktop, Start menu, My Computer; Paint | Start once Windows is completely installed; before that they stop with errors | Explorer on a 701; the rest in a VM |
| Grim Fandango (1998, drawn by the processor) | Films at their 15 pictures a second, 23 to 28 while walking about the first room | 701 at 900 MHz, the first minutes of disc A |
| Network in Windows, DOS programs, 3D cards, saved states | | Not tried |

There is no sandbox: a Windows program runs inside an ordinary NetBSD process with your rights. Only run programs you trust.

## Games

Grim Fandango is the yardstick. A game in 640×480 is shown point for point in the middle of the screen. Three things matter on a 701:

- **The kernel in `kernel/`.** Without it NetBSD fills memory files with zeros in advance, which takes over 100 MB and makes the 701
  swap, and every short pause of a game lasts 10 to 20 ms.
- **900 MHz**, set in EEEPC.EXE.
- **The CD.** Images (`.iso` or `.cue`) in `~/win98/CD` become drives D:, E: and so on, in the order of their names.
  `win98 --cdrom FILE` takes another one.

Windows programs start, `.BAT` files do not: there is no DOS here.

## The utilities

They are ordinary small Windows programs in English, French, German, Spanish and Italian; they follow the language of Windows.
The first start puts them in a group *Eee PC* of Program Manager, or of the Start menu. It also turns off what slows Windows
down most on a 701: sliding menus and windows, the wait before submenus, full windows while dragging. The display properties
bring them back.

- **WIFI.EXE**: wireless networks, with their signal and protection. NetBSD's `wpa_supplicant` makes the connection.
- **EEEPC.EXE**: resolution, brightness, processor speed from 630 to 900 MHz (front side bus from 70 to 100 MHz), temperature and
  fan; buttons for Wi-Fi, camera, volume, microphone and shutdown. A speed can be kept for the next starts; one that
  did not survive its first start is not used again.
- **CAMERA.EXE**: preview, photos and films from the webcam.

The Fn keys for volume and brightness show a bar on the screen. Fn+F2 opens the Wi-Fi utility, Fn+F5 the settings, and Fn+F6 the
list of programs. They need the kernel in `kernel/`.

> Changing the front side bus drives the clock generator of an Eee PC 701 directly. `eee98` refuses to do it on any other computer.

## The USB stick

`installer/make-stick.sh` writes a stick of 4 GB or more from **your own Windows 98 Second Edition CD**. English, German, Spanish,
French and Russian CDs are known to Neo98; only a French one was tried here. Run it as root on NetBSD 11.1/i386, in a virtual
machine for example. The 701 then starts from the stick (Esc at power-on) and asks what to do, in five languages:

1. **Try Windows 98**, without touching the internal disk. This starts by itself after 25 seconds.
2. **Install on the internal disk.** It names the disk, and erases it only after you typed a word.
3. **Install only Windows 98**, on a disk installed before.

The **product key is asked for on the 701**, and Windows itself checks it before the disk is erased. The key must be of the same
edition as the CD: one from a shop does not fit a CD sold with a PC (OEM), nor the other way round. Without a key the system is
installed, and Windows stays incomplete.

**This repository and its releases contain no Microsoft file and no key.**

## Following Neo98

A [workflow](.github/workflows/neo98.yml) looks for a new version of Neo98 every day, moves the port to it, compiles everything and
publishes a release. When the port does not fit any more, it opens an issue. These releases are compiled but not tried on a 701.

On the 701, as root:

```sh
win98-update          # install the latest release
win98-update back     # return to the one before
```

## Without the stick

On a NetBSD 11.1/i386 of your own, unpack a release as root and run `sh win98/install.sh`. It installs programs in `/usr/local` and
sets `machdep.user_ldt=1`, now and in `/etc/sysctl.conf`, so that users other than root may have the segments Windows needs.
`sh win98/install.sh remove` removes them. You also need:

- A kernel with `options USER_LDT`. For games, the installation of Windows, 16-bit programs with several code segments, the Fn keys, the brightness and the edge of the
  touchpad, take the kernel in `kernel/` (`kernel/build.sh` compiles it on Linux).
- A console with a frame buffer of 16 or 32 bits per pixel. The Intel driver gives one on the 701. Without a graphics
  driver, put `vesa 800x600x32` before `boot` in `/boot.cfg`.
- Drive C: of a Windows 98 installed with Neo98, in `~/win98/C` (or the folder named in `WIN98_C`).

```sh
win98                               # the desktop; Program Manager while Windows is not completely installed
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

## Building

On Linux, with clang, lld and llvm 19, Python 3 and Pillow. Unpack the `base` and `comp` sets of NetBSD 11.1/i386 in `sysroot/`. Then:

```sh
./prepare.sh                # Neo98 at the version in port/NEO98, with the port, in neo98/
scripts/objects.sh          # compile it
scripts/link-console.sh     # the front end, its launcher, the helpers and the utilities
scripts/link-cli.sh         # neo98-cli, which runs Windows' Setup
console/package.sh          # build/win98-netbsd-i386.tgz
```

`./prepare.sh v0.2.47` moves the port to another version of Neo98.

## How it works

- Windows code runs directly on the processor, in the same process as Neo98.
- NetBSD keeps the top gigabyte of the address space, exactly where Windows 98 has KERNEL32 and its shared memory. All guest
  segments therefore get a base of `90010000h` through the LDT. This moves the kernel's gigabyte to guest addresses
  `2FBEF000h`–`6FFFFFFFh`, which almost nothing uses. Of 796 Windows files checked on the French CD, one cannot be moved out
  of the way.
- Calls to the Windows API leave the guest through a far call in 32-bit code, and through `INT3` and a signal in 16-bit code.
- Guest memory lives in memory files, mapped once for the guest and once for Neo98. `kernel/memfd-sparse.patch` lets NetBSD give
  them pages only when they are used.

| Folder | Contents |
| --- | --- |
| `port/` | The port: a patch to existing Neo98 files, and the new files |
| `port/tools/host_netbsd_cpu.cpp` | The 32-bit engine |
| `port/tools/neo98_console.cpp`, `netbsd_console.h`, `netbsd_audio.h` | The front end: frame buffer, keyboard, mouse, sound |
| `console/` | The `win98` launcher, `eee98` for the hardware of the 701, `win98-update`, the package |
| `utilities/` | The Windows utilities, and `host98`, which answers them on NetBSD |
| `installer/` | The USB stick: its menu, the installer, and the script that writes it |
| `kernel/` | The NetBSD kernel: configuration and patches |
| `scripts/`, `tests/`, `vm/` | Building, tests, and a NetBSD virtual machine in QEMU |

## Next steps

1. Everything marked as not tried, on the real Eee PC 701, and its speed.
2. More programs on the completely installed Windows, and CDs in other languages.

## License and credits

Neo98 is the work of [horvath456 and its contributors](https://github.com/horvath456/neo98). Like Neo98, this port is under the
GNU GPL, version 2 or later ([COPYING](COPYING)). The way to the clock generator and the fan of the 701 comes from
[eeepc-linux](https://github.com/KiralyCraft/EEEPCOverclock) by Andrew Tipton (GPL-2.0-or-later), and `installer/mbr.bin` from
[Syslinux](https://syslinux.org). Parts of the console code come from
[Platine](https://github.com/jeremielud/platine), by the same author; Platine is not needed. This is an independent project, not affiliated with Neo98, Microsoft or ASUS. Windows is
a trademark of Microsoft.

The port was written with the help of Claude (Anthropic).
