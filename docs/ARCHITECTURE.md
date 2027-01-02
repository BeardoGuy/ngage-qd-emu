# Architecture

N-GAGE-QD-emu is a dedicated emulator for the Nokia N-Gage QD (RH-29,
`WD2` / `STARLIGHT`), running Symbian OS 6.1 / Series 60 v1. Accuracy comes
first, then software compatibility, then speed.

## Approach: run the real ROM on emulated hardware

The RH-29 system ROM is not reimplemented. The emulator powers on an
emulated ARM920T (TI ARM915T) at the reset vector and lets the genuine
Nokia bootstrap, EKA1 kernel, variant, drivers and servers run unmodified.
Every system API is then the real one, including its bugs, limits and
timing.

What has to be emulated is the hardware the ROM talks to:

| Part | Status |
| --- | --- |
| ARM920T core (ARMv4T, ARM + Thumb) | Done, unit-tested |
| CP15: MMU, 64-entry I/D TLBs, lockdown, FCSE, wait-for-interrupt | Done, unit-tested |
| Instruction timing (ARM9TDMI pipeline, load-use interlocks, memory stalls) | Done; `[TRM]` values and measured upstream `[DEV]` values in `timing.h` |
| I/D caches (16 KB I / 8 KB D, 2-way, 16-byte lines) and 16-entry write buffer | Full line contents with write-back/clean/invalidate, SMC prefetch-ahead and DMA coherency; timing from upstream `[DEV]` measurements |
| SDRAM, flash and peripheral-bus timing | Done; per-model table in `model.c`, QD clock divider and measured line-fill/uncached costs |
| Nokia ASIC: interrupts, timers, DMA, clocks/DPLL, memory controller, GPIO | Modelled from ROM and schematic; strict-mode stops on unknown registers |
| LCD controller, 176x208 | Done; RH-29 RGB565 panel ID `0x29`, generic DCS windows/scan/pixel format and status protocol |
| Keypad | Done; RH-29 `ekeyb` layout 3 D/E matrix |
| MMC controller/card, ECP tokens, hot swap | Done |
| Audio (UPP_WD2 MDI to UEM DAC, stand-in tones/PCM/cell) | Done; no separate ADSP on RH-29 |
| UEM watchdog, power key, Zocus/battery fixed values | Done/stand-ins; per-model QD/NEM-4 register tables |
| SIM card and simulated GSM cell | Test card (or empty holder with `--no-sim`) + simulated cell |
| Bluetooth LRB-4/MBT8016 | Stand-in only |
| FM, USB, infrared | Absent on RH-29; no devices instantiated |

The ASIC is undocumented. Its map is found by running the ROM in *strict
mode*: the first access to an unmapped physical address stops the machine
with the address, value and PC. Registers are then identified from the code
that uses them, implemented, and recorded in `src/core/asic.c` and
`src/core/machine.c` with provenance comments. Nothing unknown is silently
answered with zero.

## Source layout

```
src/core/        emulation core: portable C99, no SDL; arm_jit_mem.c is the
                 only file that asks the OS for executable memory
  arm920t.*      CPU state, modes, exceptions, memory path, cache/TLB integration, run loop
  arm_exec.c     ARM instruction set (table decoder + interpreter fast paths)
  thumb_exec.c   Thumb instruction set (32 specialised decoders)
  arm_block.c    JIT front end: decoded/timed blocks per I-cache line
  arm_jit_*.c/h  x86-64/AArch64 JIT emitter, block maker and memory tables
  alu.h          barrel shifter, flags, condition codes
  cp15.c         system control coprocessor, MMU, TLBs
  timing.h       cycle costs, each tagged [TRM] or [DEV]
  model.*        per-model NEM-4/RH-29 flash, clock, DMA, panel, ADC and register facts
  bus.*          physical address space, wait states, region timing, fault capture
  machine.*      the machine: memory map, device wiring, native PMM first boot, reset/hotswap
  asic.*         Nokia ASIC: INTC, timers, DMA, DPLL, UEM, LCD, keypad, MMC port,
                 SIM UART, audio MDI stand-ins, Bluetooth stand-in, GPIO
  flash.*        two-bank RH-29 flash, AMD/Samsung command interface, erase/program
  romimage.*     Symbian ROM header parsing
  nokiafw.*      Nokia RH-29 service firmware -> 24 MiB flash image, coded area decode
  mmc.*          MMC host controller and card model
  mmccid.*       CID/CSD helpers and CRC7
  simcard.c      test SIM card
  cell.c         simulated GSM cell
  tone.c         sound mixing/recording
  adsp.*         shared core audio-DSP loader (gated off for RH-29)
  c55x.*, c5509.*  shared C55x/C5509 core and peripherals (unit-tested; not used by RH-29)
  md5.c, ng_md5.h  small MD5 used by the firmware fixture/bootstrap digest
  log.c/.h       logging
src/frontend/    command line and SDL3 host (window, input, pacing)
  main.c         CLI: install/info/run/keys/imei/cid/adsp
  sdl_host.c     window renderer, LCD-only/fit modes, dark F9 card dialog
  input.c        keyboard/gamepad event and key state handling
  keymap.c/.h    default and keymap.cfg keyboard/gamepad bindings
  card.c/.h      folder/zip/FAT16 card image and AaruFormat loading
  cardslot.c/.h  runtime MMC slot, hot attach, CID/ECP preparation, saveback
  fatimg.c/.h    FAT16 image writer/reader
  zipread.c/.h   zip reader
  aaruimg.c/.h   AaruFormat image loader (libaaruformat)
  ecp.c/.h       ECP card token recovery
  frame_png.h    640x480 bezel image
src/launcher/    GUI launcher and separate Keymap window
  launcher.c     launcher window, options, ROM install and emulator launch
  keymapper.c/.h Keymap window: cell capture, reset, clear and saving
tests/           CPU/MMU conformance and core/model tests
assets/frame.png 640x480 device bezel; magenta area is the LCD
tools/           optional generation scripts and SDL-free `rh29_boot.c` harness
docs/            build, usage, architecture, accuracy, hardware, known issues, notes
```

