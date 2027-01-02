# Accuracy and limitations

Every behaviour that is not exact, or that rests on an assumption, is listed
here. An item leaves the list only when it is implemented from a primary
source or measured on a real Nokia N-Gage QD (RH-29).

Provenance tags: `[SM]` service manual, `[SCH]` schematic, `[PL]` parts
list, `[ROM]` RH-29 firmware tree, `[TRM]` ARM9TDMI Technical Reference
Manual, `[DEV]` measured on a phone or ported from the calibrated upstream
N-Gage device measurements, `[HYP]` emulator hypothesis.

## CPU (ARM920T / TI ARM915T)

| Item | Current behaviour | Source / plan |
| --- | --- | --- |
| Instruction timing | ARM9TDMI pipeline issue cycles, load-use interlocks per register, branch/exception refill; `timing.h` carries the measured upstream `[DEV]` values alongside `[TRM]` values | `[TRM]`, upstream `[DEV]`; direct RH-29 measurements still desirable |
| Multiply timing | MUL/MLA: 2 + signed Booth early-termination steps (1-4), accumulate free, no extra result latency; MULL family: 3 + steps | upstream `[DEV]` |
| LDM/STM timing | max(n, 2) cycles; LDM loading PC takes n + 4 (PC counted); only the last register of a multi-register load has the result latency; STM of one register takes 2 cycles. ARM STM stores the base value from before writeback; LDM writeback rules match ARM9TDMI | upstream `[DEV]` |
| MRS / MSR / MRC / MCR | MRS 1 cycle; MSR flags 1, control 3, SPSR 3; MRC p15 1 cycle plus word-load result latency (back-to-back to same register 2); MCR p15 5 cycles | upstream `[DEV]` |
| STR/STM of PC | stores PC + 12 | believed correct for ARM9TDMI, verify |
| MULS / MULLS C flag | left unchanged (ARMv4: UNPREDICTABLE) | verify |
| MSR writing T | ignored and logged (UNPREDICTABLE) | verify |
| Unaligned LDRH | aligned read, logged | verify |
| Registers at reset | zero (UNPREDICTABLE on hardware) | deterministic by choice |
| CP14 debug channel | reads 0 (no debugger) | correct without JTAG |
| CPU ID | `0x54029152` (TI ARM915T r2), cache type `0x05109149` `[DEV]` | matches TI ARM925T (ARM9TDMI, 16 KB I / 8 KB D caches, 2-way, 16-byte lines) |
| Idle loop | ENOS's INTC polling loop (`0x514B0858` v4.10, `0x514B0868` v4.60) is fast-forwarded like WFI while no IRQ/FIQ is pending | verified on v4.10/v4.60 |
| CPU engines | **JIT default on x86-64/AArch64**: block front end caches decoded/timed instructions per I-cache line; x86-64/AArch64 back ends emit host code with inline cache-hit fast paths and interpreter fallback. `--interpreter` selects the portable C99 table interpreter (`arm_handler[4096]`, specialised `dp_fn[64]`, 32 Thumb decoders, `ready_max`, `ArmFastPage`). Both engines match cycle-for-cycle; `test_jit.c` runs 400 random ARM/Thumb programs in lockstep | ported from upstream; lockstep test and v4.60 boot comparison |

## Memory system

