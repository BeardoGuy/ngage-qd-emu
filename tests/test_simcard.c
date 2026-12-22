/* Tests for the SIM card model (simcard.c): the exchange ENOS performs at
 * start-up, byte for byte (T=0, ISO/IEC 7816-3; commands from GSM 11.11). */
#include "simcard.h"
#include "test.h"

#include <string.h>

static NgSimCard card;
static u8 got[NG_SIM_MAX_OUT * 4];
static int got_n;

/* Sends bytes to the card and collects all it answers. */
static void send(const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        got_n += ng_simcard_byte(&card, b[i], got + got_n);
    }
}

static void apdu(const u8 *hdr, const u8 *data, int data_n)
{
    got_n = 0;
    send(hdr, 5);
    if (data_n) {
        send(data, data_n);
    }
}

static void sw(const char *name, u8 sw1, u8 sw2)
{
    CHECK_EQ(name, got_n >= 2 ? (got[got_n - 2] << 8) | got[got_n - 1] : 0, (sw1 << 8) | sw2);
}

void test_simcard(void)
{
    static const u8 select[5] = { 0xA0, 0xA4, 0x00, 0x00, 0x02 };
    static const u8 df_gsm[2] = { 0x7F, 0x20 };
    static const u8 ef_imsi[2] = { 0x6F, 0x07 };
    static const u8 ef_none[2] = { 0x6F, 0x14 };
    static const u8 status[5] = { 0xA0, 0xF2, 0x00, 0x00, 0x16 };
    static const u8 read9[5] = { 0xA0, 0xB0, 0x00, 0x00, 0x09 };
    static const u8 getresp[5] = { 0xA0, 0xC0, 0x00, 0x00, 0x0F };
    static const u8 badcla[5] = { 0x00, 0xA4, 0x00, 0x00, 0x02 };
    static const u8 imsi[9] = { 0x08, 0x09, 0x10, 0x10, 0x10, 0x32, 0x54, 0x76, 0x98 };
    u8 atr[NG_SIM_MAX_OUT];
    int n;

    ng_simcard_init(&card, NULL, NULL);
    n = ng_simcard_reset(&card, atr);
    CHECK_EQ("ATR length", n, 4);
    CHECK_EQ("ATR TS (direct convention)", atr[0], 0x3B);

    /* SELECT: the INS procedure byte after the header, then 9F len */
    apdu(select, NULL, 0);
    CHECK_EQ("SELECT procedure byte", got_n == 1 ? got[0] : 0, 0xA4);
    got_n = 0;
    send(df_gsm, 2);
    CHECK_EQ("SELECT DF GSM answer length", got_n, 2);
    CHECK_EQ("SELECT DF GSM", got[0], 0x9F);
    CHECK_EQ("DF response length", got[1], 0x16);

    /* STATUS: procedure byte, 22 bytes, 90 00 */
    apdu(status, NULL, 0);
    CHECK_EQ("STATUS length", got_n, 1 + 22 + 2);
    CHECK_EQ("STATUS file id", (got[1 + 4] << 8) | got[1 + 5], 0x7F20);
    CHECK_EQ("STATUS: 3 V and 1.8 V card, CHV1 off", got[1 + 13], 0xB0);
    sw("STATUS SW", 0x90, 0x00);

    /* IMSI: select, GET RESPONSE, READ BINARY */
    apdu(select, ef_imsi, 2);
    sw("SELECT IMSI", 0x9F, 0x0F);
    apdu(getresp, NULL, 0);
    CHECK_EQ("GET RESPONSE length", got_n, 1 + 15 + 2);
    CHECK_EQ("EF IMSI size", (got[1 + 2] << 8) | got[1 + 3], 9);
    apdu(read9, NULL, 0);
    CHECK_EQ("READ BINARY length", got_n, 1 + 9 + 2);
    CHECK_EQ("IMSI bytes", memcmp(got + 1, imsi, 9), 0);
    sw("READ BINARY SW", 0x90, 0x00);

    apdu(select, ef_none, 2);
    sw("SELECT missing file", 0x94, 0x04);
    apdu(badcla, NULL, 0);
    sw("wrong class", 0x6E, 0x00);
}
