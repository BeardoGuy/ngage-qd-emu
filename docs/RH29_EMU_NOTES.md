# RH-29 port and technical notes

Technical notes from porting the N-Gage emulator core to the Nokia N-Gage QD
RH-29 (`WD2`). The RH-29 frontend keeps its state in `data/` next to the
executable by default (or `--data-dir DIR` / `NGAGE_DATA_DIR`), so separate
development copies can run side by side with independent flash images, C:
drives and settings.

## Key findings and fixes

### Stock MCU MD5 contradiction resolved

The RH-29 service MCU stores its low area `0xA000..0x2AD000` coded, exactly
like NEM-4 (different geometry/key id, same word-transform tables). The ROM
header at `0x174` gives start `0xA000`, end `0x2AD000`, key id `0x11C4`;
v4.10 and v4.60 use different key0/key1 words but the same transform.

Applying the NEM-4 transform tables over `0xA000..0x2AD000` to the stock
v4.10 pair produces the stored MCU MD5 exactly:
`be87bc4467bc4c53f6de1ee8d80d9285`. The previous `+0x500000` region is a
separate runtime-remap source (the `0x50000000`-linked main ROM view), not the
decoded low module image. `ng_fw_decode()` now decodes the RH-29 coded area
for both models; the old `--fixture-md5` bypass is no longer used by default
and is legacy diagnostic only.

### Flash topology and MMU/alias behavior

* RH-29 is modeled as a 16 MiB chip at PA `0x00000000` and an 8 MiB chip at
  PA `0x02000000` (24 MiB image). The absent bank at `0x04000000` is mapped as
  an erased/no-write-open-bus region so bootstrap probes succeed.
* Flash model IDs are Samsung `00EC/22F8` (bank 0) and `00EC/22FA` (bank 1).
* The main runtime ROM view maps `0x50000000..0x51170000` with the
  `0x5000A000..0x50311000 -> PA 0x50A000..0x811000` remap source; all main
  trees/modules parse and run correctly.

### C: drive first boot and post-format hardware modeling

Service files leave the C: LFFS partition erased (`PA 0x02400000..0x027FFFFF`).
Originally the RH-29 EStart mount-failure path was reached with a first-boot
HelperDrv stand-in (`0x69`). That hook has since been removed: a fresh
install now writes only the native PMM catalogue record `0xD4/3 = 105`, and
the phone's own ENOS/EStart/HelperDrv path formats C: and then writes the
record back as 100 (see the 2027-01-01 accuracy pass below). With the real
0.7 s Samsung sector-erase timing, formatting takes about 10-20 billion
cycles (~2-3 minutes of phone time).

Additional modeled RH-29 registers encountered after format/startup:

* `0x15042C` (16-bit companion-bus-area config storage, `[HYP]`).
* `0x121000..0x12103C` start-up configuration block (from the EStart table
  at `0x503EF5BC`; 32-bit storage, with 16-bit halfword access support).
* The ASIC plain-register fallback now supports 16-bit accesses to 32-bit
  storage registers and 32-bit accesses spanning adjacent 16-bit registers
  (used by kernel/module read-modify-write helpers).

### Display panel: LCD ID and window protocol (black borders fixed)

RH-29 `lcd.ldd` uses the same D-series-compatible 3A/36/2A/2B/2C init as
NEM-4, but frames traffic differently: command words have `+00 = 0x0928xxxx`,
parameter words `+00 = 0x0924xxxx`, and pixel words `0x8924xxxx`.

The driver reads the panel ID with command `0x04` (configuration
`0x07840003`) and selects 12-bit/4K mode 4 when the ID high byte is `0x83`.
`asic.c` now returns the four read bytes `{0x00, 0x83, 0x00, 0x00}` for that
command (and zero status for command `0x09`), and decodes the RH-29 2A/2B
window words plus 2C write start.

Root cause of the broken UI/black borders: the core previously returned `0xFF`
for every read. The driver therefore took its unknown-panel path (mode 0),
skipped the `0x2B` page-window parameters for partial updates, and drew rows
into the wrong places. In RH-29 mode the column/page window words are decoded
with the driver's nibble-swapped reversed coordinates:

* `rev(word) = ((word >> 8) & 0xF) | (((word >> 16) & 0xF) << 4)`
* `0x2A` (column): `x0 = (0xAF - (word1 & 0xFF)) & 0xFF`,
  `x1 = (0xAF - rev(word0)) & 0xFF`
* `0x2B` (page): `y0 = (0xCF - (word1 & 0xFF)) & 0xFF`,
  `y_end_exclusive = (0xCF - rev(word0)) & 0xFF` (rows `y0..y_end-1`)
