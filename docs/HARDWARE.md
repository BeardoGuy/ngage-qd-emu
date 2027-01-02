# Hardware facts and emulator model: Nokia N-Gage QD (RH-29)

From the Nokia N-Gage QD (RH-29, `WD2` / `STARLIGHT`) service manual and
schematics in `RH29-N-Gage-QD-service-manual/` (Issue 1 05/2004), the
`RH29/N-Gage QD-Hardware schematics.pdf` set, the RH-29 parts list, the
RH-29 v4.10/v4.60 firmware trees, and the supplied RH-29 research handoff.
Provenance tags: `[SM]` service manual, `[SCH]` schematic, `[PL]` parts
list, `[ROM]` firmware tree, `[DS]` component data sheet, `[DEV]` measured
on a phone or inherited from the calibrated upstream N-Gage timing/model
work, `[HYP]` emulator hypothesis.

## Chips and peripherals

| Part | RH-29 (N-Gage QD) | NEM-4 (N-Gage) for comparison | Source |
| --- | --- | --- | --- |
| Engine ASIC D100 | `UPP_WD2-V3.2E` (4377007). Contains the ARM MCU, cellular DSP and digital control logic | `UPP_WD2-V2.4`/`V2.5` | `[PL]`, `[SM]` |
| UEM D190 | `UEMK 4.4` (4370825): power management, charging, RTC, 32 kHz clock, watchdog, SIM, audio ADC/DAC (`MICDATA`/`EARDATA`) | same family | `[PL]`, `[SM]`, `[SCH]` |
| SDRAM D310 | 128 Mbit, 8M x 16 (16 MB), 1.8 V, 16-bit data, 14 address lines, 104 MHz | 128 Mbit 8M x 16 | `[PL]`, `[SM]`, `[SCH]` p. 8-8 |
| Flash D311 | 128 Mbit, 8M x 16 (16 MB), burst multiplexed, 104/3 MHz | (NEM-4 has three 64 Mbit parts) | `[PL]`, `[SM]`, `[SCH]` p. 8-8 |
| Flash D312 | 64 Mbit, 4M x 16 (8 MB), burst multiplexed, 104/3 MHz | | `[PL]`, `[SM]`, `[SCH]` p. 8-8 |
| Third flash chip | **None fitted**. PA `0x04000000` is only a bootstrap probe; no package/part exists | D313 64 Mbit at PA `0x04000000` | `[PL]`, `[SCH]`, `[ROM]` |
| Audio DSP | **None**. No TMS320DA250, no AIC23 codec, no ADSP flash | D550 TMS320DA250 C55x ADSP + D551 M28W160BT flash + TLV320AIC23B codec | `[PL]`, `[SCH]`, `[ROM]` |
| Audio path | UPP_WD2 internal DSP -> `MICDATA`/`EARDATA` digital audio -> UEM ADC/DAC -> earpiece, headset jack and "boomer" MALT speaker amplifier (LM4880TLX); one microphone; ring tones from the same UPP_WD2/UEM path | ADSP + codec + Nectar FM mixer | `[SM]` "RH-29 audio concept", `[SCH]` p. 8-7 |
| FM radio | **No FM receiver** (no Nectar TEA5767HN, no varactor tuning parts) | N500 TEA5767HN Nectar + V500/V501 BB202 | `[PL]`, `[SCH]`, `[ROM]` |
| USB | **No USB connector or USB transceiver/detect** | X550 mini-B USB + EMIF02-USB02 | `[PL]`, `[SCH]`, `[SM]` |
| Infrared | **No IrDA transceiver fitted** (the UPP die has IrDA pins, but the board has no optical part) | NEM-4 has IrDA support in its platform | `[PL]`, `[SCH]` p. 8-3 |
| Bluetooth | N430 `LRB-4` / `BT102_X` module (437F027) with **MBT8016** (D560), 26 MHz + 32 kHz clocks, own watchdog | LRB-2 module with Infineon PMB4626 + M28R400CB flash | `[PL]`, `[SCH]` p. 8-13 |
| MMC | 3-wire interface: `CLK`, `CMD`, `DAT0` only, 8.66 MHz (26/3 MHz); N470 `LP3921` ("Lester") level shifter + 2.85 V `VMMC` regulator; R473 `EMIF04-MMC02F2` EMC ASIP; connector X471 `C7S-1303` D-type. No dedicated card-detect pin is wired: firmware polls the card and handles hot insertion/removal via `hotswapdrv.ldd` + `medmmc.pdd` | 3-wire MMC shared with ADSP; level shifter + regulator | `[SM]` "MMC interface", `[SCH]` p. 8-10, `[ROM]` |
| Display | GD82 colour panel, 176 x 208, 18-pin UI connector, 4 white LEDs, 65536 colours (RGB565, 5:6:5); DCS-like 11/29/2A/2B/2C/36/3A/04/09 command set, panel ID 0x04 byte 1 = `0x29` on the QD (`lcd.ldd` also decodes `0x83`) | MD-TFD 176 x 208 (4096 colours) | `[SM]`, `[ROM]`, `[DEV]` |
| Keypad | 20-pin keymat on UPP_WD2 GPIO; QD `ekeyb.dll` layout 3 uses only the 6 x 5 D/E matrix (no GENIO rocker, no music/FM keys) | NEM-4 rocker on GENIO 1/2/10/11/13 + music key GENIO 28 | `[SM]`, `[ROM]` |
| Sensors/misc | Current sensor N380 `LM3820` ("Zocus"-class) on CBus, 3.3 mOhm track sense resistor; vibrator I016 (6800063); BL6-C battery; ACP-8/ACP-12 charger | Zocus + charging | `[PL]`, `[SM]`, `[SCH]` p. 8-12 |

