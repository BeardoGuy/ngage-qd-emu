/* N-GAGE-QD-emu: the MMC card slot and runtime card loading. */
#include "cardslot.h"

#include "log.h"

#include <stdio.h>
#include <string.h>

void ng_card_slot_init(NgCardSlot *s, const u8 base_cid[NG_CID_BYTES], int cid_fixed, int writable)
{
    memset(s, 0, sizeof *s);
    memcpy(s->base_cid, base_cid, NG_CID_BYTES);
    s->cid_fixed = cid_fixed;
    s->writable = writable;
}

void ng_card_slot_adopt(NgCardSlot *s, NgCard *card)
{
    ng_card_slot_free(s);
    s->card = *card;
    memset(card, 0, sizeof *card);
    s->loaded = 1;
}

int ng_card_slot_apply(NgCardSlot *s, NgMachine *m, char *err, int errlen)
{
    NgCard *c;
    u8 cid[NG_CID_BYTES], token[NG_ECP_TOKEN];
    int ecp = 0;

    if (!s || !s->loaded) {
        snprintf(err, (size_t)errlen, "no memory card is loaded");
        return 0;
    }
    c = &s->card;
    memcpy(cid, s->base_cid, NG_CID_BYTES);
    if (c->is_image && c->real.has_cid && !s->cid_fixed) {
        memcpy(cid, c->real.cid, sizeof cid);
        ng_log(c->real.fixed_cid ? NG_LOG_WARN : NG_LOG_INFO,
               c->real.fixed_cid ? "memory card CID from the image (CRC byte corrected)"
                                 : "memory card CID from the image");
    }
    /* An ECP-protected card: its token goes into CID bytes 1-8, and the
     * card is write-protected unless --mmc-writable was asked for. */
    if (!c->is_image) {
        ecp = ng_card_ecp(c, token, err, errlen);
        if (ecp > 0) {
            ng_log(NG_LOG_INFO, "ECP-protected card: token %02X%02X%02X%02X%02X%02X%02X%02X from nc.dat",
                   token[0], token[1], token[2], token[3], token[4], token[5], token[6], token[7]);
            if (!ng_ecp_matches(cid, token)) {
                if (s->cid_fixed) {
                    ng_log(NG_LOG_WARN, "ECP card: --cid does not carry its card token (CID bytes 1-8)");
                } else {
                    ng_ecp_apply(cid, token, 0);
                }
            }
        } else if (ecp < 0) {
            ng_log(NG_LOG_WARN, "ECP card, but its token cannot be found: %s", err);
        }
    }

    memcpy(m->mmc_cid, cid, NG_CID_BYTES);
    m->card = c->image;
    m->card_blocks = c->blocks;
    m->card_read_only = ecp != 0 && (!s->writable || c->is_zip);
    memset(m->card_csd, 0, sizeof m->card_csd);
    m->card_has_csd = 0;
    m->card_ocr = 0;
    if (c->is_image && c->real.has_csd) {
        memcpy(m->card_csd, c->real.csd, sizeof m->card_csd);
        m->card_has_csd = 1;
    }
    if (c->is_image && c->real.has_ocr) {
        m->card_ocr = c->real.ocr;
    }
    m->card_inserted = 0;
    ng_machine_card_insert(m);
    return 1;
}

int ng_card_slot_load(NgCardSlot *s, NgMachine *m, const char *path, u64 max_bytes, char *err, int errlen)
{
    NgCard nc;

    if (!path) {
        snprintf(err, (size_t)errlen, "no memory card path given");
        return 0;
    }
    memset(&nc, 0, sizeof nc);
    if (!ng_card_load_limited(&nc, path, max_bytes, err, errlen) ||
        !ng_card_build_limited(&nc, max_bytes, err, errlen)) {
        ng_card_free(&nc);
        return 0;
    }
    if (s->writable && (nc.is_zip || nc.is_image)) {
        ng_log(NG_LOG_WARN, "--mmc-writable: %s is a %s, which is never written", path,
               nc.is_zip ? "zip file" : "card image");
    }
    if (s->loaded) {
        char werr[160];
        if (s->writable && !s->card.is_zip && !s->card.is_image &&
            !ng_card_save(&s->card, werr, (int)sizeof werr)) {
            ng_log(NG_LOG_WARN, "memory card not written back: %s", werr);
        }
        if (m->card_inserted) {
            ng_card_slot_eject(s, m);
        }
        if (m->card == s->card.image) {
            m->card = NULL;
            m->card_blocks = 0;
        }
        ng_card_free(&s->card);
        s->loaded = 0;
    }
    s->card = nc;
    s->loaded = 1;
    if (!ng_card_slot_apply(s, m, err, errlen)) {
        ng_card_slot_free(s);
        return 0;
    }
    return 1;
}

void ng_card_slot_eject(NgCardSlot *s, NgMachine *m)
{
    if (m->card_inserted) {
        ng_machine_card_eject(m);
    }
    if (s && s->loaded && m->card == s->card.image) {
        m->card = NULL;
        m->card_blocks = 0;
        m->card_read_only = 0;
        m->card_has_csd = 0;
        m->card_ocr = 0;
    }
}

int ng_card_slot_save(NgCardSlot *s, char *err, int errlen)
{
    if (!s || !s->loaded || !s->writable || s->card.is_zip || s->card.is_image) {
        return 1;
    }
    return ng_card_save(&s->card, err, errlen);
}

void ng_card_slot_free(NgCardSlot *s)
{
    if (s && s->loaded) {
        ng_card_free(&s->card);
        s->loaded = 0;
    }
}
