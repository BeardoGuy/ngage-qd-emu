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

- Zocus/current-sensor registers return fixed model values (`0x0461` ID and
  QD constants, versus NEM-4 `0x0442`) rather than real current readings.
- Battery voltage/BSI ADC channels come from the fixed per-model 14-channel
  table (RH-29 BSI 451, BL-6C 1070 mAh entry), not a charging/battery curve.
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

- `timing.h` now carries the measured upstream `[DEV]` values (MUL/MULL,
  LDM/STM, MRS/MSR, MRC/MCR, branch/refill) alongside `[TRM]` values. They
  were measured on an N-Gage (NEM-4) and give excellent RH-29 lockstep
  results, but direct measurements on a physical RH-29 would still be
  useful.
- Cache, write-buffer, SDRAM, flash and peripheral-bus wait states are
  ported from the upstream calibration; QD flash fills (43 D / 64 I), QD
  uncached flash (27/24 cycles), the /3 bus divider and DMA timings are in
  `model.c`. Peripheral writes other than on-chip RAM remain a small `[HYP]`
  approximation.
- The I- and D-caches hold their line contents and model write-back, clean,
  invalidate, DMA coherency and the two-instruction SMC prefetch window.
  Cache lockdown is still not modelled, and replacement is round-robin per
  set while real replacement is not fully characterised.
- Some peripherals use documented stand-ins: DMA completion details,
  Zocus/ADC fixed tables, LRB-4 HCI replies and mask-ROM/reset details.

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

- Firmware files are not included. Retail v3.15, v4.00, v4.10, v4.60,
  v5.00 and the d2.35 prototype are supported; see `COMPATIBILITY.md`.
- The QD display uses the RGB565 panel ID `0x29` and the generic DCS
  window/scan/pixel-format commands; status is stable `0x00020400`. Exact
  timings of all LCD controller commands are not exhaustively verified.
- A fresh install formats C: natively from the PMM first-boot record. With
  the real 0.7 s Samsung sector-erase timing, the first format takes about
  10-20 billion emulated cycles (roughly 2-3 minutes of phone time).

## Not included by design

The repository contains no firmware, games, NEM-4 `ngflash`/`fwtool`
flashing/recovery scripts, NEM-4 firmware modules or NEM-4 device test
programs. Those belong to the NEM-4 emulator and are not part of the
RH-29 emulator.
