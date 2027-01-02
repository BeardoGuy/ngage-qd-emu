# Usage guide

## Firmware installation

Install the official RH-29 service firmware files, or the folder that
contains them:

```sh
N-GAGE-QD-emu install <folder-or-firmware-files>
N-GAGE-QD-emu info
```

Supported packages:

| Profile | Files | Role |
|---|---|---|
| v3.15 | `RH2931.5C1` + any `RH2931.5xx` PPM | MCU + language pack |
| v4.00 APAC | `RH2940.0C1` + any `RH2940.xxx` PPM | MCU + language pack |
| v4.00 Chinese combined | `RH2940.0C2`, `0C3` or `0C4` | Single MCU+PPM file |
| d2.35 prototype | `RH29D235.0C1` + `RH29D235.002` | Developer prototype MCU + language pack |
| v4.10 | `RH2941.0C1` + `RH2941.026` | MCU + language pack |
| v4.60 | `RH2946.0C1` + `RH2946.0S5` | MCU + language pack |
| v5.00 | `RH2950.0C9` | Single MCU+PPM file |

`Compare/RH2940.0C1` is byte-identical to APAC `RH2940.0C1`. See
[Firmware compatibility](COMPATIBILITY.md) for the full tested chart of
working packages and language-pack variants. When a folder holds several
MCU or language-pack variants, select the specific pair; for a folder with
one package, **Folder...** selects it automatically.

Reference MD5 values for the v4.10 and v4.60 files:

| Profile | Files | Role | MD5 |
|---|---|---|---|
| v4.10 | `RH2941.0C1` | MCU | `2a01009c675dec5cfb4733b8f6fc9eb6` |
| v4.10 | `RH2941.026` | Language pack | `b1abafcbfcf8d69472bf196638428ace` |
| v4.60 | `RH2946.0C1` | MCU | `d75d37cb4a3cffe48c881c1754de5810` |
| v4.60 | `RH2946.0S5` | Language pack | `d65fdde7287947efb66cec137f1378e7` |

Calculate a file's MD5 with PowerShell:

```powershell
Get-FileHash .\RH2941.0C1 -Algorithm MD5
Get-FileHash .\RH2941.026 -Algorithm MD5
```

The installer verifies the block structure and builds the 24 MiB RH-29
flash image (16 MiB chip at PA `0x00000000` plus 8 MiB chip at PA
`0x02000000`). By default the emulator keeps its data in `data/` next to the
executable (for a build tree, `build/data/`). Use the global option
`--data-dir DIR` or the `NGAGE_DATA_DIR` environment variable to choose
another directory, for example one per development copy so several
instances can run side by side:

```sh
N-GAGE-QD-emu --data-dir D:\ngage-data info
N-GAGE-QD-emu --data-dir D:\ngage-data install RH29\v4.10
N-GAGE-QD-emu --data-dir D:\ngage-data run work\ngage-app
```

Files kept in the data directory:

| File | Meaning |
|---|---|
| `FLASH.BIN` | Installed 24 MiB flash image |
| `FLASH-CHANGES.BIN` | Phone-written flash blocks (C: drive, settings) kept between runs |
| `IMEI.txt` | Kept virtual IMEI, when set |
| `CID.txt` | Kept memory-card CID, when set |
| `keymap.cfg` | Custom keyboard/gamepad bindings from the Keymap window |

RH-29 has no separate audio DSP; an `ADSP.USB` file is ignored and removed
by the installer. A `SYM.ROM` dump is accepted as a diagnostic fallback,
but it fills only the first flash chip and boot may stop early. This
project includes no firmware or games.

## GUI launcher

`launcher` is a separate small GUI front end that starts the emulator
executable in the same folder. It provides checkboxes for fullscreen,
No SIM card (empty SIM holder, `--no-sim`), Sync PC time (`--sync-time`),
LCD-only, LCD-fit, window scale, debug window, a screen filter selector
(`<`, clickable name, `>`),
MMC mode (empty slot, folder, or AaruFormat image), Browse and Writable
folder, an **Install ROM** panel, plus **Keymap** (opens a separate keymapper
window), **Launch N-GAGE-QD-emu** and **Quit** buttons. `Enter` launches and
`Escape` quits. Settings (including the selected filter and No SIM option)
are kept in `launcher.cfg` in the emulator's data directory; key bindings are
kept separately in `keymap.cfg` there.

