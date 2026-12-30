# RH-29 firmware compatibility

This page lists every RH-29 firmware package tested in N-GAGE-QD-emu and
confirmed to install and boot. All combinations below were installed into
fresh data directories, checked against their stored MCU/PPM MD5 verifiers,
and booted through first-boot `C:` formatting. A representative build from
each firmware family was run to the Time setup screen; every language-pack
variant was checked for installation, checksum verification and early boot.

## Tested working firmware chart

| Package | Firmware files | Language / region | Tested variants | Installs & verifies | Boots to Time setup |
|---|---|---|---|---|---|
| **v3.15** | `RH2931.5C1` MCU + one `RH2931.5xx` PPM | Europe / Middle East / Africa | All 24 PPM variants present: `502`, `504`, `507`, `508`, `509`, `511`-`528`, `566` | Yes, all 24 | Yes (`RH2931.508` verified to Time setup) |
| **v4.00 APAC** | `RH2940.0C1` MCU + one `RH2940.xxx` PPM | Asia-Pacific | All 10 PPM variants: `032`, `033`, `067`, `069`, `070`, `072`, `079`, `080`, `086`, `0B6` | Yes, all 10 | Yes (`RH2940.067` verified to Time setup) |
| **v4.00 Chinese combined** | `RH2940.0C2` | Taiwan (combined MCU+PPM single file) | `0C2` | Yes | Yes, Chinese Time setup |
| **v4.00 Chinese combined** | `RH2940.0C3` | Hong Kong Chinese (combined MCU+PPM single file) | `0C3` | Yes | Yes, Chinese Time setup |
| **v4.00 Chinese combined** | `RH2940.0C4` | Singapore Chinese (combined MCU+PPM single file) | `0C4` | Yes | Yes, Chinese Time setup |
| **d2.35 prototype** | `RH29D235.0C1` MCU + `RH29D235.002` PPM | Developer prototype B | One package | Yes | Yes |
| **v4.10** | `RH2941.0C1` MCU + `RH2941.026` PPM | Retail | One package | Yes | Yes |
| **v4.60** | `RH2946.0C1` MCU + `RH2946.0S5` PPM | Retail | One package | Yes | Yes |
| **v5.00** | `RH2950.0C9` | China (combined MCU+PPM single file) | One file | Yes | Yes, Chinese Time setup |

`Compare/RH2940.0C1` is byte-identical to the APAC `RH2940.0C1` MCU and
works with the same v4.00 language packs.

## Developer and prototype ROMs

The **d2.35 prototype developer package** (`RH29D235.0C1` +
`RH29D235.002`) is supported: it installs, verifies and boots to the Time
setup screen just like the retail packages.

## Installation examples

Give both files for a separate MCU + PPM pair, or give a single combined
MCU+PPM file on its own:

```sh
# v3.15 with a chosen language pack
N-GAGE-QD-emu --data-dir D:\ngage-v315 install \
  RH29\RH-29_3.15\RH-29\RH2931.5C1 \
  RH29\RH-29_3.15\RH-29\RH2931.508

# v4.00 APAC MCU with a chosen language pack
N-GAGE-QD-emu --data-dir D:\ngage-v400 install \
  RH29\v4.00_APAC\RH2940.0C1 \
  RH29\v4.00_APAC\RH2940.067

# v4.00 Chinese combined single file
N-GAGE-QD-emu --data-dir D:\ngage-v400-cn install \
  RH29\v4.00_APAC\RH2940.0C3

# v5.00 combined single file
N-GAGE-QD-emu --data-dir D:\ngage-v500 install RH29\v5.00\RH2950.0C9
```

When a folder contains multiple MCU or language-pack variants, select the
specific pair with the command line or the launcher's **Install ROM ->
Files...** picker. With a folder holding only one package (for example
`v4.10`, `v4.60`, `v5.00` or `d2.35-protoB`), **Folder...** works directly.
The launcher passes the selected data directory through to the installer and
emulator, so each firmware version can live in its own side-by-side data
directory.
