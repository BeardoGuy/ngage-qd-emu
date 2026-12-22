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
| Display | GD82 colour panel, 176 x 208, 18-pin UI connector, 4 white LEDs; driven by the D-series-compatible 3A/36/2A/2B/2C command set, panel ID read command 0x04 returns high byte 0x83 -> 12-bit/4K mode 4 (`lcd.ldd`) | MD-TFD 176 x 208 | `[SM]`, `[ROM]`, existing LCD notes |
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
* C: (LFFS) lives in the 8 MiB chip at PA `0x02400000..0x027FFFFF`; first
  boot formatting stand-in unchanged (HelperDrv result `0x69`).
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
  Service files leave it erased. EStart's mount-failure path queries
  HelperDrv and formats C: only when its result is `0x69` (v4.10 check at
  `0x503E9BCE`, v4.60 at `0x503E9D86`). While C: is erased and the expected
  `cmp r0,#0x69` instruction is present, `machine.c` supplies Result
  `0x69` (`[HYP]`) so the phone's own format helper creates LFFS on first
  boot.
* Additional model registers: `0x15042C` (16-bit companion-bus-area config
  storage, `[HYP]`); `0x121000..0x12103C` start-up configuration block
  (EStart table at `0x503EF5BC`, 32-bit storage with 16-bit halfword
  access); plain-register fallback supports 16-bit accesses to 32-bit
  storage registers and 32-bit accesses across adjacent 16-bit registers.

## LCD controller and panel protocol

`lcd.ldd` uses the same D-series-compatible 3A/36/2A/2B/2C init as the
classic N-Gage but frames traffic differently on RH-29:

* Command words have `+00 = 0x0928xxxx`, parameter words
  `+00 = 0x0924xxxx`, and pixel words `0x8924xxxx`.
* Panel ID command `0x04` (configuration `0x07840003`) returns the four
  bytes `{0x00, 0x83, 0x00, 0x00}`. High byte `0x83` selects 12-bit/4K
  mode 4.
* Status command `0x09` returns five bytes `{00, 00, 02, 04, 00}`; the
  driver drops the first and assembles `0x00020400`. A missing `0x20400`
  or out-of-range bits trigger the driver's panel-change reset and two
  100 ms busy-wait bursts (`0x5031DFA0`, ~22 M cycles each). Returning the
  correct status avoids periodic display resets.
* Window register words use the driver's nibble-swapped reversed
  coordinates:
  * `rev(word) = ((word >> 8) & 0xF) | (((word >> 16) & 0xF) << 4)`
  * `0x2A` columns: `x0 = (0xAF - (word1 & 0xFF)) & 0xFF`,
    `x1 = (0xAF - rev(word0)) & 0xFF`
  * `0x2B` pages: `y0 = (0xCF - (word1 & 0xFF)) & 0xFF`,
    `y_end = (0xCF - rev(word0)) & 0xFF` (rows `y0..y_end-1`)
  * `0x2C` restarts pixel writes at the window top left.
* The panel is 176x208, 12-bit colour; two 4:4:4 pixels are packed per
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
  RH-29 holds the key for 5 s (`5 * 32768` ticks, model-dependent) before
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
  value model: chip ID `0x0442`, `0x85=4`, `0x8E=0x8B64`, `0x8F=1437`,
  `0x95=795`, `0x97=0x7F00` (`[HYP]`/fixed values; no full sensor physics).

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
| MMC | Full MMC controller/card model from upstream: CMD0/1/2/3/7/9/10/12/13/15/16/17/18/24/25, CSD/OCR/CID, byte-addressed up to 2 GB, write protection, single/multi block reads/writes, DMA card port at 8.66 MHz, 2000-cycle commands, 475 us blocks; card image built as FAT16 from a folder/zip/AaruFormat; slot power/level shifter follows GENIO 12; hot swap via F9 or `--card-toggle CYCLE`; F9 ejects a present card, and when the slot is empty opens a dark-themed in-window choice dialog then a forced-dark Windows file/folder picker to attach an AaruFormat image or folder (up to 1 GB, validated by `cardslot.c`); no card argument boots with an empty slot; core APIs `ng_machine_card_eject/insert/toggle` |
| Flash | Two chips (16 MiB + 8 MiB), absent 0x04000000 probe; 11.5 us word program with status polling, 0.4 s sector erase with suspend/resume |
| Display | RH-29 command/parameter/pixel framing (0x0928/0x0924/0x8924), panel ID 0x04 = 83, status 0x09 = `0x00020400` (five bytes `{00, 00, 02, 04, 00}`), nibble-swapped reversed 2A/2B windows and 2C writes; the ready status stops lcd.ldd's ~150 ms panel-change reset (two 100 ms kernel busy-waits); frontend `--lcd-only` (176x208 integer scale) and `--lcd-fit` (letterboxed to fill) modes; the F9 card dialog has a compact layout that fits the LCD-only view |
| CPU idle | ENOS's INTC polling loop (`0x514B0858` v4.10, `0x514B0868` v4.60) is recognised at machine init as `idle_pc` and fast-forwarded like WFI while no IRQ/FIQ is pending; the GUI title stays at 99-100% at the idle screen with low host CPU |
| CPU interpreter | Upstream table decoder (arm_handler[4096] with specialised data-processing copies), 32 specialised Thumb decoders, ready_max load-interlock short-circuit, targeted TLB/CP15 fast-page invalidation, TLB hint, and an extended straight-line ARM/Thumb fast loop (conditional DP, LDR/STR/B/BL/BX, plus out-of-line MUL/LDM/STM/halfword/register-offset helpers); PGO build reaches 100% emulation speed on boot animation and Asphalt gameplay (see RH29_EMU_NOTES.md) |
| CPU/memory timing | Ported upstream cache/write-buffer/peripheral-bus timing model: 16 KB I / 8 KB D 2-way 16-byte-line tags, 16-entry write buffer, SDRAM row tracking, SDRAM 13-cycle uncached / 20+8 fill, flash 46/67 I-fill, flash 23/8 uncached, peripheral bus 26 MHz ticks (on-chip RAM 8/6, regs 7, chip rev 10, slow 12, ports 7, memctl 4); CP15 c7 maintenance timing via `arm_cache_op`; page-walk cost via `arm_walk_cost`. Caches hold no data (no stale reads/SMC delay) |
| UEM / sensors | 32 s UEM watchdog with 0 switch-off; power key (status 0x1F bit 1, interrupt status 0x15 bit 9 on press and release -> group 2 bit 15 -> INTC source 25 -> ekeyb); Zocus ID 0x0442, 0x85=4, 0x8E=0x8B64, 0x8F=1437, 0x95=795, 0x97=0x7F00; UEM write-only registers 0x0B/0x0D/0x0F/0x10 read 0 |
| Reset | Software reset restarts the machine, preserving flash, SDRAM, on-chip RAM, card, UEM clock/battery and keys |
| Not modelled | LRB-4/MBT8016 Bluetooth module firmware (stand-in only), FM/USB/IR are absent devices, vibration/backlight, charger/charging dynamics, full Zocus sensor physics, cache data/stale reads and lockdown (cache timing is modelled; cache contents are not) |
