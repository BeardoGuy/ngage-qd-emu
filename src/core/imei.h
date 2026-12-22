/* N-GAGE-QD-emu: the virtual phone's IMEI.
 *
 * An IMEI is 15 digits: an 8-digit type allocation code, a 6-digit serial
 * number and a check digit (Luhn, 3GPP TS 23.003 annex B). On the NEM-4 it
 * is stored in the phone's permanent memory in flash and checked against
 * the UEM; neither is modelled yet, so the machine only holds it until the
 * model that hands it to the guest exists. */
#ifndef NG_IMEI_H
#define NG_IMEI_H

#define NG_IMEI_DIGITS 15

/* Default: all zeros, which has a valid check digit and is what test
 * equipment uses for "no IMEI". */
#define NG_IMEI_DEFAULT "000000000000000"

/* The Luhn check digit for the first 14 digits of s. */
int ng_imei_check_digit(const char *s);

/* Normalizes text to a 15-digit IMEI in out[16]: accepts 15 digits with a
 * correct check digit, or 14 digits (the check digit is added). Spaces,
 * dashes and slashes are ignored. Returns 1, or 0 with a reason in err. */
int ng_imei_parse(const char *text, char out[NG_IMEI_DIGITS + 1], char *err, int errlen);

#endif