Selecting a filter that is only visible once the 176x208 LCD is upscaled
(`Linear`, `Dot (mobile)`, `Dot PSP Color`, `LCD grid`) automatically changes
a 1x scale to 2x. Filters that need upscaling are also bumped to 2x when a
saved configuration is loaded at 1x.

The **Install ROM** panel shows **Installed** or **Not installed**. Use
**Folder...** to pick the folder holding the two RH-29 service files, or
**Files...** to select the two files together (the native file picker allows
multiple selection). The launcher runs the existing
`N-GAGE-QD-emu install` command and shows the result or error in the launcher
header. If no firmware is installed, clicking **Launch N-GAGE-QD-emu** stops
with the error "No ROM installed. Use Install ROM (Folder/Files) first."

On Windows the launcher is a GUI-subsystem program, so it does not open a
command shell window of its own. The **Debug window** option passes
`--debug-window` to the emulator, which opens a separate console window for
the emulator log even when launched without a console. The emulator's CLI
and normal behavior are unchanged; the launcher simply runs
`N-GAGE-QD-emu.exe run --data-dir <its data directory>` with the selected
options and card path, so its firmware status and `launcher.cfg` match the
emulator. By default both use `data/` next to the executable;
`NGAGE_DATA_DIR` or launcher `--data-dir DIR` selects another directory.

## Commands

```text
N-GAGE-QD-emu install <folder-or-files>  install firmware
N-GAGE-QD-emu info                       show installed firmware and model profile
N-GAGE-QD-emu run [options] [card]       boot the phone
N-GAGE-QD-emu keys                       list keyboard/gamepad mappings
N-GAGE-QD-emu imei [IMEI]                show or set the virtual IMEI
N-GAGE-QD-emu cid [CID]                  show or set the memory card CID
N-GAGE-QD-emu adsp [...]                 diagnostic PE/ADSP loader (refused with RH-29 firmware)
```

`run` accepts an optional memory card argument: a folder, a zip file, or
an AaruFormat image (`.aaruf`). With no card argument the phone boots with
an empty MMC slot.

## Run options

```text
--headless         no window, run flat out
--cycles N         stop after N CPU cycles
--scale N          initial window scale (default 1)
--fullscreen       start fullscreen (F11 toggles while running)
--lcd-only         show only the 176x208 LCD, no bezel (integer scale)
--lcd-fit          like --lcd-only, stretched/letterboxed to fill the window
--filter NAME      LCD scaling filter: nearest, linear, dot_mobile,
                   dotpsp_color_mobile, lcd_grid, grayscale
--imei IMEI        use this IMEI for this run only
--cid CID          use this memory card CID for this run only
--mmc-writable     write changed/new files back to folder cards at exit
--debug-window     open a separate console window for the emulator log (Windows)
--wav FILE         record phone sound (16-bit mono 48 kHz) to FILE
--card-toggle N    eject/insert the MMC card at CPU cycle N (repeatable, up to 16)
--no-sim           leave the SIM holder empty (test no-SIM behaviour)
--sync-time        set the phone calendar and RTC from the host PC's local date/time
--press C KEY      headless: hold KEY from CPU cycle C for 100 ms (repeatable, up to 32)
--fresh            ignore kept C: drive and settings; keep nothing from the run
--screenshot F     save the LCD framebuffer to BMP file F at the end
--interpreter      use the portable CPU interpreter instead of the default
                   x86-64/AArch64 JIT
--verbose          log device and chip traffic
--trace            log every instruction
--trace-from N     log every instruction from CPU cycle N on
--lenient          raise external aborts on unmapped accesses instead of stopping
```

### LCD-only modes

- `--lcd-only` removes the 640x480 bezel and presents only the phone's
  176x208 LCD, integer-scaled by `--scale N` (default 1). A typical
  small-display use is `--lcd-only --scale 2`.
