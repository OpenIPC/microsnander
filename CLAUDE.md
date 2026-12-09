# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

MicroSNANDer is a CLI programmer for SPI NOR and SPI NAND flash on CH341A, CH347 and EZP (EZP2019-class)
USB programmers. It started as a cut-down fork of SNANDer and is now largely rewritten. It is written in C
(gnu99), has a web mode (`-W`, a built-in HTTP server with a page), and ships an Android app that
reuses the same C code through JNI.

## Commands

```sh
make -C src                      # native build → src/microsnander (no libusb: talks to /dev/bus/usb itself)
make -C src LIBUSB=1             # same, against libusb-1.0 (needs libusb-1.0-0-dev)
make -C src clean
tests/run.sh                     # the whole test suite, no hardware; CC=<compiler> to choose the compiler
ci/build-musl.sh <x86_64|arm|mipsel|mips> dist   # static musl release binary (downloads + SHA256-checks the toolchain; qemu-user for non-x86)
cd android && gradle assembleDebug lintDebug      # Android APK (Java 17, NDK r27c = 27.2.12479018, Gradle 8.11.1)
tests/android/remote-e2e.sh [API]                 # Android remote-access end-to-end test (Docker + emulator)
```

CI treats **any compiler warning as a failure** (native, `LIBUSB=1`, and musl builds), and the tests compile with
`-Wall -Werror`. Keep builds warning-free.

There is no per-test selector. `tests/run.sh` builds each simulator into a temp dir and runs it. To iterate on one
area, run the same compile line from `tests/run.sh` for that simulator by hand, for example
`cc -std=gnu99 -Wall -Werror -O1 -Isrc -o /tmp/norsim tests/norsim.c src/timer.c && /tmp/norsim`.
Every test prints lines that start with `ok` or `FAIL`.

## Versioning and changelog (enforced by CI)

- The single source of the version is `#define _VER "X.Y.Z"` in `src/main.c`. `android/app/build.gradle.kts`
  parses it into the app's versionName and versionCode (`MAJOR*10000+MINOR*100+PATCH`). The web page gets it as `@VER@`.
- A PR that touches `src/`, `ci/` or `.github/workflows/build.yml` (Markdown files excepted) must bump `_VER` and add a
  `## X.Y.Z — YYYY-MM-DD` section at the top of `CHANGELOG.md` (`.github/check-version.sh`, run by `version.yml`).
  A PR whose release files do not change can use the `no-release` label instead.
- Changes only to tests, docs, or `.github/` outside build.yml need no bump. The Android app shares the version, so
  Android-only changes under `android/` follow the same convention in practice (see recent commits).
- Each push to `main` rebuilds and republishes the single rolling `latest` release. Asset names carry no version.

## Architecture

**Layers, bottom up (`src/`):**

- **USB transport**: `usb.h` abstracts device opening: by VID/PID on Linux, or by a file descriptor the Android USB
  manager hands over. The default backend is `usbfs.c` (raw Linux usbfs ioctls with a libusb-like API surface).
  `MS_LIBUSB` (`make LIBUSB=1`) swaps in real libusb. The Makefile records the backend in `src/usb-backend` so switching rebuilds.
- **Programmers**: `programmer.h` defines `struct programmer` (send/cs for raw SPI, optional I2C master, clock control).
  `ch341a_spi.c` and `ch347_spi.c` are raw-SPI bridges. `ezp.c` is different: the EZP runs SPI in its own firmware, so it
  supplies `flash_init` and sets up the flash ops itself instead of `send`/`cs`. `programmer.c` chooses one (`-P`, or auto).
- **SPI layer**: `spi_controller.c` builds command transfers on top of `programmer->send`. Short writes while CS is low
  are coalesced into one USB transfer.
- **Flash drivers**: `spi_nor_flash.c` (JEDEC ID table, SFDP, status registers and protection, multi-die chips) and
  `spi_nand_flash.c` (ID table, ECC, OOB, bad-block skip `-k`). Both register through `flashcmd_api.c` into a
  `struct flash_cmd` of function pointers (read/write/erase/unprotect…) that the front ends call.
- **Extras**: `voltage.c` (1.8 V vs. the CH341A's 5 V lines, from the chip name), `sigmastar.c` (SigmaStar ISP over the
  programmer's I2C, `-m sigmastar`), `selftest.c` (`-t`), `timer.c`.

**Front ends:**

- `main.c` is the CLI (getopt, option conflict checks, chunked reads and writes in whole blocks, verify, dump file safety
  such as write-then-rename and symlinks kept). Exit codes matter and are tested.
- `ops.c`/`ops.h` hold the operation API (`ms_detect`, `ms_read`, `ms_erase`, `ms_write_file`, `ms_registers`,
  `ms_unprotect`, `ms_write_register`, `ms_selftest`) shared by the web mode and the Android app.
- `web.c` is the HTTP server for `-W` (optional password `-K`, dump dir `-o`). It serves `web_page.html`, which make
  turns into the generated `web_page.h`, plus the embedded brass fonts from `src/fonts/*.woff2`, turned into
  `web_fonts.h` by `web_fonts.sh`. Both headers are generated and gitignored. Edit `web_page.html`, not the header.
- **Android** (`android/`): `app/src/main/cpp/CMakeLists.txt` compiles the same `src/*.c` (not `main.c`) into
  `libmicrosnander.so` with `microsnander-jni.c`. It regenerates `web_page.h`/`web_fonts.h` itself, and they must stay
  equivalent to what `src/Makefile` produces. The app runs the web mode for remote access. That access goes through a camex
  tunnel: the `bundles/camex` git submodule supplies the `:camex-tunnel` Gradle module, so run `git submodule update --init` before an Android build.

**Tests (`tests/`)** use test doubles, never hardware:
- `stub.c` replaces the programmer and the flash under `main.c`, with a 64 KiB chip in `chip.img`. It is driven by
  environment variables: `MS_CHIP=nor|nand|none`, `MS_FAIL=<op>`, `MS_BIG`, `MS_CORRUPT`, `MS_PROTECT`, `MS_LARGEST`…
  The CLI assertions in `run.sh` use the `t <exit> <desc> [VAR=val] cmd` helper.
- `*sim.c` files `#include` the driver `.c` under test and fake its dependencies (a fake libusb for ch341a, ch347 and ezp,
  a simulated chip for nandsim and norsim, and so on). For example, `norsim` checks every NOR table entry by JEDEC ID.
- `fonts.sha256` pins the brass fonts in `src/fonts/` and `android/app/src/main/assets/fonts/`. They must match the
  upstream brand files byte for byte, so do not re-encode or subset them.

## Conventions

- Comments, docs and CHANGELOG entries use plain, concrete English and describe behaviour ("a range goes in parts of whole
  blocks"). Match that style. `README.md` has `.ru.md` and `.zh-CN.md` translations, so update all three when user-facing
  usage changes.
- `make` flags: user `CFLAGS` (default `-Os`) are kept apart from the required `ALL_CFLAGS`, so put flags the build needs in `ALL_CFLAGS`.