| Item | Current behaviour | Plan |
| --- | --- | --- |
| I-cache / D-cache | `[DEV]` 16 KB I (512 sets), 8 KB D (256 sets), 2-way, 16-byte lines, by modified virtual address. **Both caches hold their line contents.** D-cache is write-back, allocates on reads only, supports write-through/uncached by C/B bits, writes dirty lines back on eviction or clean, and keeps memory unchanged until write-back. I-cache holds the lines it filled; self-modifying code takes effect after the two prefetched instructions or line invalidation; DMA reads/writes observe coherent line state. Line fills: SDRAM 20 (17 I-fill) + 8 row; QD flash 43 (64 I-fill), NEM-4 46 (67); dirty victim + 33. CP15 c7 clean/invalidate operations write back and update cache/JIT state | Replacement is round-robin per set while real replacement is random/unknown `[HYP]`; cache lockdown still not modelled |
| Write buffer | `[DEV]` 16 entries, draining at 6.10 cycles per word, 5.08 per byte/halfword, + 11 for a new SDRAM row; full buffer stalls core; uncached reads and line fills wait for it to drain; a drain only waits for the last write to start | SDRAM bank row tracking as upstream `[DEV/HYP]` |
| Flash / SDRAM / on-chip RAM wait states | `[DEV]` SDRAM uncached 13 cycles (word/halfword/byte, + 8 row). QD flash: 43 D / 64 I line fills, uncached 27 (word) / 24 (byte or halfword); NEM-4: 46/67 fills, 23/8 uncached (flash writes through the write buffer). Peripheral-bus ticks are CPU cycles / (bits 15-19 of the `0x120014/+18` clock pair + 1), reset pair `0x2A118480` giving 104/3 MHz on QD; QD timings: on-chip RAM read 8 / write 6, `0x0C120000` registers 7, chip revision 10, slow registers 12, ports 7, memory controller 4 ticks | Peripheral writes other than on-chip RAM remain a small `[HYP]` approximation |
| FCSE | Applied whether or not the MMU is on | verify |
| Page table walk cost | Uncached bus reads plus `T_WALK_PAGE` (2 CPU cycles) beyond the reads | `[DEV]` |
| TLB | 64-entry I/D TLBs, lockdown, round-robin replacement from lockdown base; once a miss takes entry 63 the victim counts CPU cycles from the base (`TLB_COUNT_LEAD`) until the next flush/lockdown write; targeted fast-page invalidation on CP15/TLB changes | ARM920T TRM, upstream `[DEV]` |
| Cache timing provenance | Ported from upstream `ngagesdk/ngage-emu`; per-model line fills and uncached flash costs in `src/core/model.c` | RH-29 board constants in `model.c`/`asic.c`/`machine.c` |

## RH-29 machine and ASIC

