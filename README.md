![MIGHT OS logo](https://i.imgur.com/PgDOez3.jpeg)

# 🚀 MIGHT OS

<div align="center">

[![License](https://img.shields.io/badge/license-Custom%20Proprietary-red.svg)](LICENSE)
[![GitHub Stars](https://img.shields.io/github/stars/SSD-unix/MIGHT_OS?style=flat-square)](https://github.com/SSD-unix/MIGHT_OS/stargazers)
[![GitHub Issues](https://img.shields.io/github/issues/SSD-unix/MIGHT_OS?style=flat-square)](https://github.com/SSD-unix/MIGHT_OS/issues)

**An experimental educational operating system built from scratch**

[![DOWNLOAD ISO](https://img.shields.io/badge/DOWNLOAD-ISO-blue?style=for-the-badge)](https://github.com/SSD-unix/MIGHT_OS/raw/refs/heads/master/src/build/might.iso)

[Source](https://github.com/SSD-unix/MIGHT_OS) · [Report a bug](https://github.com/SSD-unix/MIGHT_OS/issues) · [Request a feature](https://github.com/SSD-unix/MIGHT_OS/issues)

</div>

---

## About

MIGHT OS 1.1 is an experimental 64-bit x86 operating-system project for exploring kernel development, boot processes, and low-level programming. The kernel provides a graphical desktop through a Ring 3 Window Manager and includes a shell, file utilities, and launchable ELF applications.

The project is primarily written in C and x86-64 assembly. Its build creates a Limine-bootable ISO and a MIGHT FS data disk image, and provides a QEMU run target with e1000 networking.

## Features and project areas

- Custom x86-64 kernel, boot code, and Ring 3 user-process support
- Limine-based bootable ISO with BIOS and UEFI boot files
- Ring 3 graphical desktop with keyboard/mouse input, app launchers, window controls, and a taskbar
- Graphical terminal, file manager, and system information/About applications
- Built-in wallpapers with runtime wallpaper selection
- MIGHT FS data disk with user programs stored under `/SYS`
- Ring 3 `/SYS/INIT` supervisor that starts and restarts `/SYS/NETD` and the Window Manager
- User-space tools: shell, file listing, text viewing, calculator, fetch, wget, and file operations
- ELF64 application loader through the `RUN` command
- Kernel e1000 DMA driver with restricted packet-frame syscalls
- Supervised Ring 3 `/SYS/NETD` service running lwIP IPv4, DHCP, DNS, TCP, and UDP
- Ring 3 IPv4 socket API with non-blocking TCP/UDP operations and hostname resolution, brokered to `/SYS/NETD`
- Native Ring 3 browser with asynchronous HTTP/HTTPS (TLS) navigation, file downloads, basic HTML rendering, and bounded PNG/JPEG/BMP/static-GIF image loading
- Build-time image packer for the MIGHT FS data disk
- Desktop wallpapers for New York, Yerevan, Shanghai, and Moscow
- Supervised process management for `INIT`, `NETD`, and the Window Manager
- ELF64 shell utilities, file management, task management, and direct application launch with `RUN`

This is experimental software; features and interfaces may change.

## Repository layout

| Path | Contents |
| --- | --- |
| `src/boot` | Boot and startup assembly |
| `src/kernel` | Kernel, task management, ELF loading, and filesystem |
| `src/drivers` | Device drivers |
| `src/net` | Networking code |
| `src/user/wm` | Ring 3 Window Manager and graphical terminal |
| `src/user/bin` | Ring 3 shell and user-space utilities |
| `src/user/lib` | User-space syscall interface |
| `src/assets` | Wallpaper generation assets and scripts |
| `src/browser` | Browser component and build script |
| `src/lib` | Third-party and shared libraries |
| `src/build` | Makefile and generated build outputs |
| `src/pack.py` | Packs programs into a MIGHT FS data image |

## Build and run on Arch Linux

The instructions below use Arch Linux packages and the toolchain defined by `src/build/Makefile`; a separate cross-compiler setup is not required by this build.

### 1. Install dependencies

Update the package database and install the compiler, assembler, build tools, Limine files, ISO utility, and QEMU x86 emulator:

```bash
sudo pacman -Syu
sudo pacman -S --needed base-devel git nasm python xorriso limine qemu-system-x86
```

The Makefile expects Limine's BIOS/UEFI files under `/usr/share/limine/`. If the build reports that one of those files is missing, verify that the installed Limine package provides the expected files.

### 2. Clone the repository

```bash
git clone https://github.com/SSD-unix/MIGHT_OS.git
cd MIGHT_OS
```

### 3. Build the ISO and data disk

Run `make` from the build directory:

```bash
cd src/build
make
```

The build outputs `might.iso`, `data.img`, and QEMU test disk images in `src/build/`. The Makefile assembles the boot and application code, compiles and links the kernel, generates the wallpaper assets, and packages the ISO and MIGHT FS data image.

### 4. Run in QEMU

From `src/build`, launch the project with:

```bash
make run
```

The run target starts `qemu-system-x86_64` with the generated ISO and `data.img`; filesystem changes are written to that image and remain available on later runs. `make clean` preserves `data.img` while removing other build outputs. Remove or back up `data.img` yourself only when you intend to reset the filesystem.

## Using the desktop

After kernel startup, `/SYS/INIT` runs as the first Ring 3 process and supervises `/SYS/WM`, restarting the desktop if it exits. Use the mouse or keyboard to interact with the desktop, launch applications, browse files, and open the graphical Terminal.

The desktop includes a File Manager for browsing MIGHT FS, terminal and calculator cards, an About/System view, and configurable wallpapers. ELF64 applications can be opened from the file manager or launched from the shell.

The core shell supports these commands:

```text
help
info
time
pwd
cd <path>
ls [path]
cat <path>
rm <path>
mkdir <path>
touch <path>
cp <source> <destination>
mv <source> <destination>
clear
calc / calculator
fetch
wget [-O output] [-P directory] <url> [output-path-or-directory]
wm
about
files
setwallpaper <name|path>
RUN <binary_name> [arguments...]
exit
```

Available shell binaries include `SH`, `LS`, `CAT`, `RM`, `MKDIR`, `TOUCH`, `CP`, `MV`, `CLEAR`, `CALC`, `CAR`, `FETCH`, `WGET`, `BROWSER`, `WM`, `INIT`, `ABOUT`, `FM`, and `TASKMGR`. Task Manager shows active processes and lets you end user processes; the kernel, init supervisor, and Window Manager are protected.

`RUN` and the shell resolve ELF64 executables by name or path. The loader searches the current directory, `/`, and `/SYS`, and can pass command-line arguments to the executable. The wallpaper names `newyork`, `yerevan`, `shanghai`, and `moscow` are available through `setwallpaper`.

## User-space networking

User programs can include `src/user/lib/socket.h` for an IPv4 socket interface. It provides `socket`, `bind`, `listen`, `accept`, `connect`, `send`, `recv`, `sendto`, `recvfrom`, and `close`, along with `getaddrinfo`, `gethostbyname`, and IPv4 byte-order helpers. Readiness-sensitive calls return `MIGHT_SOCKET_WOULD_BLOCK` while an operation is pending, so clients can poll and yield without freezing the OS; socket flags must be zero. DNS settings are learned through DHCP.

The kernel keeps only e1000 hardware and DMA ownership. It exposes validated frame I/O to the supervised network service and brokers application socket calls over a per-process request queue. Freshly packed images include `/SYS/NETD`; existing persistent data disks are left unchanged and must be deliberately rebuilt or updated to install it.

Example:

```c
#include "../lib/socket.h"

struct addrinfo hints = {0};
struct addrinfo *server = 0;
hints.ai_family = AF_INET;
hints.ai_socktype = SOCK_STREAM;

if (getaddrinfo("example.com", "80", &hints, &server) == 0) {
    int fd = socket(server->ai_family, server->ai_socktype, server->ai_protocol);
    if (fd >= 0 && connect(fd, server->ai_addr, server->ai_addrlen) == 0) {
        send(fd, "GET / HTTP/1.0\r\n\r\n", 18, 0);
        close(fd);
    }
}
```

The current driver supports Intel e1000 devices and IPv4 only. QEMU's user-mode network adapter provides DHCP and DNS in the default `make run` configuration.

## Native browser

Build the `/SYS/BROWSER` launch binary and its Window Manager integration with `./src/browser/build.sh`. Freshly packed filesystem images include both components and `/SYS/WGET` automatically. Existing persistent `data.img` files are not repacked, to preserve their contents; rebuild or update the image deliberately when installing the new binaries.

Open the Browser desktop icon or taskbar icon to launch it without a terminal, or run `RUN BROWSER [http://host/path]` from the shell. The browser is rendered by the Window Manager in a decorated, movable, resizable, clipped window; its mouse and keyboard controls are active only while that window is focused. It supports IPv4 HTTP and HTTPS/TLS (via BearSSL), DNS resolution, links, back/reload, address-bar editing, and keyboard scrolling. Links with a `download` attribute and attachment/binary responses stream to `/DOWNLOADS`. It renders readable text from common HTML structure and plain-text responses, plus bounded PNG, JPEG, BMP, and first-frame GIF images from HTTP/HTTPS URLs. Images are limited to 768 pixels per dimension, a 512 KiB response, and a 3 MiB decoded-image cache; failed or unsupported images display their `alt` text. JavaScript, CSS layout, and IPv6 are not supported.

Run `wget host` or `wget http://host/path` from the shell to download an HTTP file. A URL without a filename falls back to `index.html`; otherwise it saves the URL basename in the current directory. Use `-O file` to choose an output file or `-P directory` to choose a destination directory. The utility follows redirects and handles chunked responses.

> **Safety:** Run MIGHT OS in an emulator while experimenting. It is experimental software; do not boot it on a machine containing important data or use it as your primary operating system.

## Contributing

Contributions and bug reports are welcome. Open an issue to discuss a change, then submit a pull request with a focused description and testing notes.

## License

This project is distributed under the custom proprietary license in [LICENSE](LICENSE). Review its terms before using or redistributing the code.

## Support

- [Report bugs or request features](https://github.com/SSD-unix/MIGHT_OS/issues)

---

<div align="center">

[Back to top](#-might-os)

</div>