* `0x2C` restarts pixel writes at the window's top left.

The core harness and frontend now show the stock v4.10 and v4.60 time-setup
screens cleanly, with no misplaced black bars and no NEM-4 UI content.

### QD keypad: ekeyb layout 3 (all keys on the D/E matrix)

Stock RH-29 `ekeyb.dll` uses layout 3: all 24 keys sit on the 6x5 D/E matrix
and there is no GENIO rocker. The mode-3 table decodes as rows E0..E5,
columns D0..D4:

| Row | D0 | D1 | D2 | D3 | D4 |
|-----|----|----|----|----|----|
| E0 | Up | Left | Right softkey | Clear | Menu |
| E1 | Down | Right | End | Edit | Select (centre) |
| E2 | Left softkey | - | `1` | `6` | `8` |
| E3 | Send | - | `5` | `7` | `#` |
| E4 | - | - | `9` | `0` | `3` |
| E5 | - | - | `*` | `2` | `4` |

`asic.c` uses `kp_matrix_rh29` and disables the rocker inputs when the model
is RH-29; `machine.c` calls `ng_asic_set_model()` with
`m->model == NG_MODEL_RH29`. NEM-4 keeps its original classic wiring. Probes
on the time-setup screen confirmed that Left/Right move the field cursor,
Down changes the field, digit keys edit it, Clear leaves the screen, and
Select/softkey presses register. The existing frontend mapping (WASD/arrows,
Space/Return/Enter = select, Q/E/F1/F2 = softkeys, F3/F4 send/end, Tab menu,
Backspace C, Shift edit, F12 power, number row/numpad digits) remains the
default and `N-GAGE-QD-emu keys` prints it. The launcher **Keymap** window
opens a separate editor with columns for all N-Gage keys, keyboard bindings
and gamepad buttons/stick directions; changes are saved to `keymap.cfg` in
the active data directory and loaded by the emulator on the next run
(`src/frontend/keymap.c`, `src/launcher/keymapper.c`).

### Firmware version compatibility

All complete RH-29 firmware packages in the local collection were tested:
v3.15 (24 language packs), v4.00 APAC (10 language packs), the v4.00 Chinese
single-file combined builds (`0C2`, `0C3`, `0C4`), the d2.35 prototype
package, v4.10, v4.60 and v5.00. Every package installs with matching
MCU/PPM MD5 verification and boots to the Time setup screen. The public
chart is in `docs/COMPATIBILITY.md`.

Several version-dependent assumptions were fixed:
* `ng_fw_decode()` accepts the RH-29 coded-area end from the ROM header:
  0x2AD000 for v3.15/v4.10/v4.60, 0x2AE000 for v4.00 Chinese combined and
  0x2AF000 for v5.00. The same word transform tables reconstruct all of
  them with matching stored MD5 digests.
* `NgFwInfo.has_ppm` marks firmware files carrying PPM/language blocks, so
  the v4.00 Chinese combined and v5.00 files install as one MCU+PPM file
  without a separate language pack.
* The first-boot C: format hook now scans the ROM for the Thumb
  `movs r4,#0; ldrsh r0,[r5,r4]; cmp r0,#0x69; beq` sequence instead of
  using fixed v4.10/v4.60 addresses. This fixed the post-AUX-start data
  abort (far `E59FF044`, reset reason 26) seen on v3.15, the prototype,
  v4.00 Chinese combined and v5.00 builds.
* `ng_model_from_flash()` also recognizes RH-29 from the ROM header's key
  id (`0x17C = 0x11C4`) when a combined image has no separate PPM header.

### SIM UART timing and application launch (menu freeze fixed)

Opening Menu (or any application) previously left only the top status/title
bar with the rest of the screen white and unresponsive, matching the old
NEM-4 emulator issue. Root cause was the SIM UART at `0x150800` in `asic.c`:
ENOS's SIM driver's long responses got out of step with the emulated card
because the UART reported transmission events too late and did not model the
16-byte FIFO receive-count continuation. The driver fell out of step, powered
the card again (three `sim: card powered` starts at boot instead of one), and
opening an app never drew its UI. A scripted-key probe still showed a blank
body 3 seconds after pressing Menu with the old behaviour.

The core also has a `--no-sim` test option (`ng_asic_set_sim_absent()` in
`asic.c`): the SIM holder is left empty, the interface powers up but the
card never answers reset or byte transfers, and the flag survives a guest
software reset. The launcher exposes it as the **No SIM card** checkbox and
passes `--no-sim` to the emulator.

The core now ports the upstream NEM-4 SIM interface fixes:

* status `0x04` (transmit FIFO wants more) is raised when the last byte
  written starts out on the line, and `0x08` (transmission finished, with
  `0x04`) when that last character has gone out, a character before the
  card's answer can arrive;
* `+08` arms `sim_rx_want` and counts unread bytes (`sim_rx_got`); once
  reached, the receiver continues in 16-byte blocks without another `+08`
  write until `+08` is re-armed (16-byte FIFO level), and the delayed
  `sim_txdone_at` event is gone.

After the fix the SIM card powers once at boot, Menu opens after about a
second of guest time (title/status bar first, then the app grid), Contacts
opens and shows its "Copy new SIM contacts to Contacts?" dialog, and the app
responds to softkeys (No dismisses the dialog to the contacts list; menu
Right softkey exits to the home screen). First launch of an app can take a
moment while it initialises and writes its C: data, so the title bar can be
visible briefly before the body fills in.

### Power-key latch model

The bootstrap reads UEM register `0x3F` (status); bit 1 is the power key held
from power-on. `[HYP]` NEM-4 keeps the original 1.5 s window
(`3 * 32768 / 2` ticks). With the valid RH-29 panel ID the bootstrap runs a
longer LCD initialisation, and its first timer IRQ reaches the power-on check
at `0x3090` only at about 198 M cycles (~1.9 s). The 1.5 s latch had already
expired, so the check saw no power key and switched the phone off via
`0x2F00`/hang `0x2F14`. RH-29 therefore holds the key for 5 s
(`5 * 32768` ticks) to cover the full boot path. The hold is model-dependent
so NEM-4 timing is unchanged. (The 2027-01-01 model-table pass tightened the
RH-29 hold to 2.5 s, `5 * 32768 / 2` ticks.)

### Power-key interrupt model

Pressing the power key also raises the UEM's interrupt line, which is how a
running phone notices the key: the UEM latches bit 9 (`0x0200`) of its
interrupt status register (CBUS device 1 register `0x15`), an interrupt
status where a write of 1 clears a bit, and asserts UEM_INT. UEM_INT reaches
UPP_WD2 as second-level interrupt group 2 bit 15 (`+150100` pending,
`+150012` enable; groups 2-6 drive INTC source 25). `cbus.dll`'s handler for
IrqCTSI_IRQ reads the group pending bit, acknowledges it and dispatches the
status bits: flat interrupt 6 (mask `0x0200`) is `ekeyb.dll`'s power-key
handler, which reads UEM status register `0x1F` bit 1 to tell a press from
a release and sends the Symbian key event. ENOS's own UEM handler
(`0x515B60F4`) reads the same status registers for its own bits. The
emulator latches `0x0200` on both key press and release, models register
`0x15` as write-1-to-clear, and keeps the group-2 pending bit set while the
UEM line is high. A short press opens the power menu (Remove mem. card /
Switch off! / profiles).

### Idle speed and host load

At the idle screen the host title showed about 80% speed with only a few
percent host CPU, while boot was 100% host-bound. Two causes were found:

* ENOS's UI polling loop (at `0x514B0858` in v4.10, `0x514B0868` in v4.60)
  reads the six INTC `+0x14` registers through kernel thunks forever, ~45
  instructions per iteration, instead of executing a WFI. `ArmCpu` now has
  an `idle_pc`: `rh29_find_idle_pc()` finds the loop by its 20-byte sequence
  of ORs over the INTC reads (verified against the `mov r0,#0x80` + BL just
  before it), and `arm_run` treats `pc == idle_pc` with no pending IRQ/FIQ
  as a WFI, fast-forwarding cycles until the next event while keeping normal
  interrupt wake-up. `arm_reset` preserves `idle_pc`.
* `lcd.ldd` polls panel status (command `0x09`) every ~300 ms. The emulator
  returned zero, but the driver treats a status word lacking bits `0x20400`
  (or with bits outside `0x1FC0`, `0xC000003F`, `0x2A400000`, `0x3F0000`) as
  a panel change and resets the display, each time running two 100 ms kernel
  busy-wait loops (`0x5031DFA0`, ~22 M cycles per burst). Command `0x09` now
  returns the five bytes `{00, 00, 02, 04, 00}` (lcd.ldd drops the first and
  assembles the rest as `0x00020400`).

With both fixes, the GUI title stays at 99-100% at the idle screen and host
CPU stays below ~45% (usually 6-25%), with one small ~35 ms hiccup about
every 30 s of guest time.

### Interpreter and memory timing speed work (ported from upstream)