## Clocking, memory and power

* 26 MHz VCXO system clock; ARM MCU up to 104 MHz, DSP up to 117 MHz, three
  DPLLs (MCU, DSP, accessory); SDRAM at 104 MHz; MMC at 8.66 MHz; SIM at
  3.25 MHz; 32.768 kHz sleep clock from UEM to UPP_WD2, Bluetooth and Zocus
  `[SM]`.
* Flash physical map: 16 MiB chip at PA `0x00000000`, 8 MiB chip at PA
  `0x02000000`, no chip at `0x04000000`; 16 MiB SDRAM at PA `0x0A000000`.
  Firmware identifies the parts as Samsung (flash IDs `00EC/22F8` and
  `00EC/22FA`) and logs `StartNos: Samsung flashes found`, `128+32
  configuration` `[ROM]`.
* C: (LFFS) lives in the 8 MiB chip at PA `0x02400000..0x027FFFFF`. A fresh
  install gets the native PMM first-boot record `0xD4/3 = 105`; ENOS reads
  it and EStart/HelperDrv formats C: itself (no firmware hook), then ENOS
  writes 100 back. With the real 0.7 s sector-erase time this takes about
  10-20 billion cycles (~2-3 minutes of phone time).
* UEM has three watchdogs `[SM]`: power-on/power-down watchdog (32 s from
  reset, cannot be disabled, register-set; a zero time switches off at
  once), security watchdog, and power-key watchdog; UPP_WD2 has a soft
  watchdog. The emulator models the 32 s UEM watchdog on register 0x12.
* Power key `[SM]`, `[ROM]`: UEM CBUS device 1 register `0x1F` bit 1 is the
  key status; a press or release latches bit 9 (`0x0200`) of the UEM
  interrupt status register (device 1 register `0x15`, write-1-to-clear)
  and asserts UEM_INT. UEM_INT reaches UPP_WD2 as second-level interrupt
  group 2 bit 15 (`+150100` pending, `+150012` enable; groups 2-6 drive
  INTC source 25). `cbus.dll`'s IrqCTSI_IRQ handler dispatches register
  `0x15` bits; flat interrupt 6 (`0x0200`) is `ekeyb.dll`'s power-key
  handler, which reads register `0x1F` bit 1 and sends the Symbian key
  event. Software then switches off through the UEM watchdog register
  `0x12` = 0.