- `--lcd-fit` shows the same 176x208 LCD using letterboxed scaling so it
  fills a resized or fullscreen window.

The F9 card-attachment dialog has a compact 1x layout with stacked
full-width buttons in these modes, so the whole dialog fits inside the
176x208 view. Mouse and keyboard controls both work.

### Screen filters

`--filter NAME` selects how the 176x208 LCD is scaled:

| Name | Effect |
|---|---|
| `nearest` | pixel-perfect nearest-neighbour scaling (default) |
| `linear` | bilinear smoothing |
| `dot_mobile` | EKA2L1-style dot-matrix glow |
| `dotpsp_color_mobile` | dot-matrix glow with PSP colour correction |
| `lcd_grid` | subtle LCD pixel-grid effect |
| `grayscale` | monochrome output |

Aliases such as `dot`, `dotpsp`, `lcd` and `off` are accepted. The dot and
LCD grid filters need the LCD to be upscaled to be visible: use `--scale 2`
or more (3x is recommended for `dotpsp_color_mobile`), `--lcd-only`/`--lcd-fit`,
or enlarge the emulator window. At 1x the LCD maps 1:1 and only colour
correction applies. The 2x dot filters bias their sample phases so the dot
grid remains visible instead of cancelling out on flat colours.

### CPU engine

On x86-64 and AArch64 the emulator uses its JIT by default. The JIT and the
portable interpreter produce the same state at the same CPU cycle; the JIT
is typically around 2x faster on boot and gameplay workloads. Use
`--interpreter` to force the interpreter (for debugging or if JIT code
allocation is unavailable). A host without a JIT backend automatically
falls back to the interpreter.

### No-SIM mode

`--no-sim` leaves the SIM holder empty: the phone still powers the SIM
interface, but nothing answers its reset or byte transfers, letting you test
the handset's no-SIM / "Insert SIM card" behaviour. The setting is preserved
across a guest software reset. In the launcher it is the **No SIM card**
checkbox (saved as `no_sim=1` in `launcher.cfg`), which passes `--no-sim` to
the emulator.

### Host time sync

`--sync-time` sets the phone's calendar and RTC from the host PC's local
date and time at startup. The same option is available as the launcher's
**Sync PC time** checkbox (saved as `sync_time=1` in `launcher.cfg`) or the
`NGAGE_SYNC_TIME=1` environment variable.

The emulator provisions the phone's native ENOS PMM calendar records
(tag `0xD4F4`) in the active PMM catalogue and re-anchors the UEM hardware
day counter at zero, so the phone displays the host date/time instead of
advancing the stored default calendar. If the PMM area is still erased, it
first creates the standard PMM catalogue and factory-format record. On a
newly installed phone the original firmware first-boot time prompt remains
guest-owned; confirm it once, and later launches with sync enabled re-apply
the PC time. Without `--sync-time` the previous RTC behaviour is unchanged.
This follows the native PMM calendar provisioning approach used by
`project-iterum`.

## Window and card dialogs

| Key | Action |
|---|---|
| F9 | Eject MMC card; if the slot is empty, open the attach dialog |
| F11 | Toggle fullscreen |
| F12 | Phone power key |

When F9 is pressed with an empty slot, a dark-themed in-window dialog asks
whether to attach an **Aaruf image...** (`.aaruf` file) or a **Folder...**.
Cancel or Escape leaves the slot empty. The dialog supports mouse clicks,
Tab/arrow focus movement, Enter/Space to choose and Escape to cancel.

After choosing, the native Windows file/folder picker opens. Runtime
attached folders and card images may be at most **1 GB**; a larger folder
is rejected with a dark error dialog. A runtime folder card changes are
written back on exit or replacement when `--mmc-writable` is set. With no
card attached at boot the phone boots with an empty slot and then detects
the card attached by F9.

## Memory cards

A folder card's files are read into memory and laid out as a FAT16 card
image, normally 32 MB to 2 GB with spare space for files the phone writes.
A zip card is read-only. An AaruFormat `.aaruf` image is a real card dump:
its blocks, CID, CSD and OCR are loaded and the image file is never
written.

For a folder card, `--mmc-writable` writes changed/new files back to the
folder when the run ends and removes files the phone deleted. It cannot
update zip or AaruFormat cards.

