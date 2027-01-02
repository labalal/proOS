# proOS

proOS is a BIOS/MBR 32-bit hobby operating system made by me :) 

It boots a freestanding kernel, initializes a VBE framebuffer desktop when available, and retains a shell for commands and recovery.

## Current features

- Window manager and desktop shell with a menu bar, dock, software cursor,
  keyboard/mouse input, and window focus, move, resize, minimize, and close.
- Windowed Terminal backed by the same shell command dispatcher as the
  recovery console. Press Escape to hand keyboard input to the recovery shell.
- Local `.PMD` package bundles with versioned installs and updates. Installed
  apps appear in the dock; Terminal install/update commands run in the
  background so the desktop remains interactive.
- A graphical Editor window launched from the installed Editor dock tile. It
  supports ordinary text editing and files under `/Users/` and `/Temp/`.
- Static ELF32/i386 native apps in a limited Ring 3 runtime, with a small
  syscall SDK for TTY, file, package-manager, and network operations.
- Browser can load local files and remote `http://` pages through the kernel
  TCP/HTTP stack; bare hostnames default to `http://`. HTTPS shows a clear
  message because proOS has no TLS stack yet.
- e1000 network card with automatic DHCP at boot, DNS, ICMP, TCP, and HTTP/1.0
  commands in the shell (`net list`, `net dhcp`, `net dns`, `net http`).
- Shell `bench [cpu|ram|disk|net|threads]` micro-benchmark suite.
- Manifest SHA-256 verification for package bundles, `pkg run <id>` and
  `pkg verify <bundle>` commands, plus the host `pmdtool` utility.

## Repository layout

- `boot/` — MBR and real-mode stage-2 loader.
- `kernel/` — kernel, scheduler, syscalls, VFS/filesystems, package manager,
  drivers, and FAT16 image builder.
- `gui/` — framebuffer compositor, window manager, desktop shell, Terminal,
  and graphical Editor.
- `apps/` — freestanding native-app examples, startup/runtime, and SDK.
- `docs/` — system-call, app/package, shell, GUI, and filesystem references.
- `Makefile` — builds the boot stages, kernel, sample apps, and bootable image.

## Prerequisites

Build in MSYS2, WSL2, or another Unix-like environment on Windows. Required
tools are:

- GNU Make and NASM;
- Clang for the freestanding kernel and host FAT-image helper;
- GNU i386/i686 ELF assembler, linker, and `objcopy` (the Makefile uses native
  i386 binutils on Linux or its configured `i686-elf` tools on Windows).

For the native-app build guide, install `i686-elf-gcc`. QEMU is needed only to
run the emulator; `xorriso` is needed only to create the ISO.

Ensure the required tools are on `PATH` (or configure their paths in the
Makefile for your environment).

## VS Code and clangd

The workspace recommends the LLVM clangd extension and uses clangd for C/C++
completion, diagnostics, background indexing, and formatting. Install
`clangd`, `clang-format`, and LLVM's `intercept-build` tool. C and C++ files
format on save using the repository's `.clang-format`.

Run `make compile-commands` once after opening the project, and again after
changing build flags. It performs a full build to capture the real compiler
commands in the ignored `compile_commands.json`; clangd uses that database for
accurate project-wide background indexing. After regenerating it, run
**clangd: Restart language server** from the VS Code Command Palette to start a
fresh index.

The **proOS: Refresh compilation database**, **proOS: Run unit tests**, and
**proOS: Run QEMU smoke test** tasks are available from **Terminal: Run Task**.
In the integrated terminal, `fd --type f | fzf` finds files interactively and
`rg -n 'memory_heap_base' --glob '*.{c,h,cpp}'` searches C/C++ source. VS Code's
Quick Open (`Ctrl+P`) and workspace search (`Ctrl+Shift+F`) are also available.

For a one-command compile, Doxygen generation, and detached Chromium launch,
load `tools/proos-map.fish` in Fish with `source tools/proos-map.fish`, then run
`proos-map`. Pass a branch name (for example `proos-map main`) to report
conflicts between committed revisions without switching branches; the map is
still built from the current working tree. Uncommitted changes are not part of
that Git conflict check. To use native Wayland instead of the default
XWayland launch, run `set -x PROOS_MAP_OZONE wayland` in Fish before
`proos-map`. The function disables Vulkan for that Wayland launch.