| Item | Current behaviour | Plan / notes |
| --- | --- | --- |
| Physical map | RH-29 two-chip flash: 16 MiB at PA `0x00000000` (1 MiB banks), 8 MiB at PA `0x02000000` (512 KiB banks) = 24 MiB image; absent bank at `0x04000000` mapped erased/open-bus for bootstrap probes; SDRAM 16 MiB at `0x0A000000`; memory controller `0x08000000`; peripheral window `0x0C000000` (2 MiB, kernel virtual `0x58000000`) | `[ROM]`, `[SCH]`; `0x06000000` probed (no chip) |
| Flash chips | Samsung `00EC/22F8` (bank 0) and `00EC/22FA` (bank 1); bootstrap logs `StartNos: Samsung flashes found`, `128+32 configuration`. Eight 8 KB boot sectors in each chip's top 64 KB; all sectors protected at power-on and opened with the `0x60` / A6 sequence (lock verify at sector+2). Typical erase 0.7 s for a 64 KB sector and 0.2 s for an 8 KB boot sector (14 s maximum); 11.5 us word program with DQ7/DQ6 polling and command-ignore during programming; suspend/resume status | `[ROM]`, `[DS]`, `[DEV]`; erase timing is 0.7 s/0.2 s typical |
| Flash changes | 64 KiB blocks differing from `FLASH.BIN` are stored in `FLASH-CHANGES.BIN`; image offsets `< 0x1000000` map to bank 0, `0x1000000..0x17FFFFF` to bank 1; `--fresh` ignores/keeps nothing | verified first boot and subsequent boots |
| MCU coded area | Low area `0xA000..0x2AD000` decoded with the word-transform tables; header start `0xA000`, end `0x2AD000`, key id `0x11C4`; stock v4.10 MCU MD5 `be87bc4467bc4c53f6de1ee8d80d9285` passes | `--fixture-md5` legacy diagnostic only |
| Main runtime ROM view | `0x50000000..0x51170000`, with `0x5000A000..0x50311000 -> PA 0x50A000..0x811000` remap source | `[ROM]`, verified trees/modules parse and run |
| C: drive first boot | C: LFFS lives in flash bank 1 PA `0x02400000..0x027FFFFF`, erased in service files. A fresh install (erased PMM and C:) writes the native PMM catalogue with AUX start-up reason `0xD4/3 = 105`. ENOS reads the record, EStart's HelperDrv query returns `0x69` through the phone's own code and formats C:, then ENOS marks the record deleted and writes `0xD4/3 = 100`. No firmware PC hook is installed | verified v4.60 fresh install reaches the system UI; with 0.7 s erase timing formatting takes ~10-20 billion cycles (~2-3 minutes phone time) |
| Extra RH-29 registers | `0x15042C` 16-bit companion-bus-area storage `[HYP]`; `0x121000..0x12103C` start-up configuration block (EStart `0x503EF5BC`, 32-bit storage, halfword access); plain-register fallback handles 16-bit accesses to 32-bit storage and 32-bit accesses across adjacent 16-bit registers | discovered from ROM paths |
| On-chip RAM | `[HYP]` 64 KiB at `0x0C000000`; bootstrap runs memory retuning from `0x0C004748` | confirm size on device |
| Memory controller | `0x08000000` registers `+00 +04 +08 +10..+1C` stored; model status words `+0C/+2C/+4C` = `0xBABF77FF/0x001D52FF/0x003D73FF` on RH-29 (`0xBABF6DFF/0x001D4CFF/0x003D6DFF` on NEM-4); `+1C=0x00202112`; `+40` reads 0, `+44` reads/clears, `+50` four 6-bit fields accepted | wait-state effects of all registers not fully decoded |
| Clock / DPLL | Clock-control pair `0x120014/+18` resets to `0x2A118480`; clearing bit 15 (`0x120018`) yields `0x2A110480`. Peripheral bus and timers 0-4 run at CPU clock / (bits 15-19 + 1), 104/3 = 34.67 MHz on QD. MMC bus clock follows clock bits 7-10. CPU DPLL lock delay 11 us, DSP/accessory 24 us | `[DEV]` measured from upstream |
| Interrupt controller / groups | 3 banks of 32 sources at `0x0C120100` (IRQ) and `0x0C1201C0` (FIQ): enable/disable/pending/lowest-pending+1; 7 groups of 16 lines at `0x0C1500xx/0x0C1501xx`; groups 0/1 feed FIQ 26, groups 2-6 feed IRQ 25; group 2 bits 12-14 are ENOS software interrupts (always pending `[HYP]`); source numbering from kernel list (Timer0-5=0-5, DMA0-7=6-13, FlashCopyRdy=14, LCDBuffer=15, MMCDataIdle/Rdy=21/22, MMCCmdIdle/Rdy=23/24, CTSI_IRQ=25, CTSI_FIQ=26, APIIOAbort=27, APIMissAlign=28, GPIO0Low=29...) | `[ROM]`; acknowledge/priorities hypotheses |
| Timers | 6 timers at `0x0C120A00 + 0x20*n`: mode `+04`, served `+08`, prescaler `+0C`, counter `+10`, postscaler `+18`. Timers 0-4 count at the divided peripheral bus clock with prescaler preload; timer 5 counts at 32768 Hz `[DEV]` | timer edge semantics from upstream; verify unusual modes on device |
| LCD controller | QD DCS framing `0x0928` command, `0x0924` parameter, `0x092C`, `0x8924` pixel; panel read command `0x04` returns ID byte `0x29` (also decodes `0x83`); status `0x09` returns `{00, 00, 02, 04, 00}` (`0x00020400`); generic big-endian 2A/2B windows, 36 scan direction, 3A pixel format, 2C write start; RGB565 host framebuffer, RGB565 screenshot and filter decode. Status remains stable ready, stopping lcd.ldd's ~150 ms reset busy-waits | `[ROM]`, `[SM]`, `[DEV]`; exact LCD command timings not exhaustive |
| DMA controller | 7 channels of 16 registers at `0x0C120300 + 0x40*n`; 4 bits/channel at `0x0C120060` set `+64`, clear `+68`; word addresses drop bits 0-1, signed 6-bit address steps, 8/16/32-bit widths with narrow-source burst fills; read identity/width quirks (width field reads ones for reads, device ID `0x1B`); group progress makes long copies interruptible; per-model timing terms (QD read terms 4/18/29 CPU cycles, 10 bus ticks to LCD) and reset config `0x97643200`; DMA reads/flushes coordinate with cache contents | `[DEV]` upstream table; remaining channel combinations not exhaustively tested |
| Keypad | `ekeyb.dll` layout 3: 24 keys on 6x5 D/E matrix, no GENIO rocker. Rows E0..E5 / columns D0..D4 table in `docs/HARDWARE.md`; matrix ghosting follows pressed lines; interrupt 25 via group 2/3; power key on UEM `0x1F` bit 1 | `[ROM]`; key bounce/music key/extra keys not modeled |
| UEM watchdog and power key | 32 s UEM watchdog on register `0x12`, 0 = switch off; power key status `0x1F` bit 1, press/release latches `0x15` bit 9 (W1C), UEM_INT -> group 2 bit 15 -> INTC 25 -> `cbus.dll` -> `ekeyb.dll`; RH-29 bootstrap power-key hold is 2.5 s (`5 * 32768 / 2` ticks, model table) | `[SM]`, `[ROM]`, `[DEV]` hold; verification in `test_model.c` |
| Zocus / ADC / battery | Fixed per-model values: Zocus ID `0x0461`, `0x85=4`, `0x8E=0x8B64`, `0x8F=1359`, `0x95=797`, `0x97=0x6E00` on RH-29 (NEM-4 `0x0442/1437/795/0x7F00`); UEM ADC control `(channel<<1)|1`, 14-channel table with RH-29 BSI 451 / NEM-4 461; BL-6C 1070 mAh metadata. No charging dynamics or sensor physics | `[DEV]` fixed tables |
| Reset / power-off | Software reset restarts, preserving flash, SDRAM, on-chip RAM, card, UEM clock/battery and keys; UEM watchdog zero powers off and blanks screen cleanly | `[HYP]` reset trigger |