## Firmware package differences (v4.10 tree vs NEM-4 v4.03 tree)

Files present only in the RH-29 v4.10 ROM tree `[ROM]`:

* `System/Libs/hotswapdrv.ldd` - hot-swap MMC media-change driver.

Files in the NEM-4 tree but **absent** from RH-29 (matching the missing
hardware):

* `System/Libs/adsp.dll`, `adspctrl.ldd`, `System/Programs/adspserver.exe`,
  `AudioServer.exe`, `MusicPlayerEngine.dll`, `MusicPlayerView.dll`,
  `CRadioEngine.dll`, `IrCOMM.csy`, `IrTranp.dll`.

`adspctrl.ldd`, `adspserver.exe` and the ADSP flash image are therefore not
part of the RH-29 system, and the RH-29 emulator must not require or run
them.

## MMC hot swap observed behaviour

1. On reset/normal probe the firmware clears GENIO bits 12 and 15, then
   sets **GENIO 12** (`GENIO_MMC_EN = 0x1000`), turning on N470's EN1
   (level shifter + VMMC regulator) `[SCH]`, `[ROM]`.
2. With no card, it sends CMD0, CMD1, CMD2 and gets time-outs, then powers
   the slot down (clears bits 12/15) and retries periodically.
3. With a card in the slot, CMD1/CMD2/CMD3/CMD9/CMD13/CMD7/CMD16 answer,
   then CMD17/CMD18 block reads with CMD12 stop commands read the FAT16
   boot sector, FAT and root directory.
4. Removing the card during a run makes the next commands time out; the
   firmware powers the slot down/up and polls. Inserting a card is
   detected by polling and the UI shows *"Memory card inserted. Select
   'Remove mem. card' from pow. key menu before removing it."*; the card
   is re-initialised from the idle state and the FAT is read again.
5. `hotswapdrv.ldd` provides the Symbian media-change notification; the
   emulated phone produced the same inserted-card notice in a headless
   scripted eject/insert run.

## Firmware image, coded MCU area and runtime ROM view

* The RH-29 service MCU stores its low area `0xA000..0x2AD000` coded; the
  ROM header at `0x174` gives start `0xA000`, end `0x2AD000` and key id
  `0x11C4`. v4.10 and v4.60 use different key0/key1 words but the same
  word-transform tables. Applying the transform over `0xA000..0x2AD000` to
  the stock v4.10 pair produces the stored MCU MD5
  `be87bc4467bc4c53f6de1ee8d80d9285` exactly. `ng_fw_decode()` decodes
  this area for both models; the old `--fixture-md5` bypass is diagnostic
  only.
* The installed image is two flash banks: 16 MiB at PA `0x00000000`
  (image `0x000000..0xFFFFFF`) and 8 MiB at PA `0x02000000` (image
  `0x1000000..0x17FFFFF`). The absent third bank at PA `0x04000000` is
  mapped as erased/open-bus so the bootstrap probes succeed.
* Flash model IDs are Samsung `00EC/22F8` (bank 0) and `00EC/22FA`
  (bank 1); the firmware logs `StartNos: Samsung flashes found`,
  `128+32 configuration`.
* The runtime ROM view maps `0x50000000..0x51170000`; the source range
  `0x5000A000..0x50311000` remaps to PA `0x50A000..0x811000` (main trees
  and modules parse and run from this view).
* `FLASH-CHANGES.BIN` keeps 64 KiB blocks that differ from the installed
  flash. `flash_block_contents()` maps image offsets `< 0x1000000` to the
  16 MiB bank 0 and `0x1000000..0x17FFFFF` to the 8 MiB bank 1, so C: and
  settings writes survive a restart without overwriting firmware bytes.

