# Build guide

## Requirements

- CMake 3.16 or newer
- A C99 compiler
- Python 3 (used by `tools/bin2h.py` and Windows packaging)
- Git
- Ninja, or Visual Studio's CMake generator

SDL3 (pinned to `release-3.4.22`) and libaaruformat (pinned to
`v1.0.0-beta.4.3`, including its submodules) are fetched and linked
statically by CMake. Use `-DNGEMU_AARUFORMAT=OFF` to build without
libaaruformat; AaruFormat card images are then refused.

## Standard build

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
```

The executable is `build/N-GAGE-QD-emu.exe` on Windows and
`build/N-GAGE-QD-emu` on other platforms. The optional small GUI front end
is built as `build/launcher.exe` / `build/launcher`.

A Visual Studio generator build should use a Release configuration:

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

A debug build is much slower.

## Windows clang-cl build

clang-cl is generally faster than MSVC `cl`. Install the
`C++ Clang tools for Windows` Visual Studio component, open a developer
prompt, and run:

```sh
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build build
```

With Visual Studio's generator, add `-T ClangCL` and build with
`--config Release`.

## MinGW / w64devkit build

A standard GCC C99 toolchain works with the Ninja generator:

```sh
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build
ctest --test-dir build
```

If CMake cannot find `ar`/`ranlib` for the fetched static libraries, make
sure the MinGW bin directory is on `PATH` before configuring.

## libaaruformat

`run <card.aaruf>` needs libaaruformat. CMake fetches it from
`https://github.com/aaru-dps/libaaruformat.git` at tag `v1.0.0-beta.4.3`
together with its `3rdparty/flac`, `3rdparty/uthash`, `3rdparty/xxHash`,
`3rdparty/BLAKE3` and `3rdparty/zstd` submodules. On Windows the fetched
source is patched by `cmake/aaruformat-windows.cmake` for MSVC/clang-cl.

To use a local checkout of the library source instead:

```sh
cmake -S . -B build -G Ninja -DFETCHCONTENT_SOURCE_DIR_AARUFORMAT=<path-to-libaaruformat>
cmake --build build
```

To build without AaruFormat support:

```sh
cmake -S . -B build -G Ninja -DNGEMU_AARUFORMAT=OFF
cmake --build build
```

Without it, folder and zip cards still work; `.aaruf` images are refused
with a message saying the build cannot read them.

## Tests

`ctest` runs:

- `ngcore-tests` (593 checks): CPU, MMU, IMEI, MMC/CID, MMC controller,
  Nokia firmware decoding, flash, SIM, C55x/C5509 core, tone, simulated
  cell and the RH-29 model tests (ADSP gating, MMC slot power, hot swap,
  watchdog, power-key latch, LCD panel status, Zocus ID). No SDL or
  firmware files are needed.
- `ngfront-tests` (29 checks): keyboard and gamepad mapping.
- `ngcli-smoke-tests` (5 checks): CLI usage, keys, IMEI and CID validation
  (no firmware or window required).

## Profile-guided builds

The C interpreter is the hot path. Building the core and frontend with
Clang's profile-guided instrumentation/use (`-fprofile-instr-generate` /
`-fprofile-instr-use`) gives extra headroom on slower hosts; train on a
boot and a game run. The measurements from the reference Windows build are
in [RH29_EMU_NOTES.md](RH29_EMU_NOTES.md).

## CI packages

The Continuous Integration workflow builds and tests the project on Windows
(LLVM clang-cl + Ninja, Release) and Linux (GCC + Ninja, Release). On pushes
to `main` it publishes the rolling `continuous-integration` pre-release with:

- `N-GAGE-QD-emu-windows-x64.zip`: executable, README, license notices;
- `N-GAGE-QD-emu-windows-x64-source.zip`: repository source plus the patched
  AaruFormat source (`third-party/aaruformat`);
- `N-GAGE-QD-emu-linux-x64`: Linux executable.

To build the source archive unpack it and configure with the AaruFormat
source override:

```sh
cmake -S . -B build -G Ninja -DFETCHCONTENT_SOURCE_DIR_AARUFORMAT=<source-dir>/third-party/aaruformat
cmake --build build
ctest --test-dir build
```

SDL3 is fetched separately at its pinned version.

## Build notes

- The bezel artwork lives in `assets/frame.png`. Building `N-GAGE-QD-emu`
  runs `tools/bin2h.py` to regenerate `src/frontend/frame_png.h` from it;
  the header is only rewritten when its contents change.
- `NGEMU_SDL_TAG` selects the pinned SDL3 git tag.
- `NGEMU_AARUFORMAT_TAG` selects the pinned libaaruformat git tag.
- On Windows, a stale archive must not be overwritten in place when using
  non-GNU object formats; remove old `.a`/`.lib` files before re-archiving.