## Storage, MMC and ECP

| Item | Current behaviour | Plan / notes |
| --- | --- | --- |
| MMC controller | Registers from `epbus.dll` (`mmc.h`): command `+1C`, argument `+20`, control `+04` (bit 0 start, bits 2-4 response format), status `+18`, responses MSB word first; command 2000 cycles `[HYP]`; DMA card port 8.66 MHz; CSD/OCR/CID; commands 0/1/2/3/7/9/10/12/13/15/16/17/18/24/25; single/multi block reads/writes, byte-addressed up to 2 GB, write protection, 475 us blocks | `[ROM]`, `[DEV]` timing; full MMC conformance not tested on all cards |
| MMC slot / LP3921 "Lester" | Slot power/level shifter follows GENIO 12 (`GENIO_MMC_EN = 0x1000`) from schematic p. 8-10: card is silent until phone drives GENIO 12, power cycles reset it; no dedicated card-detect pin; firmware polls via `hotswapdrv.ldd` + `medmmc.pdd` | `[SCH]`, `[ROM]`; verified hot swap eject/insert notices and FAT re-read |
| Card images | Folder or zip builds a FAT16 card image (32 MB to 2 GB, at least 16 MB spare) via `fatimg.c`; `.aaruf` AaruFormat image loaded via libaaruformat (blocks, CID, CSD, OCR; read-only to host); no card argument = empty slot; folder changes written back only with `--mmc-writable` | FAT16 labels/VFAT long names, 512-byte sectors; zip read-only |
| Runtime attach (F9) | F9 ejects present card; when empty opens dark in-window choice dialog (Aaruf image / Folder / Cancel) then native Windows file/folder picker forced dark. Runtime folders/images limited to 1 GB; invalid/oversized selection shows dark error dialog; folder `--mmc-writable` saves on exit/replacement; compact dialog fits `--lcd-only`/`--lcd-fit` | desktop frontend; headless uses `--card-toggle` |
| ECP card tokens | Reads 16-byte `nc.dat` + white-box AES tables `cwivenc.dat` (Standard_Beta WBAESDecrypt), recovers token and applies it to CID bytes 1-8; ECP card write-protected unless `--mmc-writable`; AaruFormat image bypasses ECP | `[ROM]`/research note; specific known tokens verified |
| SIM UART | 3.25 MHz UART at `0x0C150800`: status `+00` write-1-to-clear bits (0x04 send more, 0x08 sent, 0x10 receive count reached), receive count `+08`, data `+0C`; one char every 12 ETU of 372 clocks; transmit/receive events timed so ENOS's SIM driver stays in step; 16-byte receive FIFO continuation | `[ROM]`, `[SPEC]`; error bits/parity/UEM timer not modeled |
| SIM card | Made-up test card (`simcard.c`): test-network IMSI 001 01, PIN off, 1.8/3 V, GSM 11.11 files; RUN GSM ALGORITHM returns fake values | no real network accepts it |
| Simulated GSM cell | `cell.c` stand-in: ENOS camps on a fake cell, gets system info, registers, sees "EmuTel" provider and full signal bars; no SACCH/calls/SMS | no cellular DSP firmware execution |
| Audio / sound | RH-29 has no ADSP; UPP_WD2 MDI stand-in handles resource `0xF3` (key/beep tones), `0xE8` (DevSound PCM 16 kHz with volume), `0xF0` (simulated cell); mixed 48 kHz to SDL3 or `--wav`; key `5` DTMF 1336+770 Hz and Menu 1760 Hz verified | `[ROM]`, `[SM]`; volume/ring-tone gain approximation; no real DSP code |
| ADSP / C55x legacy | RH-29 hardware has no TMS320DA250/AIC23/ADSP flash. The shared core still contains upstream `adsp.c`/`c55x.c`/`c5509.c` and tests; RH-29 model gates off ADSP power/handshake/GPIO and frontend refuses/ignores ADSP images; `adsp` command refuses RH-29 firmware | retained for code/test compatibility; not part of RH-29 audio path |
| Bluetooth | LRB-4/MBT8016 is a stand-in only: serial bus device 5 / cbus logical 0x25-0x2C, reset/wake/status handling and HCI command-complete answers (plus Nokia test command 0xFC03) so start-up self-tests pass; no radio firmware emulation | `[ROM]`, `[HYP]`; LRB-4 firmware not modeled |
| FM / USB / IR | Not present on RH-29 hardware (no Nectar TEA5767HN, no USB connector/transceiver, no IrDA part, corresponding firmware absent); no devices instantiated | confirmed from parts list/schematics/firmware tree |
| RTC | UEM registers `0x11-0x13` seconds/minutes/hours plus 8-bit day counter from UEM 1; host local time at start and through resets; UEM 4 = 0xC0; first boot time/date setup prompts as a phone does | `[ROM]`, `[HYP]` date fold/day counter wrap; alarm not modeled |
| Frontend / display modes | 640x480 bezel window with `assets/frame.png`; `--lcd-only` 176x208 integer scale; `--lcd-fit` letterbox to fill; F11 fullscreen; F9 card dialog; `--scale`, `--wav`, `--screenshot`, `--press`, `--card-toggle`; SDL3 audio + input | window scaling/pacing follows host clock; no GDB/modem/Bluetooth passthrough |