## C: drive first boot and post-format registers

* The C: LFFS partition is in bank 1 at PA `0x02400000..0x027FFFFF`.
  Service files leave C: and the PMM catalogue erased. On a fresh install
  `machine.c` writes only the PMM catalogue with AUX start-up reason
  `0xD4/3 = 105` (`[HYP]`/native layout); ENOS reads the record itself,
  EStart's HelperDrv query returns `0x69` from the phone's own code path and
  formats C:. ENOS then marks the record deleted and writes `0xD4/3 = 100`.
  No firmware PC hook is installed. A PMM that already exists is never
  touched; the earlier HelperDrv/PC stand-in has been removed.
* Additional model registers: `0x15042C` (16-bit companion-bus-area config
  storage, `[HYP]`); `0x121000..0x12103C` start-up configuration block
  (EStart table at `0x503EF5BC`, 32-bit storage with 16-bit halfword
  access); plain-register fallback supports 16-bit accesses to 32-bit
  storage registers and 32-bit accesses across adjacent 16-bit registers.

## RH-29-specific hardware facts (clock, flash, DMA, ADC)

* **Clock control pair.** `0x120014/+18` resets to `0x2A118480` (the QD
  clears bit 15 to `0x2A110480`). The peripheral bus and timers 0-4 run at
  CPU clock / (bits 15-19 + 1): 104/3 = 34.67 MHz on the QD. The MMC clock
  follows control bits 7-10. CPU DPLL lock takes 11 us and the DSP/accessory
  DPLLs 24 us.
* **Flash geometry and timing.** Bank 0 is a 16 MiB Samsung with 1 MiB banks;
  bank 1 is 8 MiB with 512 KiB banks. Each has eight 8 KB boot sectors in
  its top 64 KB; every sector is protected at power-on and opened with the
  `0x60` / A6 sequence. Typical erase is 0.7 s for a 64 KB sector and 0.2 s
  for an 8 KB boot sector (14 s maximum); word program is 11.5 us. Cache
  line fills from QD flash are 43 cycles (D) / 64 cycles (I); uncached reads
  are 27 cycles (word) / 24 cycles (byte or halfword).
* **DMA.** The QD controller masks address bits 0-1, uses signed 6-bit
  address steps, supports 8/16/32-bit widths with narrow-source burst fills,
  and has per-model read/write/flash timing terms (QD read terms 4/18/29
  CPU cycles, 10 bus ticks to the LCD). Sparse group progress updates make
  long copies interruptible.
* **ADC and battery.** The UEM ADC control field is `(channel << 1) | 1` on
  `0x39`; the 10-bit result is read from `0x3A`. `model.c` holds the
  14-channel values (QD BSI channel 6 = 451; NEM-4 BSI channel 6 = 461) and
  battery metadata (BL-6C 1070 mAh on QD, BL-5C 1020 mAh on NEM-4).
* **Other QD reset/idle values.** Chip revision `0x1081` at `0x0C14B000`
  (NEM-4 `0x0082`), GENIO idle `0x3450`/`0x021E`, pin functions `0x0A00`,
  GPIO ID/set-clear read quirks, memory-controller status words `+0C/+2C/+4C
  = 0xBABF77FF/0x001D52FF/0x003D73FF`, and Zocus `0x0461` / `0x6E00` /
  reference 1359 / sample 797.

## LCD controller and panel protocol

`lcd.ldd` uses the same D-series-compatible 3A/36/2A/2B/2C init as the
classic N-Gage but frames traffic differently on RH-29:

* Command words have `+00 = 0x0928xxxx`, parameter words
  `+00 = 0x0924xxxx`, and pixel words `0x8924xxxx`.