`make generate-fonts` regenerates the BDF and GUI bitmap font. The GUI font
generator requires FreeType development files; `make qemu-test` requires zlib
development files in addition to QEMU.

## Build and run

```sh
make
make run-qemu
```

The build creates `build/proos.img`, `kernel.elf`/`kernel.bin`, `mbr.bin`,
`stage2.bin`, and `fat16.img`. The FAT image includes the sample
`HELLO.PMD`, `EDITOR.PMD`, and `TERMINAL.PMD` bundles. Stage 2 reserves 896
sectors (448 KiB) for the kernel before the FAT image. `build/hello.pmd`,
`build/editor.pmd`, and `build/terminal.pmd` are raw ELF app images; the
uppercase `.PMD` directories in the FAT image are package bundles.

Create an El Torito ISO with `xorriso`:

```sh
make iso
```

The ISO is written to `build/proos.iso`. Remove generated build outputs with:

```sh
make clean
```

## First steps

The desktop starts automatically when framebuffer initialization succeeds.
Open the Terminal from the dock to run shell commands. For example, install
the bundled Editor package so its dock tile is available:

```text
pkg install /Volumes/Disk0/EDITOR.PMD
pkg list
```

The Editor dock tile opens the graphical system Editor. Other installed
package tiles launch their declared native entry images. The boot volume is
mounted at `/Volumes/Disk0`; package sources and destinations must be
available through a mounted VFS volume.

The stock Hello sample can also be run directly from its bundle entry:

```text
run /Volumes/Disk0/HELLO.PMD/BIN/HELLO.ELF
pkg verify /Volumes/Disk0/HELLO.PMD
pkg run hello
bench cpu
```

If the graphical desktop cannot start, the recovery shell remains available.
After GUI startup, Escape hands keyboard input to that shell.

## Boot flow

1. The MBR loads `boot/stage2.asm` at `0x7E00`.
2. Stage 2 reads the kernel into temporary memory, selects a 32-bit VBE mode
   when available, enters protected mode, and copies the kernel to
   `0x00100000`. It loads the FAT image separately and passes framebuffer and
   volume information to the kernel.
3. `kernel/crt0.s` initializes the kernel runtime and calls `kmain`, which
   initializes memory, paging, VFS, devices, and services.
4. The GUI service starts the desktop, compositor, dock, and window manager.
   The kernel shell remains the command/recovery backend.
5. The boot FAT image is mounted at `/Volumes/Disk0`. Bundled packages can be
   installed with `pkg install`; installed package entries are then available
   in the dock.

When the VBE framebuffer is unavailable or unsafe, the system falls back to
its text/recovery path.

## Limitations

- FAT uses 8.3 names and the VFS/file interfaces are limited to small files
  (currently 8191 bytes); generic offset-based streaming is not implemented.
- The volume manager inventories physical partitions, but arbitrary physical
  partitions are not mounted into VFS. Additional FAT mounts must already be
  registered with VFS.
- RAMFS is fixed-capacity and volatile across reboot.
- Package management uses local bundles only. `pkg verify` and launch check
  optional manifest SHA-256 digests. It does not fetch remote repositories,
  verify cryptographic signatures, resolve dependencies, or uninstall apps.
- Native apps have restricted TTY, file (`/Users/` and `/Temp/`), and package
  syscalls. They have no IPC, window, or GUI API; see the system-call
  reference. The 32-bit paging setup has no execute-disable protection, so
  this runtime is not a hardened security boundary.
- The desktop expects a 32-bpp VBE mode. Pointing-device input is currently
  PS/2 relative mouse input; USB HID, absolute tablets, and multitouch are not
  implemented.
- `reboot` relies on controller reset and may fall through to an infinite
  `hlt` if the controller does not reset the machine.

## Documentation

- [Developer wiki](docs/wiki.md) — PMD apps, graphics rendering, FAT image build, MANIFEST.INI
- [Shell commands](docs/shell.md)
- [GUI architecture](docs/gui-architecture.md)
- [GUI input](docs/gui-input.md)
- [Windowed Terminal and rendering](docs/gui-rendering-terminal.md)
- [System-call reference](docs/system-calls.md)
- [Building native applications](docs/native-applications.md)
- [Native package bundles](docs/native-packages.md)
- [Benchmarks](docs/benchmarks.md)
- [pmdtool](docs/pmdtool.md)
- [Security and roadmap](docs/security-and-roadmap.md)
- [Filesystem update notes](docs/update-notes-hybrid.md)
