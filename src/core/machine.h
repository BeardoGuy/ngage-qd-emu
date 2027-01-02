/* N-GAGE-QD-emu: the Nokia N-Gage (NEM-4 / RH-29) as a whole machine. */
#ifndef NG_MACHINE_H
#define NG_MACHINE_H

#include "adsp.h"
#include "arm920t.h"
#include "asic.h"
#include "bus.h"
#include "flash.h"
#include "imei.h"
#include "keys.h"
#include "mmccid.h"
#include "nokiafw.h"
#include "romimage.h"

/* Clocks, from the NEM-4 service manual: a 26 MHz VCXO is the system
 * clock; after reset the MCU runs on it directly until software starts
 * its DPLL, which can take it up to 104 MHz. */
#define NG_SYSCLK_HZ  26000000u
#define NG_CPU_MAX_HZ 104000000u
#define NG_LCD_W      176
#define NG_LCD_H      208

typedef struct NgMachine
{
    NgBus bus;
    ArmCpu cpu;
    NgAsic asic;
    int model; /* NgModel: NG_MODEL_NEM4 or NG_MODEL_RH29 */
    int flash_count; /* 3 on NEM-4, 2 on RH-29 */
    NgFlash flash[NG_FLASH_CHIPS];
    NgAdsp adsp; /* the audio DSP, see adsp.h */
    NgRomInfo rom_info;
    u8 *rom;   /* flash contents, NG_FLASH_IMAGE_SIZE bytes */
    u8 *sdram; /* 16 MB */
    /* Display contents per pixel for the host: XRGB4444 on NEM-4, RGB565
     * on RH-29 (see asic.lcd_bits). */
    u16 framebuffer[NG_LCD_W * NG_LCD_H];
    /* Keys held on the device: NG_KEY_BIT(NgKey) set while down. */
    u32 keys;
    char imei[NG_IMEI_DIGITS + 1]; /* see imei.h */
    u8 mmc_cid[NG_CID_BYTES];      /* the memory card's CID, see mmccid.h */
    /* The memory card in the slot: its contents (card_blocks 512-byte
     * blocks, kept by the host), or NULL for an empty slot. RH-29 supports
     * hot swap: the card can be ejected and inserted while the phone runs. */
    u8 *card;
    u32 card_blocks;
    int card_read_only; /* write-protected (as a retail game card is) */
    u8 card_csd[16];    /* a real card's own CSD and OCR, if any */
    int card_has_csd;
    u32 card_ocr;
    int card_inserted;  /* card physically in the slot (may differ from MMC present after eject) */
    /* Current ARM920T clock: NG_SYSCLK_HZ after reset, then whatever the
     * guest programs into the MCU DPLL. */
    u32 cpu_hz;
} NgMachine;

/* Takes a copy of a flash image (NG_FLASH_IMAGE_SIZE bytes, see
 * nokiafw.h). Returns 0 on failure. */
int ng_machine_init(NgMachine *m, const u8 *flash);
void ng_machine_free(NgMachine *m);
void ng_machine_reset(NgMachine *m);
ArmStop ng_machine_run(NgMachine *m, u64 cycles);
/* The host reports the held keys whenever they change. */
void ng_machine_set_keys(NgMachine *m, u32 keys);

/* Provision the phone's native PMM calendar and UEM RTC with the host's
 * local date and time before boot (the optional --sync-time service).
 * Returns 1 on success; on 0 the machine is unchanged. */
int ng_machine_sync_host_time(NgMachine *m, int year, int month, int day,
                              int hour, int minute, int second);

/* Memory card hot swap (RH-29 hotswapdrv.ldd): inserts the card held in
 * m->card, ejects it, or toggles it. Returns 1 when a card is in the slot
 * afterwards, 0 when the slot is empty (or there is no card to insert). */
void ng_machine_card_insert(NgMachine *m);
void ng_machine_card_eject(NgMachine *m);
int ng_machine_card_toggle(NgMachine *m);

/* Takes up to max samples of the phone's sound made so far (16-bit mono
 * at NG_AUDIO_HZ, see tone.h); returns how many. On RH-29 the sound comes
 * from the UPP_WD2's internal DSP through the MDI mailboxes (there is no
 * separate audio DSP). */
int ng_machine_audio(NgMachine *m, s16 *out, int max);

#endif