* Panel ID command `0x04` returns the QD panel ID byte `0x29` (four bytes
  `{0x00, 0x29, 0x00, 0x00}`) and the driver also decodes `0x83`; either
  selects the QD colour path. The panel is RGB565 (5:6:5, 65536 colours),
  and the host framebuffer, screenshot path and CPU filters all decode
  RGB565 on RH-29 (XRGB4444 on NEM-4).
* Status command `0x09` returns five bytes `{00, 00, 02, 04, 00}`; the
  driver drops the first and assembles `0x00020400`. A missing `0x20400`
  or out-of-range bits trigger the driver's panel-change reset and two
  100 ms busy-wait bursts (`0x5031DFA0`, ~22 M cycles each). Returning the
  correct status avoids periodic display resets.
* Generic DCS command handling: `0x2A`/`0x2B` set the big-endian column and
  page windows (with the QD's legacy nibble-swapped reversed-coordinate
  decode also accepted), `0x36` sets MADCTL scan directions, `0x3A` selects
  the pixel format, and `0x2C` restarts pixel writes at the window top
  left. Status `0x09` remains a stable ready value `0x00020400`.
* The panel is 176x208, RGB565; two 16-bit pixels are packed per host write
  word, low half first. The frontend supports 640x480 bezel mode,
  `--lcd-only` (176x208 integer-scaled) and `--lcd-fit` (letterboxed to
  fill).

## Keypad: ekeyb layout 3 (all keys on the D/E matrix)

RH-29 `ekeyb.dll` uses layout 3: all 24 keys sit on the 6x5 D/E matrix and
there is no GENIO rocker. Rows E0..E5, columns D0..D4:

| Row | D0 | D1 | D2 | D3 | D4 |
|---|---|---|---|---|---|
| E0 | Up | Left | Right softkey | Clear | Menu |
| E1 | Down | Right | End | Edit | Select (centre) |
| E2 | Left softkey | - | `1` | `6` | `8` |
| E3 | Send | - | `5` | `7` | `#` |
| E4 | - | - | `9` | `0` | `3` |
| E5 | - | - | `*` | `2` | `4` |

`asic.c` uses `kp_matrix_rh29` and disables the GENIO rocker inputs when
the model is RH-29 (`ng_asic_set_model()` from `machine.c`). The frontend
maps WASD/arrows, Space/Return/Enter, Q/E/F1/F2, F3/F4, Tab/Backspace/
Shift, F12 and the number row/numpad onto these keys.

## Power key, UEM and watchdog

* The bootstrap reads UEM register `0x3F` (status); bit 1 is the power key
  held from power-on. With the valid RH-29 panel ID, the bootstrap's
  longer LCD initialisation reaches the power-on check at `0x3090` after
  about 198 M cycles (~1.9 s); the original 1.5 s window has expired, so
  RH-29 holds the key for 2.5 s (`5 * 32768 / 2` ticks, per-model) before
  releasing it.
* UEM register `0x1F` bit 1 is the power-key status; press and release
  latch bit 9 (`0x0200`) of interrupt status register `0x15` (write-1-to-
  clear), assert UEM_INT, and reach UPP_WD2 as interrupt group 2 bit 15
  (`+150100` pending, `+150012` enable; groups 2-6 drive INTC source 25).
  `cbus.dll` dispatches flat interrupt 6 (`0x0200`) to `ekeyb.dll`'s
  power-key handler. A short press opens the power menu (Remove mem. card
  / Switch off! / profiles).
* UEM register `0x12` is the 32-second power-on/power-down watchdog; a
  write of 0 switches the phone off immediately. The emulator models the
  watchdog, software reset (preserving flash, SDRAM, on-chip RAM, card,
  UEM clock/battery and keys) and clean power-off.
