# N-GAGE-QD-emu

[![Continuous Integration](https://github.com/BeardoGuy/ngage-qd-emu/actions/workflows/continuous-integration.yml/badge.svg?branch=main)](https://github.com/BeardoGuy/ngage-qd-emu/actions/workflows/continuous-integration.yml)

A Nokia N-Gage QD emulator for the RH-29 model (`WD2` / `STARLIGHT`),
running Symbian OS 6.1 / Series 60 v1. It boots genuine RH-29 system firmware
(retail v3.15, v4.00, v4.10, v4.60 and v5.00, plus the d2.35 prototype
developer package) on an emulated ARM920T (TI ARM915T) and emulates the
N-Gage QD hardware underneath.

<p align="center">
  <img src="media/screenshot-asphalt.png" width="400" alt="Asphalt Urban GT running in N-GAGE-QD-emu">
  <img src="media/screenshot-menu.png" width="400" alt="N-Gage QD menu in N-GAGE-QD-emu">
</p>

## Status

It boots to the setup and home screens and runs games from a memory card.
Tested with *Asphalt Urban GT* and *Asphalt 2* from a folder card.

| Part | Status |
| --- | --- |
| ARM9 processor (ARM, Thumb, MMU) | Done; instruction timing, caches holding line contents, write buffer and memory timing modelled; x86-64/AArch64 JIT by default (`--interpreter` selects the portable interpreter) |
| Firmware | Retail v3.15, v4.00, v4.10, v4.60 and v5.00 and the d2.35 prototype; see [firmware compatibility](docs/COMPATIBILITY.md) |
| RH-29 ASIC, timers and interrupts | Done; per-model QD clock/flash/DMA/display/ADC values, LCD, keypad, MMC, audio and UEM paths modelled |
| Screen | Works; RH-29 panel ID and 2A/2B/2C window protocol |
| Keypad | Works; QD layout 3 D/E matrix |
| Memory card (MMC) | Works; folder, zip and AaruFormat cards, ECP tokens, hot swap |
| Audio DSP and sound | No separate ADSP on RH-29; tone/PCM/cell stand-in through UPP_WD2 MDI to UEM DAC |
| SIM card | A made-up test card |
| Phone network (cellular DSP) | Simulated cell; signal shows, no calls or SMS |
| Bluetooth | LRB-4/MBT8016 stand-in only; no radio firmware yet |
| Battery, charger, power sensors | Fixed values; UEM watchdog and power key modelled |
| FM radio, USB, infrared | Not present on RH-29; no devices instantiated |

Details: [Firmware compatibility](docs/COMPATIBILITY.md),
[Accuracy and limitations](docs/ACCURACY.md),
[RH-29 hardware facts](docs/HARDWARE.md) and
[Known issues](docs/KNOWN-ISSUES.md).

## Download

The [CI pre-release](https://github.com/BeardoGuy/ngage-qd-emu/releases/tag/continuous-integration) contains the latest successful Windows x64 and Linux x64 builds from `main`. It is not an official release and contains no firmware or games.

The Windows archive contains `N-GAGE-QD-emu.exe`, the license notices and README. The Windows source archive also contains the patched AaruFormat source used for that build. See [Building the project](docs/BUILD.md) for source builds.

## Build

Requirements:

- CMake 3.16 or newer
- A C99 compiler
- Git
- Ninja, or Visual Studio's CMake generator

SDL3 and libaaruformat are fetched and linked statically by CMake.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
```

For a Visual Studio Release build:

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

See [Building the project](docs/BUILD.md) for Windows clang-cl/MinGW notes,
libaaruformat options and profile-guided builds.

## Launcher

A small dark-themed GUI launcher is built alongside the emulator as
`launcher.exe` (or `launcher` on other platforms). Put it in the same
folder as `N-GAGE-QD-emu.exe` and run it to choose:

- fullscreen
- LCD-only (no bezel) or LCD-fit (stretched/letterboxed)
- window scale (1x-4x)
- debug window (opens a separate console window with the emulator log)
- empty SIM holder (`--no-sim`, **No SIM card**)
- sync the phone clock to the PC at startup (`--sync-time`, **Sync PC time**)
- keymap editor (**Keymap** opens a separate window for keyboard and gamepad bindings)
- screen scaling filter: Nearest, Linear, Dot, Dot PSP Color, LCD grid or Grayscale
- MMC card: none/empty slot, folder card, or AaruFormat `.aaruf` image
- writable folder card (`--mmc-writable`)

Click **Launch N-GAGE-QD-emu** to start the existing emulator executable
with those options. The launcher is a GUI-subsystem program, so it does not
open a console of its own; the debug window option passes `--debug-window`
to the emulator. Selecting a scaling filter automatically raises a 1x scale
to 2x so the dot/LCD pattern is visible. The launcher remembers the last
settings and, if no configuration exists, picks up `work/ngage-app` when that
folder is next to the source tree.

## Install firmware

Obtain the official firmware service package for the Nokia N-Gage QD
(RH-29). The installer supports retail v3.15, v4.00 (including the Chinese
single-file combined builds), v4.10, v4.60 and v5.00 packages, plus the
d2.35 prototype developer package; see
[Firmware compatibility](docs/COMPATIBILITY.md) for the full tested chart.
The v4.10 and v4.60 files are listed here as reference MD5s:

| File | Role | MD5 |
|---|---|---|
| `RH2941.0C1` | v4.10 MCU | `2a01009c675dec5cfb4733b8f6fc9eb6` |
| `RH2941.026` | v4.10 language pack | `b1abafcbfcf8d69472bf196638428ace` |
| `RH2946.0C1` | v4.60 MCU | `d75d37cb4a3cffe48c881c1754de5810` |
| `RH2946.0S5` | v4.60 language pack | `d65fdde7287947efb66cec137f1378e7` |

**Developer ROM support:** the d2.35 prototype developer package
(`RH29D235.0C1` + `RH29D235.002`) is supported and boots to the setup screen.
A plain 4.10 Game Developer runtime ROM dump is only a post-remap CPU view
and is not a complete bootable flash image without the matching pre-remap
low flash/service firmware.

```sh
N-GAGE-QD-emu install <folder-containing-firmware>
N-GAGE-QD-emu info
```

RH-29 has no separate audio DSP, so no `ADSP.USB` image is needed; the
installer ignores and removes a stale one. This project does not include
firmware or games.

By default the emulator keeps its data (`FLASH.BIN`, flash changes, IMEI/CID,
the launcher config and `keymap.cfg`) in `data/` next to the executable, for example
`build/data/`. Use `--data-dir DIR` or the `NGAGE_DATA_DIR` environment
variable to select another directory, so multiple development instances can
run side by side with independent flash images and state.

## Run

```sh
N-GAGE-QD-emu run                       # empty MMC slot
N-GAGE-QD-emu run <folder-or-zip>       # memory card made from a folder or zip
N-GAGE-QD-emu run <card.aaruf>          # AaruFormat memory card image
N-GAGE-QD-emu run --lcd-only            # 176x208 LCD only, no bezel
N-GAGE-QD-emu run --lcd-fit             # LCD only, stretched/letterboxed to fill
N-GAGE-QD-emu run --lcd-only --scale 3 --filter dotpsp_color_mobile
N-GAGE-QD-emu run --no-sim               # boot with an empty SIM holder
N-GAGE-QD-emu run --sync-time            # set phone date/time from the host PC
N-GAGE-QD-emu run --interpreter          # use the portable interpreter instead of the JIT
```

In a windowed run, `F9` ejects a present MMC card; when the slot is empty it
opens a dark-themed dialog to attach an AaruFormat image (`.aaruf`) or a
folder card (up to 1 GB).

### CPU engine

On x86-64 and AArch64 the emulator runs guest ARM/Thumb code through a JIT
by default. The JIT uses the same cache, TLB and cycle accounting as the
portable interpreter and is verified cycle-for-cycle against it by the test
suite. Use `--interpreter` to force the table-driven interpreter. The
emulator's data directory, firmware installation and memory-card options are
the same for both engines.

### Host time sync

`--sync-time` (or `NGAGE_SYNC_TIME=1`, or the launcher's **Sync PC time**
checkbox) provisions the phone's native PMM calendar with the PC's local
date and time at startup and re-anchors the UEM RTC day counter at zero, so
the phone shows the host date and time. On a freshly installed phone the
firmware's own first-boot time prompt remains; confirm it once and later
runs with sync enabled re-apply the PC time. This uses the same native PMM
calendar provisioning approach as `project-iterum`. See
[Running and using N-GAGE-QD-emu](docs/USAGE.md) for details.

See [Running and using N-GAGE-QD-emu](docs/USAGE.md) for command-line
options, controls, firmware installation, memory cards, LCD-only modes,
sound, scripted input and troubleshooting.

## Documentation

- [Build guide](docs/BUILD.md)
- [Usage guide](docs/USAGE.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Firmware compatibility](docs/COMPATIBILITY.md)
- [Accuracy and limitations](docs/ACCURACY.md)
- [RH-29 hardware facts](docs/HARDWARE.md)
- [Known issues](docs/KNOWN-ISSUES.md)
- [RH-29 port and technical notes](docs/RH29_EMU_NOTES.md)

## Credits

- **Michael Fitzmayer** for his ngage-emu https://github.com/ngagesdk/ngage-emu/ ,this project started as a fork of his repo when it didn't used to support the RH-29 N-Gage QD and was only meant for NEM-4. He did all the initial groundwork and was very open to feedback. Thanks man.
- **RazvanG** did the firmware research and reverse engineering with me for a long time; this project also includes his research into how the ECP, the copy protection of some N-Gage games, works. The emulator's support for ECP-protected games is built on this work. Also, the time sync function with PC also comes from his research. Thanks a lot for keeping the N-Gage Community alive!

## License

Copyright 2026 BeardoGuy. Released under the MIT license. See
[LICENSE.md](LICENSE.md).

[![Co-created with AI](https://madebyhuman.iamjarl.com/badges/co-created-white.svg)](https://madebyhuman.iamjarl.com)
