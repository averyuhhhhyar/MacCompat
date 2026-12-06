# Bootstrap host · 2026-12-05

Ubuntu 26.04.1 LTS (Resolute), kernel `7.0.0-44-generic`, glibc 2.43, x86_64. AMD Ryzen 5
9600X (family 26, model 68), 6 cores / 12 logical CPUs. Before vendoring: 32 GiB available on
the project filesystem; 29 GiB RAM, 20 GiB available, 8 GiB swap. The preset build parallelism
is four jobs. Inventory commands: `uname -a`, `cat /etc/os-release`, `lscpu`, `id`,
`df -h . /tmp`, `free -h`, `nproc`, `sudo -n -l`.

The bootstrap user was unprivileged; sudo requires interactive authentication. During
initial setup, no system packages, kernel settings, shell profiles or user-wide Git settings
were changed. Later, at the user's request, global Git identity was set to `ave` and
`68245869+averyuhhhhyar@users.noreply.github.com`. There was no repository. `AGENTS.md` and a
local disk image predated setup; `*.dmg` is ignored. Initial
and final SHA-256 of `AGENTS.md`: `84640bb8c9241763e63a9e4e2686052a03d4990eed829719969f2015289782d5`.
An extra blank line was appended by the harness during the session, then restored after
the user authorized completing the local commit.

| Tool(s) run | Version or result |
| --- | --- |
| `gcc --version`, `g++ --version` on `PATH` | 17.0.0 20261204 experimental, from `~/.local/gcc-trunk-bin` |
| `/usr/bin/gcc --version`, `/usr/bin/g++ --version` | Ubuntu 15.2.0-16ubuntu1; **used for every preset** |
| `cmake --version`, `ninja --version` at bootstrap | 4.2.3 / 1.13.2 |
| `git --version`, `python3 --version` | 2.53.0 / 3.14.4 |
| `ccache --version`, `mold --version` | 4.12.3 / 2.40.4; compile and link verified |
| `gdb --version`, `strace --version` | 17.1 / 6.19 |
| `pkg-config --version`, `ld/objdump/readelf --version` | 2.5.1 / GNU binutils 2.46 |
| `file --version`, `xxd --version`, `hexdump --version` | 5.46 / 2025-11-26 / util-linux 2.41.3 |
| `clangd --version` | Ubuntu 21.1.8; `/usr/bin/clangd` |
| `scripts/llvm-tool clang-format --version`, `scripts/llvm-tool clang-tidy --version` | Ubuntu LLVM 21.1.8; extracted locally from authenticated Ubuntu APT packages |
| `perf --version` | 7.0.14; `linux-tools-7.0.0-44-generic` 7.0.0-44.44 matches running kernel |
| `valgrind`, `rr` | Neither on `PATH`; Valgrind available from Ubuntu |

The default build also compiles the [vendored GNUstep libraries](../../third_party/README.md)
with `/usr/bin/clang-21` (Ubuntu 21.1.8) and GNU Make 4.4.1, against the installed
`libffi-dev` 3.5.2, `libicu-dev` 78.2, `libxml2-dev` 2.15.2, `libgmp-dev` 6.3.0 and
`zlib1g-dev` 1.3.1. `/usr/bin/gcc` has no Objective-C front end here (`cc1obj` is absent).
Pass `-DLOGIC_GNUSTEP=OFF` to build without them.

`NSURLSession` additionally needs libcurl development files (7.61 or
newer). Install `libcurl4-openssl-dev`, or unpack it into the
`LOGIC_GNUSTEP_DEV_PREFIX` described below and point its `libcurl.so`
link at the installed, matching `libcurl.so.4`. The verified Ubuntu
package is `8.18.0-1ubuntu2.8`. Configuration and builds do not fetch
it. `-DLOGIC_GNUSTEP_URLSESSION=OFF` keeps the previous Foundation build
without these classes.

The GNUstep AppKit libraries additionally need `libtiff-dev`, `libxt-dev`, `libxmu-dev` and
their dependencies `libsm-dev`, `libice-dev` and `libxmu-headers`, which are not installed and
could not be installed without root. As with the LLVM tools, the six Ubuntu packages were
fetched with `apt-get download` into `.local-tools/debs` (hashes in `SHA256SUMS` there) and
unpacked with `dpkg-deb -x` into `.local-tools/sysroot`; their dangling `lib*.so` links were
pointed at the runtime libraries already in `/usr/lib/x86_64-linux-gnu`. The build picks that
directory up by itself. `sudo apt install libtiff-dev libxt-dev libxmu-dev` is the ordinary
equivalent. `-DLOGIC_GNUSTEP_GUI=OFF` builds without AppKit.
For the standalone X11 input backends, use `-DLOGIC_GNUSTEP=OFF -DLOGIC_BUILD_X11=ON`
with X11 development files and optionally the XScreenSaver development files.

`DISPLAY` is `:1` in this session, the user's desktop. Tests that start AppKit were run under
`xvfb-run`; without it they would connect to that desktop.

The first-party build requires CMake 4.0 and sets policies through 4.4.2,
the project standard. The root policy range also applies to module
subdirectories. The installed CMake 4.2.3 supports all five checked-in
presets. Kitware's official
CMake 4.4.2 Linux x86_64 release was separately unpacked under `/tmp` and passed a
clean dev configure/build/test; its archive matched SHA-256
`3ada9a3f5d8a85413579bdd0ea6aa8e8da86efdd6d15c91a1afa517f2021956c`. It was not
installed system-wide; `/usr/bin/cmake` remains unchanged.

`perf stat -e cycles:u -- true` was denied (`perf_event_paranoid=4`). This user lacks the
hardware-counter access needed for `rr` recording. AMD vendor/family alone does not establish
working PMU support; no `rr` install, recording or kernel reconfiguration was attempted.

## Display stack

Wayland desktop with XWayland (`WAYLAND_DISPLAY=wayland-0`, `DISPLAY=:1`). SDL's
`cmake/sdlchecks.cmake` uses `pkg-config` plus `wayland-scanner`: wayland-client and cursor
1.24.0, wayland-egl 18.1.0, EGL 1.5, xkbcommon 1.13.1 were present. Ubuntu packages
`libwayland-dev`, `libwayland-bin`, `libegl-dev`, `libxkbcommon-dev` supplied the necessary
development tools/headers; no GUI packages had to be installed. SDL ships protocol XML.

SDL's optional Wayland shared library built with these dependencies. It warned about absent
`libdecor-0-dev` (client-side decorations on GNOME/Weston), which is not needed to compile
the library. An initial X11 configuration stopped at missing XScreenSaver development files;
XTest development files were also absent. The project defaults to Wayland for this milestone.
X11 is an opt-in `-DSDL_X11=ON`; on this host the two optional extensions can be disabled with
`-DSDL_X11_XSCRNSAVER=OFF -DSDL_X11_XTEST=OFF`. No X11 runtime or window behavior is claimed.