The upstream NEM-4 core (checked against `ngagesdk/ngage-emu` main at
`9f93b2a6`, 2026-12-21) has a faster C interpreter than the older snapshot
this port started from. Its interpreter files differ from the earlier
snapshot only by Bluetooth-module-CPU `block_a1` support, so the interpreter
work below is the current upstream design; the newer Bluetooth/flash tooling
is NEM-4/btfw specific and not used by RH-29. The latest upstream main also
has the full cache/write-buffer/peripheral-bus timing model that the RH-29
snapshot lacked; that model is now ported too, with RH-29's board constants.

Ported, preserving RH-29's instruction timing model (`timing.h`
calibration):

* `arm_exec.c`: table decoder (`arm_handler[4096]`) with data-processing
  copies specialised on bits 25-20 (`dp_body`/`dp_fn[64]`), so an ARM
  instruction reaches a class handler directly instead of walking the
  decoder's condition tree; RH-29's multiply/LDM/STM/MSR/MRC/MCR timing is
  kept.
* `thumb_exec.c`: `thumb_body` with bits 15-11 passed as a constant and 32
  specialised copies (`thumb_fn[32]`), one indirect call per Thumb
  instruction, again with RH-29's timing kept.
* `arm920t.h`: `ready_max` short-circuit for the load-use interlock check
  (`arm_use_reg` is free while no load result is pending).
* `cp15.c`/`arm920t.c`: only CP15 writes that actually change a remembered
  translation bump `NgBus.gen`; a TLB refill drops only the fast pages of
  the replaced/new entry (`arm_fast_drop`, plus a `fast_domains` check for
  DACR); a small 16-entry TLB lookup hint avoids the 64-entry linear scan.
  Cacheable page misses in `arm_read`/`arm_write`/`fetch` read/write the
  remembered host pointer directly instead of falling through `ng_bus_*`.
* `arm920t.c`: the fast path also runs conditional instructions (condition
  false costs 1 cycle in place), common data-processing ops with and without
  S, immediate and register-offset LDR/STR/LDRB/STRB/halfword transfers
  (including PC-relative and LDR PC), MUL/MLA/MULL, LDM/STM, B/BL and BX,
  with MUL/LDM/STM/halfword/register-offset forms in an out-of-line helper;
  the straight-line fast loop chains across non-branching ARM and Thumb
  instructions, so the outer loop (interrupts, hooks, fetch checks) is
  entered about 6x less often.
* Memory timing ported from upstream `arm920t.c`/`bus.c`:
  `ArmMem`/`ArmFastPage`/`NgRegion` kinds, 16 KB I / 8 KB D 2-way 16-byte
  timing tags, 16-entry write buffer, SDRAM row tracking, line-fill and
  write-buffer drain costs, uncached-access costs, cache maintenance timing
  (`arm_cache_op`) and page-walk cost (`arm_walk_cost`). The caches hold tags
  only: data is always read from memory, so accuracy of results is unchanged.
* RH-29 board mapping of the timing model: SDRAM region `NG_MEM_SDRAM` with
  upstream costs (13-cycle uncached word/halfword/byte, 20+row D-fill,
  17+row I-fill, 6.10/5.08-cycle write-buffer drain, 33 dirty victim);
  flash regions `NG_MEM_FLASH` with 23/8 uncached costs, 46 D-fill / 67
  I-fill; ASIC peripheral window `NG_MEM_TICKS` with the 26 MHz bus tick
  model (`TICKS_ISRAM_R 8`, `TICKS_ISRAM_W 6`, `TICKS_REGS_R 7`,
  `TICKS_CHIPREV 10`, `TICKS_SLOW_R 12`, `TICKS_PORT 7`,
  `MEMCTL_COST 4`, writes two ticks shorter); `arm_set_clock()` follows the
  CPU DPLL write and reset (`asic.c`).

Why this fixes the slowdown: the old "all cached accesses are free" timing
let guest busy-wait delay loops (boot animation, menus, game loading) finish
in ~1.4 G cycles, so the host had to execute many more instructions per
emulated second and could not keep up when the game got busy. With the
device memory timing the guest takes the real number of cycles per loop
(boot animation now reaches the idle screen at about 2.9-3.2 G cycles, ~27 s
at 104 MHz), leaving enough host headroom to run at 100% emulation speed.

A PGO build (official Clang 22.1.3 with `-march=native`, trained on boot +
Asphalt menu/race) was used for the reference Windows verification.
Clean GUI verification on a Ryzen 7 3750H: during the boot animation the title averaged 99.5% (min 90% on one
startup sample) with host CPU averaging 68.7%; during the Asphalt race it
averaged 99.9% (min 96%) with host CPU averaging 78.5% (previously the game
ran at ~64%). `ngcore-tests` 593/593 and `ngfront-tests` 29/29 pass with the
ported timing model; boot reaches the idle screen at ~30 s and Asphalt
reaches its menu and an active race normally.