## Time and timing

The machine is cycle-driven. The CPU charges every instruction in FCLK
cycles (pipeline cost, load-use interlocks, plus memory cycles from the
bus). Devices advance in lock-step at their next event in their own clock
domain (26 MHz system clock, 32.768 kHz sleep clock). The host paces
emulated time to wall-clock time; it never changes what the guest sees, so
a run is deterministic for the same inputs.

CPU clock and memory timing follow the guest registers:

- ARM MCU clock comes from the DPLL (26 MHz reference up to 104 MHz, with
  the measured 11/24 us lock delay); the peripheral bus and timers 0-4 run
  at CPU clock / (bits 15-19 of the 0x120014/+18 clock pair + 1), which is
  /3 on the QD (`0x2A118480` reset value).
- SDRAM/flash/peripheral bus costs are selected by region kind:
  `NG_MEM_SDRAM`, `NG_MEM_FLASH` (per-model `fill`/`ifill` and uncached
  costs), `NG_MEM_TICKS` (bus-clock tick model for the ASIC window) and
  generic costs.
- Caches are 16 KB I / 8 KB D, 2-way, 16-byte lines, and hold their line
  contents. The D-cache is write-back, allocating on reads only; dirty
  lines write back on eviction or clean, stores become visible after a
  clean/eviction, and DMA/self-modifying-code coherency follows the same
  line state. The write buffer has 16 entries; SDRAM row changes add cost.
  CP15 cache maintenance, TLB victim cycling and page-table walks are part
  of the cycle accounting.

The PHY/serial/GPIO/SIM/MMC/LCD/audio paths advance through ASIC events
and cycle-stamped counters; see `docs/ACCURACY.md` and
`docs/HARDWARE.md` for constants and provenance.

## CPU engines: JIT and interpreter

The CPU has two engines that produce the same guest state in the same cycle:

- **JIT (default on x86-64 and AArch64):** `arm_block.c` caches decoded and
  timed blocks per I-cache line; `arm_jit_x64.c` / `arm_jit_a64.c` emit host
  code with inline cache-hit fast paths. The JIT hooks into I/D-cache line
  fills and drops, TLB page invalidation and CP15 state changes so
  self-modifying code and DMA remain coherent. `test_jit.c` runs 400 random
  ARM/Thumb programs in lockstep with the interpreter.
- **Portable interpreter (`--interpreter`, or hosts without a JIT):**
  `arm_handler[4096]` table decoder with specialised data-processing
  handlers (`dp_fn[64]`), 32 specialised Thumb decoders, `ready_max`
  interlock short-circuit, and per-1 KB-page fast translation entries
  (`ArmFastPage`) holding the host page pointer, region/cost and cache
  attributes. `NgBus.gen` and targeted TLB drops invalidate only affected
  pages; a 16-entry TLB hint avoids full scans.
- Both engines use the idle-loop fast-forward: ENOS's INTC polling loop is
  recognised as `idle_pc` and fast-forwarded like WFI while no interrupt is
  pending.
- PGO builds (Clang `-fprofile-instr-generate`/`-use`) trained on boot and
  gameplay give extra host headroom.

## Frontend

- SDL3 window with 640x480 bezel and 176x208 LCD texture; nearest scaling.
- `--lcd-only` (176x208 integer scale) and `--lcd-fit` (letterbox to fill)
  modes; F11 fullscreen; F9 hot swap.
- Dark in-window modal dialog for F9 card attachment with mouse and keyboard
  controls; compact 1x stacked-button layout inside the 176x208 LCD view.
- Native Windows file/folder pickers forced dark while open.
- SDL3 audio playback and `--wav` recording; keyboard/gamepad mapping;
  headless `--press`/`--card-toggle` scripted input.

## Data directory and state

The frontend keeps its data in `data/` next to the executable by default
(`src/frontend/datadir.c`), with `FLASH.BIN`, `FLASH-CHANGES.BIN`,
`IMEI.txt`, `CID.txt`, `launcher.cfg` and `keymap.cfg` in that directory. The global
`--data-dir DIR` option or `NGAGE_DATA_DIR` environment variable selects a
different directory, so multiple development instances can run at the same
time with separate flash images and state. Flash changes are saved as
changed 64 KiB blocks mapped correctly onto the two RH-29 flash banks.

## Tests

- `ngcore-tests`: CPU/MMU conformance programs, JIT/interpreter lockstep
  programs, IMEI, MMC/CID, MMC controller, Nokia firmware decoding, flash
  programming/erase/protection, SIM, C55x/C5509, tone, simulated cell and
  RH-29 model tests (ADSP gating, MMC slot power/hot swap, watchdog,
  power-key latch, clock/GPIO/DMA/ADC/panel/Zocus values).
- `ngfront-tests`: keyboard and gamepad mapping, remapping and `keymap.cfg` save/load.