* UEM write-only registers `0x0B/0x0D/0x0F/0x10` read back 0.
* Zocus current sensor (CBus device 4, registers 0x80-0x9F) is a fixed
  model-value sensor: on RH-29 chip ID `0x0461`, `0x85=4`, `0x8E=0x8B64`,
  `0x8F=1359`, `0x95=797`, `0x97=0x6E00` (NEM-4: `0x0442`, `1437`, `795`,
  `0x7F00`); no full sensor physics.

## Audio path (RH-29)

RH-29 has no TMS320DA250 ADSP, no AIC23 codec and no ADSP flash. Sound
comes from the UPP_WD2 internal DSP through the MDI mailboxes to the UEM
audio DAC (`MICDATA`/`EARDATA`). The emulator supplies stand-in handlers
for PhoNet resource `0xF3` key/beep tones, resource `0xE8` DevSound PCM
(16 kHz with volume) and resource `0xF0` simulated GSM cell, mixed to
48 kHz for SDL audio or `--wav` recording. The ADSP/ADSPComm/GPIO
handshake paths are gated off in the RH-29 model and the installer
ignores/removes `ADSP.USB`.

## Firmware tree differences

Files present only in the RH-29 v4.10 ROM tree `[ROM]`:

* `System/Libs/hotswapdrv.ldd` - hot-swap MMC media-change driver.

Files in the NEM-4 tree but **absent** from RH-29 (matching missing
hardware): `System/Libs/adsp.dll`, `adspctrl.ldd`,
`System/Programs/adspserver.exe`, `AudioServer.exe`, `MusicPlayerEngine.dll`,
`MusicPlayerView.dll`, `CRadioEngine.dll`, `IrCOMM.csy`, `IrTranp.dll`.

## Emulator model summary (RH-29 profile)