## Host time sync (`--sync-time`)

Ported the startup clock provisioning approach from
`razvang-dev/project-iterum` (`core/src/provision.cpp` and
`core/src/main.cpp`). The CLI option `--sync-time`, the launcher checkbox
**Sync PC time** (`sync_time=` in `launcher.cfg`) and the environment
variable `NGAGE_SYNC_TIME=1` apply the host PC's local date/time before
boot.

`ng_machine_sync_host_time()` (`machine.c`) reads the active ENOS PMM
catalogue in the last 64 KiB of flash chip 0 and updates the two active
calendar payloads (record tag `0xD4F4`, subrecords 0 and 1) with Symbian
TTime microseconds (`epoch 62168256000000000`). If the whole PMM area is
still erased it first writes the standard PMM active/spare layout and
factory-format request record, matching the phone's own first-boot layout.
It then re-anchors the UEM day counter at zero and sets the time-of-day via
`ng_asic_set_rtc_time()`; the UEM clock-set flag remains `0xC0`. PMM edits
are kept through `FLASH-CHANGES.BIN` like other phone flash changes.

Verified on a completed v4.10 state: the home screen changed from the
stored calendar plus old day-counter date (`Mo 22/03/2004`) to the host
date (`We 30/12/2026`) and host time. A fresh erased install was also
provisioned correctly (PMM records written, C: formatted normally). As with
project-iterum, the original firmware first-boot time prompt remains
guest-owned; restarting with sync enabled re-applies the host time.

## Frontend data directory and kept flash changes

* `src/frontend/datadir.c` defaults to `data/` next to the executable and
  supports `--data-dir DIR` or `NGAGE_DATA_DIR` for separate development
  instances. The data directory holds `FLASH.BIN`, `FLASH-CHANGES.BIN`,
  optional `IMEI.txt`/`CID.txt`, the launcher's `launcher.cfg` and the
  keymapper's `keymap.cfg`.
* `save_flash_changes()` originally used NEM-4's three-8-MiB-chip offset
  formula. On RH-29 that mapped image offsets `0x1000000..` (the second
  bank, where the C: format lives) to a nonexistent chip index or to the
  wrong part of bank 0, so the saved change blocks overwrote firmware bytes
  on the next run (white screen). `flash_block_contents()` now maps image
  offsets `< 0x1000000` to the 16 MiB bank 0 and `0x1000000..0x17FFFFF` to
  the 8 MiB bank 1. Verified with a fresh headless first boot (C: formatted,
  65 change blocks saved, reaches time setup) followed by a second boot that
  loads those 65 blocks and reaches the same clean time-setup screen.

## Core harness

`tools/rh29_boot.c` is an SDL-free harness compiled from `src/core/*.c`.
Build (MinGW example from the repository root):

```powershell
$env:PATH = "C:\MinGW\bin;" + $env:PATH
$srcs = @('adsp.c','c55x.c','c5509.c','bus.c','cp15.c','arm920t.c','arm_exec.c',
          'thumb_exec.c','romimage.c','asic.c','flash.c','simcard.c','imei.c',
          'mmccid.c','mmc.c','tone.c','cell.c','nokiafw.c','machine.c','log.c',
          'md5.c') | ForEach-Object { "src/core/$_" }
gcc -O2 -std=c99 -I src/core -o tools/rh29_boot.exe tools/rh29_boot.c @srcs
```

Run stock v4.10 from erased C: (fast-erase speeds up testing only):

```powershell
.\tools\rh29_boot.exe ..\RH29\v4.10\RH2941.0C1 ..\RH29\v4.10\RH2941.026 `
    1600000000 --log info --fast-erase --shot rh29_shot.ppm
