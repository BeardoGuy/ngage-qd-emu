# Known issues and current limitations

This list covers what is currently approximated or missing in the RH-29
(N-Gage QD) emulator. Items marked `[HYP]` are emulator hypotheses, not
verified against a physical RH-29.

## Bluetooth is a stand-in only

RH-29 uses an LRB-4/MBT8016 Bluetooth module, not the LRB-2 module of the
classic N-Gage. The emulator provides a serial-bus stand-in that answers
the start-up HCI self-tests so the phone boots, but it does not execute
Bluetooth radio firmware and has no radio. The phone's Bluetooth menu and
self-tests complete; device discovery, pairing and transfers are not
available.

## Sensor, charger and power modelling are fixed values

- Zocus/current-sensor registers return fixed values (`0x0442` ID,
  measured-style register constants) rather than real current readings.
- Battery voltage/BSI ADC channels are fixed normal-battery values.
- Charging state, charger detection, battery curve, backlight and vibration
  are not modelled.
- The UEM 32-second watchdog, power-key latch and software power-off/restart
  are modelled.

## SIM and cellular network

- The SIM card is a made-up test card with a test-network IMSI and fixed
  GSM 11.11 files. It is not a real network identity.
- The cellular DSP is represented by a simulated GSM cell (`cell.c`): the
  phone camps, registers, shows full signal bars and the provider name
  "EmuTel". There is no SACCH, calls, SMS or data.
- The SIM UART error/parity bits and the UEM SIM timeout timer are not
  fully modelled.

## Audio

RH-29 has no separate TMS320DA250 audio DSP; its sound goes through the
UPP_WD2 internal DSP and MDI mailboxes to the UEM DAC/ADC. The emulator
provides stand-in tone, DevSound PCM and simulated-cell handlers. Exact
volume/gain curves and any real DSP processing are approximations. The
shared `adsp.c`/`c55x.c`/`c5509.c` code is retained from the common core
and tests but is gated off for RH-29; RH-29 firmware refuses the `adsp`
command and `ADSP.USB` files are ignored.

## Timing calibration still needs RH-29 hardware measurements

- The instruction timing in `timing.h` marks several values `[CAL]`
  (multiply, LDM/STM, MRS/MSR, MRC/MCR and some pipeline cases). They follow
  the ARM9TDMI manual and upstream calibration and would be improved by
  measurements on a real RH-29.
- Cache, write-buffer, SDRAM, flash and peripheral-bus wait states are
  ported from upstream N-Gage device calibration `[DEV]`; peripheral writes
  other than on-chip RAM are `[HYP]` two ticks shorter than reads.
- Cache tags are timing-only: the emulator does not keep stale cache data,
  so self-modifying code takes effect immediately and cache lockdown is not
  modelled.
- Some peripheral registers use documented stand-ins: the C: first-boot
  HelperDrv result `0x69`, RH-29 power-key hold `5 s`, panel ID/window
  behavior, DMA completion timing and mask-ROM/reset details.

## Memory card / hot-swap caveats

- Runtime attachment via F9 accepts folders or AaruFormat `.aaruf` images up
  to **1 GB**. Larger folders/cards are rejected.
- Folder cards are limited to FAT16; zip cards and AaruFormat images are
  never written back. `--mmc-writable` only writes folder cards.
- The dark native file/folder picker forcing is Windows-specific; other
  platforms use SDL's native picker styling.
- While the F9 dialog or a native picker is open, emulation is paused. The
  host speed indicator may briefly dip for a second after closing because
  wall-clock time advanced during the modal dialog.
- The phone's own memory-card formatting path can be slow; it writes blocks
  one at a time and the core processes card/DMA work in slices.

## Firmware and display

- Firmware files are not included. v4.10 (`RH2941.0C1 + RH2941.026`) and
  v4.60 (`RH2946.0C1 + RH2946.0S5`) are supported; a raw `SYM.ROM` dump
  fills only the first chip and is a diagnostic fallback.
- Display window decoding, panel ID response and status response are
  modelled sufficiently for clean UI rendering, but exact timings of all
  LCD controller commands are not exhaustively verified.

## Not included by design

The repository contains no firmware, games, NEM-4 `ngflash`/`fwtool`
flashing/recovery scripts, NEM-4 firmware modules or NEM-4 device test
programs. Those belong to the NEM-4 emulator and are not part of the
RH-29 emulator.