Card images and folder cards may contain ECP-protected games; the emulator
extracts the card token from `nc.dat`/`cwivenc.dat` and applies it to CID
bytes 1-8, with the retail write-protection behaviour unless
`--mmc-writable` is used.

The memory card CID is 16 bytes, 32 hex digits (or 30 and the CRC byte is
added). `N-GAGE-QD-emu cid` shows the decoded manufacturer, product name,
serial and date. The kept CID is used for folder/zip cards unless `--cid`
overrides it or an AaruFormat image supplies its own.

## IMEI

The IMEI is 15 digits; given 14 digits the check digit is added. Without
one the phone uses `000000000000000`. `N-GAGE-QD-emu imei` shows the
current value and `--imei` overrides it for one run. The value is logged
and kept; the phone's permanent memory (where the guest reads it) is not
yet fully modelled.

## Controls

`N-GAGE-QD-emu keys` prints the full keyboard and gamepad layout.

| N-Gage QD | Keyboard | Gamepad |
|---|---|---|
| Navigation | W A S D, arrow keys | D-pad, left stick |
| Select / rocker press | Space, Enter, numpad Enter | South / Cross, left stick click |
| 1-9, 0 | Numpad (phone order) and number row | Face buttons / right stick |
| * and # | Numpad / and * | Left / right trigger |
| Left / right softkey | Q / E, F1 / F2 | Left / right shoulder |
| Green / red | F3 / F4, Escape | |
| Menu / C / pencil | Tab / Backspace / Shift | Guide / Back / |
| Power | F12 | |

Keys are sent to the phone as held keys; the guest's own keypad scanning
decides what it sees.

### Keymap window

**Keymap** in the launcher header opens a separate `N-GAGE-QD-emu Keymap`
window listing every N-Gage key with columns for its keyboard and gamepad
bindings. Click a binding cell and press the new keyboard key, or press a
gamepad button / move a stick direction. The next input replaces that
column for the phone key and is removed from any other phone key. Right-click
a cell clears the binding, **Reset defaults** restores the built-in layout,
and **Close** (or Escape) closes the window. Changes are saved immediately to
`keymap.cfg` in the active data directory; the emulator loads that file on
the next run, and `N-GAGE-QD-emu keys` prints the active layout.

## Sound

RH-29 has no separate audio DSP. The emulator models the UPP_WD2 internal
DSP/MDI path to the UEM audio DAC and ADC for key/beep tones, DevSound PCM
samples and the simulated GSM cell. SDL3 audio playback is enabled in
windowed runs; use `--wav FILE` to record 16-bit mono 48 kHz output.
Key `5` produces the DTMF pair 1336 + 770 Hz and the Menu key produces the
1760 Hz beep in the reference test.

## Scripted and headless use

`--headless` runs without a window and without the real-time frame limit.
`--press CYCLE KEY` holds a key for 100 ms of CPU time from the given CPU
cycle, up to 32 presses. Key names come from `N-GAGE-QD-emu keys`.
`--card-toggle CYCLE` ejects/inserts the card at a cycle, up to 16 times.
`--screenshot FILE.bmp` saves the final 176x208 framebuffer.

Example: boot from a fresh C: image, capture a screenshot at 3 G cycles,
with the Menu key pressed at 3.1 G cycles:

```sh
N-GAGE-QD-emu run --headless --fresh --cycles 3000000000 \
  --press 3100000000 menu --screenshot shot.bmp path/to/card
```

## Flash and state

Phone writes are stored next to the installed firmware in
`FLASH-CHANGES.BIN` (64 KiB blocks that differ from `FLASH.BIN`) and
restored on the next run. `run --fresh` ignores those changes and keeps
nothing from the run. Installing firmware replaces `FLASH.BIN` and deletes
`FLASH-CHANGES.BIN`.

## Profiling and tracing

`--verbose` logs device and chip activity. `--trace` logs every
instruction; `--trace-from N` starts instruction tracing at a cycle.
`--lenient` continues past unmapped guest accesses instead of stopping.
`--screenshot` records the final LCD frame as a BMP file.