```

Useful harness options:

* `--fast-erase` shortens flash sector-erase timing for iteration (this
  paragraph predates the model table; the current QD default is the real
  0.7 s per 64 KB sector, 0.2 s per 8 KB boot sector).
* `--cdrive-in FILE` loads a previously saved 4 MiB C: image before boot
  (skips first-boot format once the hook sees a non-erased C:).
* `--cdrive-out FILE` saves the final 4 MiB C: flash region after the run.
* `--shot FILE.ppm` writes the 176x208 LCD framebuffer as a binary PPM.
* `--adsp FILE` loads an audio DSP image; `--log info|warn|error|trace`.

## Verified stock results

* v4.10 `RH2941.0C1 + RH2941.026`: first boot formats C: and reaches the
  time-setup / home UI. No fixture is applied; the stock MCU MD5 gate passes
  from the decoded image. Harness and frontend screenshots show a clean
  time-setup screen (`Time: 04:58 PM`, `OK`).
* v4.60 `RH2946.0C1 + RH2946.0S5`: likewise formats C:, reaches the system UI
  and shows the N-Gage time setup screen (`10:26 PM` in the final harness
  run, 17 distinct colours).
* Rebuilt edited firmware pairs (v4.10 extended MCU, v4.60 replace)
  pass the guest MD5 gate and continue boot progress.
* Scripted-key probe on v4.10: time/date setup accepts softkeys, Menu opens
  its grid, and Contacts opens (dialog responds after its initial load).
* Strict verification passes on stock v4.10 and v4.60.
* `ngcore-tests`: 594 checks, 0 failures. `ngfront-tests`: 40 checks,
  0 failures.

## Frontend build notes

The CMake project builds the shared `ngcore` static library, the
`N-GAGE-QD-emu` frontend and the test executables. SDL3 and libaaruformat are
fetched by CMake; see `docs/BUILD.md`.

`N-GAGE-QD-emu install <firmware-folder>` installs the two-bank RH-29 flash
into the data directory (`data/` next to the executable by default); `N-GAGE-QD-emu run <card>` launches the
window.

`--lcd-only` shows only the phone's 176x208 LCD (no bezel, integer-scaled;
`--scale N` sets the initial scale) and `--lcd-fit` shows the same LCD
stretched/letterboxed to fill a resized/fullscreen window. The F9 card
dialog switches to a compact 1x layout with stacked full-width buttons
inside the 176x208 LCD view, so it fits and stays usable (mouse and
keyboard) in both LCD-only modes.

## Notes

* Emulator-only stand-ins (`[HYP]`) are logged and should not be confused
  with real-hardware validation. The first-boot PMM record layout, power-key
  hold, DMA completion details and fixed sensor/ADC values remain emulator
  models; the old HelperDrv PC stand-in is gone. The legacy `--fixture-md5`
  path remains an explicit diagnostic option.

## 2026-12-21: RH-29 hardware accuracy pass

The latest upstream NEM-4 emulator (`https://github.com/ngagesdk/ngage-emu`,
main at 2026-12-21, commit c04c2a90) was downloaded and compared with the
RH-29 port, and the RH-29 service manual/schematics/parts list and firmware
tree were re-read. Full hardware facts are in `docs/HARDWARE.md`.

### What changed

* **RH-29 has no separate audio DSP (ADSP).** The schematic and parts list
  show no TMS320DA250/AIC23/ADSP flash (NEM-4 has all three), and the RH-29
  firmware tree has no `adsp.dll`, `adspctrl.ldd`, `adspserver.exe`,
  `AudioServer.exe` or `MusicPlayer*`. The NEM-4 ADSP stand-in (UART
  ADSPComm, UEM 0x10 bit 5 power-up, GPIO 9 running level and GPIO 0/1
  handshake) is now gated off in the RH-29 model. The frontend ignores and
  removes `ADSP.USB` for RH-29, reports the real audio path in `info`, and
  refuses `N-GAGE-QD-emu adsp` for RH-29 firmware.
* **Audio now uses the real RH-29 path.** Ported upstream `tone.c`/`cell.c`
  and the MDI stand-in handlers for key/beep tones (PhoNet resource 0xF3),
  DevSound PCM samples (resource 0xE8, 16 kHz with volume) and the simulated
  GSM cell (resource 0xF0). On RH-29 the UPP_WD2 internal DSP feeds digital
  audio through the MDI mailboxes to the UEM's audio DAC (`MICDATA`/
  `EARDATA` in the service manual). Added SDL3 audio playback and `--wav`
  recording. Verified key `5` produces the DTMF pair 1336+770 Hz, Menu
  produces the 1760 Hz beep, and the recorded WAV has non-silent samples
  (16,904 non-zero bytes), with no ADSP activity in the log.
* **RH-29 does not have FM radio, USB or infrared.** Confirmed from the parts
  list/schematics (no Nectar TEA5767HN, no mini-B USB/EMIF02-USB02, no IrDA
  transceiver) and firmware tree (`CRadioEngine.dll`, `IrCOMM.csy`, etc.
  absent). No FM/USB/IR device is instantiated for either model; the model
  profile now documents this explicitly.