| Area | Model |
| --- | --- |
| ADSP / audio DSP | Completely gated off for RH-29: `adsp_power`, `adsp_advance`, `adsp_take_byte`, GPIO0/1 handshake and GPIO9 running level are inert; UEM 0x10 reads 0; frontend ignores/removes `ADSP.USB` and refuses `adsp` for RH-29 firmware |
| Sound | UPP_WD2 cellular DSP stand-in on MDI mailboxes: resource 0xF3 key/beep tones, resource 0xE8 DevSound PCM stream (16000 Hz, volume), resource 0xF0 simulated GSM cell; mixed/output at 48 kHz to SDL audio or `--wav`; this is the RH-29 audio path (UPP_WD2 DSP -> UEM DAC) |
| MMC | Full MMC controller/card model from upstream: CMD0/1/2/3/7/9/10/12/13/15/16/17/18/24/25, CSD/OCR/CID, byte-addressed up to 2 GB, write protection, single/multi block reads/writes, DMA card port, CSD/OCR timing, hot swap via F9 or `--card-toggle CYCLE`; card image built as FAT16 from a folder/zip/AaruFormat; slot power/level shifter follows GENIO 12; F9 ejects a present card, and when the slot is empty opens a dark-themed in-window choice dialog then a forced-dark Windows file/folder picker to attach an AaruFormat image or folder (up to 1 GB, validated by `cardslot.c`); no card argument boots with an empty slot; core APIs `ng_machine_card_eject/insert/toggle` |
| Flash | Two chips (16 MiB with 1 MiB banks + 8 MiB with 512 KiB banks), absent 0x04000000 probe; 8 KB boot sectors in the top 64 KB; 0.7 s / 0.2 s typical sector erase (14 s max); 11.5 us word program with status polling; power-on sector protection with the 0x60/A6 open-protect sequence and lock verify; per-model line fills (RH-29 43/64, NEM-4 46/67) and uncached reads (RH-29 27/24, NEM-4 23/8) |
| Display | RH-29 DCS framing (0x0928 command / 0x0924 parameter / 0x092C / 0x8924 pixel), panel ID 0x04 = `0x29` (also `0x83`), RGB565 host framebuffer with RGB565 screenshots and filter decode, generic big-endian 2A/2B windows, 36 scan directions, 3A pixel format, status 0x09 = `0x00020400`; frontend `--lcd-only` (176x208 integer scale) and `--lcd-fit` (letterboxed to fill) modes; the F9 card dialog has a compact layout that fits the LCD-only view |
| CPU idle | ENOS's INTC polling loop (`0x514B0858` v4.10, `0x514B0868` v4.60) is recognised at machine init as `idle_pc` and fast-forwarded like WFI while no IRQ/FIQ is pending; the GUI title stays at 99-100% at the idle screen with low host CPU |
| CPU engines | **x86-64/AArch64 JIT by default** (`arm_block.c` front end caches decoded/timed blocks per I-cache line; `arm_jit_x64.c`/`arm_jit_a64.c` emit host code with inline cache-hit paths and interpreter fallback handlers; matches the interpreter cycle-for-cycle, verified by `test_jit.c` random lockstep); `--interpreter` selects the table-based interpreter (`arm_handler[4096]`, 32 specialised Thumb decoders, fast pages) |
| CPU/memory timing | ARM915T timing from upstream measured `[DEV]` values: MUL/MULL early termination, LDM/STM base/writeback/latency rules, MRS/MSR/MRC/MCR timing, branch/refill costs. 16 KB I / 8 KB D 2-way 16-byte-line caches hold real line contents (write-back, clean/invalidate, SMC two-instruction prefetch-ahead, DMA coherency); 16-entry write buffer, SDRAM row tracking, SDRAM 13-cycle uncached / 20+8 fill; model flash fills and uncached costs; peripheral-bus ticks = CPU clock / (bits 15-19 of 0x120014/+18 + 1), QD reset pair `0x2A118480` (104/3 bus); CP15 c7 writebacks, TLB victim cycle counting after entry 63, page-walk cost `T_WALK_PAGE`, DPLL lock delay 11/24 us |
| Registers / DMA / ADC | Per-model table `model.c`: RH-29 chip rev `0x1081`, GENIO `0x3450`/`0x021E`, pin functions `0x0A00`, GPIO ID/read quirks, memory-controller status `+0C/+2C/+4C`; DMA with masked word addresses, signed 6-bit steps, 8/16/32-bit widths, narrow-source bursts and measured per-model timings; UEM ADC table with 14 channels (RH-29 BSI 451, NEM-4 461), BL-6C 1070 mAh metadata |
| UEM / sensors | 32 s UEM watchdog with 0 switch-off; power key (status 0x1F bit 1, interrupt status 0x15 bit 9 on press and release -> group 2 bit 15 -> INTC source 25 -> ekeyb), 2.5 s RH-29 bootstrap hold; Zocus fixed values per model (`0x0461`/`0x6E00`/1359/797 on RH-29; `0x0442`/`0x7F00`/1437/795 on NEM-4), `0x85=4`, `0x8E=0x8B64`; UEM write-only registers 0x0B/0x0D/0x0F/0x10 read 0 |
| First boot / PMM | Fresh install (erased PMM and C:) writes the native PMM catalogue with AUX start-up reason `0xD4/3 = 105`; ENOS reads it, EStart/HelperDrv formats C: natively, then ENOS writes 100 back. No firmware PC hook. Host time sync still appends the calendar records. C: format takes ~10-20 billion cycles under real 0.7 s erase timing |
| Boot media | LRB-4 HCI stand-in reports the shared LRB-2/LRB-4 firmware values (version 01 0001 01 0001 0248, features BF 28 21, four 512-byte ACL buffers) |
| Reset | Software reset restarts the machine, preserving flash, SDRAM, on-chip RAM, card, UEM clock/battery and keys |
| Not modelled | Full LRB-4/MBT8016 Bluetooth module CPU firmware (stand-in only), FM/USB/IR are absent devices, vibration/backlight, charger/charging dynamics, full Zocus sensor physics, battery voltage curve, cache lockdown (replacement is round-robin `[HYP]`) |
