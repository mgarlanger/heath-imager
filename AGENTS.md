# Repository Guidelines

## Project Structure & Module Organization

C++17 tools for imaging Heathkit H17 hard-sectored floppies with a Device Side FC5025 USB controller.

- `src/libs/` builds two static libraries into `output/libs/`:
  - `fc5025lib.a`: hardware side (`fc5025`, `drive`, `disk`, `heath_hs`, `decode`). `FC5025` is a singleton (`FC5025::inst()`) over libusb-compat.
  - `h17disk.a`: image-format side (`h17disk`/`h17v2disk` block-based file formats, `raw_track`/`raw_sector`, `track`/`sector`, `hdos`, `cpm`, `dump`, `disk_util`).
- `src/heathimager/heathimager.cpp`: GTK GUI imager; links both libraries plus libusb and GTK.
- `src/cmd/`: offline command-line utilities that read h17disk images (see `src/cmd/README.md`; several are marked WIP). `h8d_to_imd.cpp` is standalone and is not listed in `src/cmd/Makefile`.
- `output/` holds all build products and is git-ignored. Never commit it.
- `src/025_fc5025.rules`: udev rule for non-root FC5025 access on Linux.

## Build, Test, and Development Commands

Build in dependency order; each Makefile writes to `../../output/`:

```sh
make -C src/libs              # both .a libraries
make -C src/heathimager       # GUI -> output/heathimager
make -C src/cmd               # CLI tools -> output/<tool>
make -C src/libs docs         # Doxygen (src/libs/doxy.conf)
make -C src/<dir> clean
```

- Platform selection keys off `$(OS)`. Unless it is `Linux`, the Mac branch is used, so on Linux pass `make OS=Linux`.
- The Mac branch hardcodes `/opt/homebrew/Cellar/libusb-compat/0.1.8/` in `src/libs/Makefile` and `src/heathimager/Makefile`. Update both if the brew version changes.
- The GUI defaults to GTK 2. Use `make GTK_VERSION=gtk3` for GTK 3.
- `src/cmd` and `src/heathimager` don't track header dependencies. After editing a header in `src/libs`, run `make -C src/cmd clean` and `make -C src/heathimager clean` before rebuilding, or the tools will link stale objects.

There is no automated test suite. Verify changes by rebuilding and running the CLI tools (e.g. `output/h17dinfo <image>`) against existing images. Only CodeQL runs in CI (`.github/workflows/codeql-analysis.yml`).

## Coding Style & Naming Conventions

- `src/libs` compiles with `-Wall -Werror`, so any warning breaks the build. `src/cmd` uses `-Wall` without `-Werror`.
- There is no formatter config. Match the existing style: 4-space indent, braces on their own line, aligned parameter lists, and `//!` Doxygen file and member comments.
- Classes are PascalCase (`H17Disk`, `RawTrack`), methods are camelCase, and class constants use the `_c` suffix (`DataBlock_c`). Header guards look like `__H17DISK_H__`.

## Commit & Pull Request Guidelines

Commit subjects are short, imperative and sentence-case, with no prefix (e.g. "Properly report hard errors, remove debug printfs"). Work lands through feature branches merged by GitHub PR into `master`.