* **MMC card support and hot swap.** Replaced the stub MMC with the full
  upstream controller/card model (CMD0/1/2/3/7/9/10/12/13/15/16/17/18/24/25,
  CSD/OCR/CID, block reads and writes, write protection, DMA card port timed
  at 8.66 MHz). Added upstream `card.c`/`fatimg.c`/`zipread.c`/`aaruimg.c`/
  `ecp.c` so `N-GAGE-QD-emu run <folder|zip|aaruf>` builds a FAT16 memory card
  (or loads an AaruFormat card image, with libaaruformat enabled and fetched
  pinned to v1.0.0-beta.4.3), plus `--mmc-writable`. Without a card argument
  the phone now boots with an empty MMC slot. The card-slot LP3921
  ("Lester") regulator/level shifter is modelled from GENIO 12 (schematic
  p. 8-10): the card is silent until the phone drives GENIO 12, and power
  cycles reset it to idle. Added hot swap at runtime: F9 in the window or
  repeatable `--card-toggle CYCLE` in headless runs, plus
  `ng_machine_card_insert/eject/toggle` and `ng_mmc_remove/ng_mmc_set_powered`.
  In the GUI, F9 ejects a present card; when the slot is empty it opens a
  dark-themed choice dialog drawn in the emulator window and then the Windows
  file or folder dialog (forced dark) to attach an AaruFormat image (`.aaruf`)
  or a folder as the memory card.
  Runtime attachment rejects folders/cards over 1 GB (`cardslot.c`,
  `ng_card_load_limited`/`ng_card_build_limited`), supports ECP tokens and
  image CID/CSD/OCR, and writes changes back to a runtime folder card when
  `--mmc-writable` is set at exit or replacement. A scripted boot with a
  test card answered CMD1..CMD18 and read the FAT; after an eject the
  firmware saw time-outs, powered the slot down/up and polled; after
  reinsertion it reinitialised the card and read the FAT again. The phone
  displayed its own "Memory card inserted. Select 'Remove mem. card' from
  pow. key menu before removing it." notice.
* **Flash program timing.** Ported upstream's 11.5 us word-program model
  with DQ7/DQ6 status polling and command-ignore during programming; kept the
  RH-29 two-chip topology (16 MiB at 0x00000000, 8 MiB at 0x02000000, absent
  bank at 0x04000000) and Samsung flash IDs.
* **UEM watchdog, Zocus, reset.** Ported UEM register 0x12 32-second
  watchdog (and zero = switch off), measured Zocus register values
  (id 0x0442, 0x85=4, 0x8E=0x8B64, 0x8F=1437, 0x95=795, 0x97=0x7F00), UEM
  write-only register reads, and software-reset restart with on-chip RAM
  preservation. Added ARM_STOP_POWER_OFF handling (blank screen, clean exit).
* **Scripted input.** Added headless `--press CYCLE KEY` (up to 32), used
  for the key-tone test and reproducible UI checks.

### Tests and verification

* `ngcore-tests`: 594 checks, 0 failures (includes upstream `test_tone`,
  `test_cell`, expanded `test_mmc`, flash program-status checks, and new
  `test_model.c` covering RH-29 ADSP gating, MMC slot power, hot swap,
  watchdog, power-key UEM interrupt latch and LCD panel status, plus the
  Zocus id).
* `ngfront-tests`: 40 checks, 0 failures (includes remapping and keymap.cfg
  save/load tests).
* Stock v4.10 headless boot with the formatted C: image reaches the system
  UI (harness and frontend screenshots clean); `N-GAGE-QD-emu info` reports the
  RH-29 hardware profile; `N-GAGE-QD-emu install <firmware-folder>` ignores/removes any stale `ADSP.USB`.
* GUI hot-swap attachment verified end-to-end with the dialogs: F9
  eject -> F9 -> dark in-window choice dialog -> Folder dialog attaches a
  folder card (and starts it from no card at boot); AaruFormat `.aaruf` image
  attaches as a real card and logs its CID/CSD/OCR path; a >1 GB folder is
  rejected with the dark error dialog "the folder is larger than 1024 MB";
  `N-GAGE-QD-emu run` with no card boots with an empty slot and then attaches by
  F9. The choice dialog supports mouse, Tab/arrows, Enter/Space and Escape,
  and its wide dark buttons show the full "Aaruf image..." label.
* Upstream changes reviewed but not ported: LRB-2 Bluetooth module firmware
  emulation (RH-29 uses a different LRB-4/MBT8016 module; its stand-in
  remains), GDB, host Bluetooth passthrough, profiles and other frontend
  tooling. The upstream CPU/cache/peripheral-bus timing model is now ported
  (see above).

## 2027-01-01: RH-29/QD hardware-fidelity pass from ngagesdk/ngage-emu

The measured RH-29 facts from the newer `ngagesdk/ngage-emu` (`model.c`,
`docs/HARDWARE.md`, `flash.c`, `asic.c`, `cp15.c`) are implemented:

