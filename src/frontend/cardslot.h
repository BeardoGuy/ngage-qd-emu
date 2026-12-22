/* N-GAGE-QD-emu: the MMC card slot, with cards that can be swapped at runtime.
 *
 * The slot owns the loaded NgCard (its files and card image) and knows how
 * to configure the machine's MMC registers from it: the base/kept CID (or
 * the image's own CID, CSD and OCR), the ECP card token and write
 * protection. A card may be loaded and ejected repeatedly; the machine
 * card slot itself is handled by ng_machine_card_insert/eject. */
#ifndef NG_CARDSLOT_H
#define NG_CARDSLOT_H

#include "card.h"
#include "machine.h"

/* Largest card accepted when one is attached at runtime (1 GiB). */
#define NG_CARDSLOT_HOT_MAX_BYTES (1024u * 1024u * 1024u)

typedef struct NgCardSlot
{
    NgCard card;
    int loaded;     /* card holds a built card image */
    int writable;   /* folder cards have changes written back */
    int cid_fixed;  /* --cid overrides the image's and ECP-derived CID */
    u8 base_cid[NG_CID_BYTES];
} NgCardSlot;

void ng_card_slot_init(NgCardSlot *s, const u8 base_cid[NG_CID_BYTES], int cid_fixed, int writable);

/* Moves a loaded, built card into the slot (card is emptied). */
void ng_card_slot_adopt(NgCardSlot *s, NgCard *card);

/* Configures m's MMC/CID/CSD/OCR fields from the loaded card and inserts it. */
int ng_card_slot_apply(NgCardSlot *s, NgMachine *m, char *err, int errlen);

/* Loads a folder, zip or AaruFormat image (max_bytes, 0 = no limit), builds
 * it, replaces the slot's card and inserts it into m. A failed load leaves
 * the previous card and the machine untouched. */
int ng_card_slot_load(NgCardSlot *s, NgMachine *m, const char *path, u64 max_bytes,
                      char *err, int errlen);

/* Ejects the card from the machine; the slot keeps the card data for saving. */
void ng_card_slot_eject(NgCardSlot *s, NgMachine *m);

/* Writes a writable folder card's changes back to its folder. */
int ng_card_slot_save(NgCardSlot *s, char *err, int errlen);

/* Frees the slot's card data (not the machine's pointers). */
void ng_card_slot_free(NgCardSlot *s);

#endif