## Not modelled

- LRB-4/MBT8016 Bluetooth radio firmware (stand-in responds to start-up
  tests and reports shared LRB-2/LRB-4 HCI version values only).
- Vibration, backlight, charger/charging dynamics, battery voltage curve,
  full Zocus sensor physics.
- Cache lockdown (cache contents and write-back are modelled; replacement
  is round-robin `[HYP]`).
- Full cellular DSP or separate ADSP for RH-29 (there is no separate ADSP
  hardware on RH-29).
- FM radio, USB and infrared (absent devices on RH-29).
- NEM-4-specific module-CPU firmware, GDB server, host Bluetooth
  passthrough, GSM modem integration and NEM-4 release tooling are not part
  of this RH-29 emulator.

## Verification summary

- `ngcore-tests`: 630 checks, 0 failures (CPU/MMU, 400-program random
  JIT/interpreter lockstep, IMEI, MMC/CID, MMC controller, Nokia firmware
  decoding, flash program/erase/protection, SIM, C55x/C5509, tone, cell,
  RH-29 model/register/clock/DMA/ADC/panel/Zocus tests).
- `ngfront-tests`: 40 checks, 0 failures (input mapping, keymap save/load).
- Stock RH-29 v4.10 (`RH2941.0C1 + RH2941.026`) and v4.60
  (`RH2946.0C1 + RH2946.0S5`) installs reach the setup/home UI; a fresh
  v4.60 install formats C: natively from the PMM first-boot record and
  reaches the system UI. Rebuilt edited pairs pass the guest MCU MD5 gate.
- JIT and interpreter runs of the v4.60 boot to 4,000,000,000 cycles are
  pixel-identical with the same PC and cycle; the JIT run was about 2.1x
  faster on that workload.
- Scripted-key probe: time/date setup accepts softkeys; Menu opens the app
  grid; Contacts opens and responds; MMC folder/zip/AaruFormat cards and
  F9 hot attach/eject work; Asphalt Urban GT boots and races.
