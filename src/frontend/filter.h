/* N-GAGE-QD-emu: screen output filters for scaling the 176x208 LCD. */
#ifndef NG_FILTER_H
#define NG_FILTER_H

#include <stdint.h>

typedef enum NgScreenFilter
{
    NG_FILTER_NEAREST = 0,
    NG_FILTER_LINEAR,
    NG_FILTER_DOT,
    NG_FILTER_DOT_PSP_COLOR,
    NG_FILTER_LCD,
    NG_FILTER_GRAYSCALE,
    NG_FILTER_COUNT
} NgScreenFilter;

/* CLI/config names and human-readable labels. */
const char *ng_filter_cli_name(NgScreenFilter filter);
const char *ng_filter_label(NgScreenFilter filter);

/* Parse a CLI/config name (or a few convenient aliases). -1 if unknown. */
int ng_filter_parse(const char *name);

/* 1 when the filter is implemented by ng_filter_apply() rather than the
 * renderer's nearest/linear texture scaling. */
int ng_filter_is_cpu(NgScreenFilter filter);

/* Build the filter lookup tables once before worker threads use them. */
void ng_filter_init(void);

/* Render source rows [row0, row1) into dst (RGBA8888 bytes) at an integer
 * scale. The destination rows written are [row0 * scale, row1 * scale). */
void ng_filter_apply_rows(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                          uint8_t *dst, int scale, int row0, int row1);
/* As above, with src pixels either XRGB4444 (rgb565=0) or RGB565. */
void ng_filter_apply_rows_fmt(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                              uint8_t *dst, int scale, int row0, int row1, int rgb565);

/* Render all rows. dst must hold (src_w * scale) * (src_h * scale) * 4 bytes. */
void ng_filter_apply(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                     uint8_t *dst, int scale);

#endif