* **Central model table.** New `src/core/model.h` / `model.c` describes both
  NEM-4 and RH-29: flash geometry and timing, line fills, panel format/ID,
  chip revision, clock key hold, Zocus/GENIO/pins/memctl/GPIO reset values,
  DMA speed table, ADC table (14 channels), battery model.
* **QD clock and bus.** Clock control pair resets to `0x2A118480` (`0x2A110480`
  after QD clears bit 15); peripheral bus and timers 0-4 run at CPU clock /
  (bits 15-19 + 1) = 104/3 MHz on QD; `arm_set_clock` now takes the divider;
  DPLL lock delay 11/24 us; EL slow-block tick formula updated; MMC bus clock
  follows clock bits 7-10.
* **Flash.** QD Samsung parts: 16 MB with 1 MB banks and 8 MB with 512 KB
  banks; 8 KB boot sectors in the top 64 KB; 0.7 s/64 KB and 0.2 s/8 KB
  erase; power-on sector protection with the `0x60`/A6 sequence; lock verify
  bit; per-model line fills (43/64) and uncached read costs (27/24).
* **DMA.** QD controller: address low bits dropped, signed 6-bit steps,
  8/16/32-bit widths with narrow-source burst fills, group progress and
  measured per-model timings; DMA read identity/width quirks.
* **Display.** QD panel ID `0x29`; generic DCS window/scan/pixel-format
  handling (0x2A/0x2B/0x36/0x3A/0x2C); RGB565 host framebuffer and
  screenshot path, RGB565-aware filters; status remains stable ready.
* **Other hardware values.** QD chip rev `0x1081`, GENIO `0x3450/0x021E`,
  pin functions `0x0A00`, Zocus `0x0461`/`0x6E00`/1359/797, memctl status
  words and empty select, GPIO read quirks, ADC table (BSI 451), BL-6C
  model metadata, LRB-4 HCI stand-in values from the shared module firmware.
* **First boot / PMM.** A fresh install (erased PMM and C:) now writes the
  native PMM record `0xD4/3 = 105`; ENOS reads it and the phone's own
  EStart/HelperDrv formats C:, then writes 100 back. The forced HelperDrv /
  AUX-reason hooks are gone. With real 0.7 s sector erases the fresh format
  takes ~10-20 billion emulated cycles (~2-3 minutes of emulated phone time)
  and was verified to reach the system UI (v4.60).
* **Caches, CP15, TLB.** Instruction and data caches now hold their line
  contents (write-back/clean/invalidate, SMC prefetch-ahead, DMA/self-modifying
  coherency); CP15 c7 clean writes dirty lines back; TLB victim switches to
  cycle counting after entry 63; page-walk cost added; timing values updated.
* **Tests.** Added model checks for chip rev, clock pair, GENIO/pins/GPIO,
  memctl status, Zocus, ADC, QD DMA address/width quirks and RGB565 panel
  pixels; flash checks for QD protection/unlock and 0.7 s erase timing.

## 2027-01-01 (later): x86-64/AArch64 JIT

The `ngagesdk/ngage-emu` block JIT was ported and is enabled by default on
x86-64 and AArch64:

* Added `arm_block.c` (front end: decodes and times blocks from I-cache line
  contents, tracks D-cache/D-TLB line tables and dispatches blocks),
  `arm_jit_make.c`, `arm_jit_mem.c`, `arm_jit_x64.c`, `arm_jit_a64.c`,
  `arm_jit.h` and `arm_jit_emit.h`.
* Integrated JIT hooks with the local cache/TLB/CP15 implementation
  (line fills/drops, D-cache dirty/clean tables, TLB page drops/returns,
  reset invalidation) and added `ArmEngine`/`arm_set_engine`,
  `arm_fetch_page`/`arm_fetch_line`, `cp15_itlb_mask`, and handler-table
  accessors.
* Updated the interpretive CPU model to the newer measured semantics the JIT
  assumes (MUL/MULL timing, LDM/STM base writeback and result latency, MSR SPSR
  and MRC p15 timing, single-transfer bit-4 decoding), and fixed fast paths
  so both engines match cycle-for-cycle.
* Frontend enables the JIT by default on x86-64/AArch64 and adds
  `--interpreter`; the launcher is unchanged and passes normal run options.
* Tests: ported `test_jit.c` (400 random ARM/Thumb programs in lockstep,
  `ngcore-tests` 630 checks, 0 failures); `ngfront-tests` 40 checks.
  v4.60 boot to UI at 4,000,000,000 cycles is pixel-identical and same
  PC/cycle between JIT and interpreter; the JIT run was ~2.1x faster on the
  same boot workload.
