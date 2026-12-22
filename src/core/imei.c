/* N-GAGE-QD-emu: the virtual phone's IMEI (see imei.h). */
#include "imei.h"

#include <stdio.h>

int ng_imei_check_digit(const char *s)
{
    int i, sum = 0;
    for (i = 0; i < 14; i++) {
        int d = s[i] - '0';
        if (i & 1) { /* every second digit is doubled */
            d *= 2;
            if (d > 9) {
                d -= 9;
            }
        }
        sum += d;
    }
    return (10 - sum % 10) % 10;
}

int ng_imei_parse(const char *text, char out[NG_IMEI_DIGITS + 1], char *err, int errlen)
{
    int n = 0;
    const char *p;
    for (p = text; *p; p++) {
        if (*p == ' ' || *p == '-' || *p == '/') {
            continue;
        }
        if (*p < '0' || *p > '9') {
            snprintf(err, (size_t)errlen, "an IMEI has only digits, not '%c'", *p);
            return 0;
        }
        if (n == NG_IMEI_DIGITS) {
            snprintf(err, (size_t)errlen, "an IMEI has 15 digits (or 14 without the check digit)");
            return 0;
        }
        out[n++] = *p;
    }
    if (n == 14) {
        out[14] = (char)('0' + ng_imei_check_digit(out));
        n = 15;
    } else if (n == 15) {
        int want = ng_imei_check_digit(out);
        if (out[14] - '0' != want) {
            snprintf(err, (size_t)errlen, "the check digit is wrong: the last digit should be %d", want);
            return 0;
        }
    } else {
        snprintf(err, (size_t)errlen, "an IMEI has 15 digits (or 14 without the check digit)");
        return 0;
    }
    out[15] = 0;
    return 1;
}
