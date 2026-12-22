/* MMC CID parsing and CRC7. */
#include "mmccid.h"
#include "test.h"

#include <string.h>

void test_mmccid(void)
{
    static const u8 cmd0[5] = { 0x40, 0, 0, 0, 0 };
    u8 cid[NG_CID_BYTES];
    char err[96];
    /* the well-known CRC of CMD0 (GO_IDLE_STATE): 0x95 with the end bit */
    CHECK_EQ("crc7 cmd0", (ng_crc7(cmd0, 5) << 1) | 1, 0x95);
    CHECK_EQ("default crc", ng_cid_default[15], ((ng_crc7(ng_cid_default, 15) << 1) | 1));
    CHECK_EQ("30 digits", ng_cid_parse("00 4E47 4E47454D5520 10 00000001 16", cid, err, sizeof err), 1);
    CHECK_EQ("crc added", memcmp(cid, ng_cid_default, NG_CID_BYTES), 0);
    CHECK_EQ("32 digits", ng_cid_parse("004E474E47454D552010000000011645", cid, err, sizeof err), 1);
    CHECK_EQ("bad crc", ng_cid_parse("004E474E47454D552010000000011644", cid, err, sizeof err), 0);
    CHECK_EQ("too short", ng_cid_parse("1234", cid, err, sizeof err), 0);
    CHECK_EQ("not hex", ng_cid_parse("004E474E47454D55201000000001164Z", cid, err, sizeof err), 0);
}
