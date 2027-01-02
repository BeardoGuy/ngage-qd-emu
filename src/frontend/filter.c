/* N-GAGE-QD-emu: scalable screen filters for the 176x208 LCD.
 *
 * dot_mobile and dotpsp_color_mobile implement the public-domain "dot"
 * (Themaister) and "psp_color" (hunterk, Pokefan531) shader maths used by
 * EKA2L1's upscale shaders, with nearest-neighbour texel sampling (EKA2L1's
 * default). The LCD grid filter is a small independent implementation.
 */
#include "filter.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define DOT_MAX_SCALE 4
#define LUT_N 4096

#define DOT_GAMMA 2.4f
#define DOT_SHINE 0.05f
#define DOT_BLEND 0.65f
#define DOT_TARGET_GAMMA 2.21f
#define DOT_DISPLAY_GAMMA 2.2f

static const char *const k_cli_names[NG_FILTER_COUNT] = {
    "nearest", "linear", "dot_mobile", "dotpsp_color_mobile", "lcd_grid", "grayscale"
};

static const char *const k_labels[NG_FILTER_COUNT] = {
    "Nearest (off)", "Linear", "Dot (mobile)", "Dot PSP Color", "LCD grid", "Grayscale"
};

const char *ng_filter_cli_name(NgScreenFilter filter)
{
    int i = (int)filter;
    if (i < 0 || i >= NG_FILTER_COUNT) {
        i = NG_FILTER_NEAREST;
    }
    return k_cli_names[i];
}

const char *ng_filter_label(NgScreenFilter filter)
{
    int i = (int)filter;
    if (i < 0 || i >= NG_FILTER_COUNT) {
        i = NG_FILTER_NEAREST;
    }
    return k_labels[i];
}

int ng_filter_parse(const char *name)
{
    int i;
    if (!name) {
        return -1;
    }
    for (i = 0; i < NG_FILTER_COUNT; i++) {
        if (!strcmp(name, k_cli_names[i])) {
            return i;
        }
    }
    if (!strcmp(name, "off") || !strcmp(name, "none")) {
        return NG_FILTER_NEAREST;
    }
    if (!strcmp(name, "bilinear")) {
        return NG_FILTER_LINEAR;
    }
    if (!strcmp(name, "dot") || !strcmp(name, "dot_mobile.frag")) {
        return NG_FILTER_DOT;
    }
    if (!strcmp(name, "dotpsp") || !strcmp(name, "dotpsp_color") ||
        !strcmp(name, "dotpsp_color_mobile.frag")) {
        return NG_FILTER_DOT_PSP_COLOR;
    }
    if (!strcmp(name, "lcd") || !strcmp(name, "lcd_grid") || !strcmp(name, "zfast_lcd")) {
        return NG_FILTER_LCD;
    }
    if (!strcmp(name, "grey") || !strcmp(name, "grayscale.frag")) {
        return NG_FILTER_GRAYSCALE;
    }
    return -1;
}

int ng_filter_is_cpu(NgScreenFilter filter)
{
    return filter != NG_FILTER_NEAREST && filter != NG_FILTER_LINEAR &&
           filter >= NG_FILTER_NEAREST && filter < NG_FILTER_COUNT;
}

typedef struct DotColor
{
    float r, g, b, bloom;
} DotColor;

static float g_exp_lut[LUT_N + 1];
static float g_tgamma_lut[LUT_N + 1];
static float g_dgamma_lut[LUT_N + 1];
static DotColor g_colors[4096];
static DotColor g_colors565[65536];
static int g_tables_ready;

static void init_tables(void)
{
    int i;
    if (g_tables_ready) {
        return;
    }
    for (i = 0; i <= LUT_N; i++) {
        float t = (float)i / (float)LUT_N;
        g_exp_lut[i] = expf(-8.0f * t);
        g_tgamma_lut[i] = powf(t, DOT_TARGET_GAMMA);
        g_dgamma_lut[i] = powf(t, 1.0f / DOT_DISPLAY_GAMMA);
    }
    for (i = 0; i < 4096; i++) {
        float r = (float)((i >> 8) & 0xF) * (1.0f / 15.0f);
        float g = (float)((i >> 4) & 0xF) * (1.0f / 15.0f);
        float b = (float)(i & 0xF) * (1.0f / 15.0f);
        float bright = 0.30f * r + 0.59f * g + 0.11f * b;
        g_colors[i].r = r;
        g_colors[i].g = g;
        g_colors[i].b = b;
        g_colors[i].bloom = 1.0f + DOT_SHINE - 2.0f * DOT_SHINE * bright;
    }
    for (i = 0; i < 65536; i++) {
        float r = (float)((i >> 11) & 0x1F) * (1.0f / 31.0f);
        float g = (float)((i >> 5) & 0x3F) * (1.0f / 63.0f);
        float b = (float)(i & 0x1F) * (1.0f / 31.0f);
        float bright = 0.30f * r + 0.59f * g + 0.11f * b;
        g_colors565[i].r = r;
        g_colors565[i].g = g;
        g_colors565[i].b = b;
        g_colors565[i].bloom = 1.0f + DOT_SHINE - 2.0f * DOT_SHINE * bright;
    }
    g_tables_ready = 1;
}

static inline const DotColor *pixel_color(const DotColor *pal, int rgb565, uint16_t p)
{
    return &pal[rgb565 ? (int)p : (int)(p & 0x0FFFu)];
}

void ng_filter_init(void)
{
    init_tables();
}

static float exp_lut_weight(float x)
{
    int idx = (int)(x * 512.0f);
    if (idx <= 0) {
        return 1.0f;
    }
    if (idx >= LUT_N) {
        return g_exp_lut[LUT_N];
    }
    return g_exp_lut[idx];
}

static float clamp01(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static float target_gamma(float x)
{
    int idx;
    if (x <= 0.0f) {
        return 0.0f;
    }
    if (x >= 1.0f) {
        return 1.0f;
    }
    idx = (int)(x * (float)LUT_N);
    if (idx < 0) {
        idx = 0;
    }
    if (idx > LUT_N) {
        idx = LUT_N;
    }
    return g_tgamma_lut[idx];
}

static float display_gamma(float x)
{
    int idx;
    if (x <= 0.0f) {
        return 0.0f;
    }
    if (x >= 1.0f) {
        return 1.0f;
    }
    idx = (int)(x * (float)LUT_N);
    if (idx < 0) {
        idx = 0;
    }
    if (idx > LUT_N) {
        idx = LUT_N;
    }
    return g_dgamma_lut[idx];
}

static void dot_psp_correct(float *r, float *g, float *b)
{
    float cr = target_gamma(*r);
    float cg = target_gamma(*g);
    float cb = target_gamma(*b);
    float rr = 0.98f * cr + 0.20f * cg - 0.18f * cb;
    float gg = 0.04f * cr + 0.795f * cg + 0.165f * cb;
    float bb = 0.01f * cr + 0.01f * cg + 0.98f * cb;
    *r = display_gamma(clamp01(rr));
    *g = display_gamma(clamp01(gg));
    *b = display_gamma(clamp01(bb));
}

static uint8_t to_u8(float x)
{
    int v;
    if (x <= 0.0f) {
        return 0;
    }
    if (x >= 1.0f) {
        return 255;
    }
    v = (int)(x * 255.0f + 0.5f);
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static void write_pixel(uint8_t *dst, float r, float g, float b, int psp_color)
{
    if (psp_color) {
        dot_psp_correct(&r, &g, &b);
    }
    dst[0] = to_u8(r);
    dst[1] = to_u8(g);
    dst[2] = to_u8(b);
    dst[3] = 255;
}

static void apply_dot_rows(const uint16_t *src, int sw, int sh, uint8_t *dst, int scale,
                           int row0, int row1, int psp_color, int rgb565)
{
    float bdist[DOT_MAX_SCALE * DOT_MAX_SCALE * 9];
    static const float offsets[3] = { -0.5f, 0.5f, 1.5f };
    const float center_extra = (1.0f - DOT_BLEND) * 1.2f;
    const DotColor *pal = rgb565 ? g_colors565 : g_colors;
    int ky, kx, oy, ox, iy, ix, t;

    init_tables();
    if (scale < 1) {
        scale = 1;
    }
    if (scale > DOT_MAX_SCALE) {
        scale = DOT_MAX_SCALE;
    }
    for (ky = 0; ky < scale; ky++) {
        /* At exactly 2x the natural 2x2 phases (0.25, 0.75) are mirror
         * symmetric around the kernel centre, so the dot grid cancels on
         * flat colours. Bias the phases so the 2x dot pattern still shows. */
        float shift = scale == 2 ? 0.125f : 0.0f;
        float fy = ((float)ky + 0.5f) / (float)scale + shift;
        for (kx = 0; kx < scale; kx++) {
            float fx = ((float)kx + 0.5f) / (float)scale + shift;
            for (oy = 0; oy < 3; oy++) {
                float dy = fy - offsets[oy];
                for (ox = 0; ox < 3; ox++) {
                    float dx = fx - offsets[ox];
                    float dist = sqrtf(dx * dx + dy * dy);
                    t = oy * 3 + ox;
                    bdist[((ky * scale + kx) * 9) + t] = DOT_GAMMA * dist;
                }
            }
        }
    }

    for (iy = row0; iy < row1; iy++) {
        const uint16_t *rowm = src + (iy > 0 ? iy - 1 : 0) * sw;
        const uint16_t *row0 = src + iy * sw;
        const uint16_t *rowp = src + (iy + 1 < sh ? iy + 1 : sh - 1) * sw;
        for (ix = 0; ix < sw; ix++) {
            int xm = ix > 0 ? ix - 1 : 0;
            int xp = ix + 1 < sw ? ix + 1 : sw - 1;
            const DotColor *c0 = pixel_color(pal, rgb565, rowm[xm]);
            const DotColor *c1 = pixel_color(pal, rgb565, rowm[ix]);
            const DotColor *c2 = pixel_color(pal, rgb565, rowm[xp]);
            const DotColor *c3 = pixel_color(pal, rgb565, row0[xm]);
            const DotColor *c4 = pixel_color(pal, rgb565, row0[ix]);
            const DotColor *c5 = pixel_color(pal, rgb565, row0[xp]);
            const DotColor *c6 = pixel_color(pal, rgb565, rowp[xm]);
            const DotColor *c7 = pixel_color(pal, rgb565, rowp[ix]);
            const DotColor *c8 = pixel_color(pal, rgb565, rowp[xp]);
            for (ky = 0; ky < scale; ky++) {
                uint8_t *outrow = dst + (((size_t)(iy * scale + ky) * (size_t)sw * (size_t)scale) +
                                         (size_t)ix * (size_t)scale) * 4;
                for (kx = 0; kx < scale; kx++) {
                    const float *bd = bdist + (ky * scale + kx) * 9;
                    float w0 = exp_lut_weight(bd[0] * c0->bloom);
                    float w1 = exp_lut_weight(bd[1] * c1->bloom);
                    float w2 = exp_lut_weight(bd[2] * c2->bloom);
                    float w3 = exp_lut_weight(bd[3] * c3->bloom);
                    float w4 = exp_lut_weight(bd[4] * c4->bloom);
                    float w5 = exp_lut_weight(bd[5] * c5->bloom);
                    float w6 = exp_lut_weight(bd[6] * c6->bloom);
                    float w7 = exp_lut_weight(bd[7] * c7->bloom);
                    float w8 = exp_lut_weight(bd[8] * c8->bloom);
                    float sr = c0->r * w0 + c1->r * w1 + c2->r * w2 +
                               c3->r * w3 + c4->r * w4 + c5->r * w5 +
                               c6->r * w6 + c7->r * w7 + c8->r * w8;
                    float sg = c0->g * w0 + c1->g * w1 + c2->g * w2 +
                               c3->g * w3 + c4->g * w4 + c5->g * w5 +
                               c6->g * w6 + c7->g * w7 + c8->g * w8;
                    float sb = c0->b * w0 + c1->b * w1 + c2->b * w2 +
                               c3->b * w3 + c4->b * w4 + c5->b * w5 +
                               c6->b * w6 + c7->b * w7 + c8->b * w8;
                    float mr = c4->r * w4;
                    float mg = c4->g * w4;
                    float mb = c4->b * w4;
                    float ar = DOT_BLEND * sr + center_extra * mr;
                    float ag = DOT_BLEND * sg + center_extra * mg;
                    float ab = DOT_BLEND * sb + center_extra * mb;
                    write_pixel(outrow + (size_t)kx * 4, ar, ag, ab, psp_color);
                }
            }
        }
    }
}

static void apply_lcd_rows(const uint16_t *src, int sw, int sh, uint8_t *dst, int scale,
                           int row0, int row1, int rgb565)
{
    const DotColor *pal = rgb565 ? g_colors565 : g_colors;
    int y, x;
    for (y = row0 * scale; y < row1 * scale; y++) {
        float sy = ((float)y + 0.5f) / (float)scale;
        int iy = (int)floorf(sy);
        float fy = sy - (float)iy;
        const uint16_t *row;
        if (iy < 0) {
            iy = 0;
        } else if (iy >= sh) {
            iy = sh - 1;
        }
        row = src + iy * sw;
        for (x = 0; x < sw * scale; x++) {
            float sx = ((float)x + 0.5f) / (float)scale;
            int ix = (int)floorf(sx);
            float fx = sx - (float)ix;
            float dx, dy, yy, yy2, w;
            const DotColor *c;
            if (ix < 0) {
                ix = 0;
            } else if (ix >= sw) {
                ix = sw - 1;
            }
            dx = 0.5f - fx;
            if (dx < 0.0f) {
                dx = -dx;
            }
            dy = 0.5f - fy;
            if (dy < 0.0f) {
                dy = -dy;
            }
            yy = (dx > dy ? dx : dy) * 2.0f; /* 0 at pixel centre, 1 at border */
            yy2 = yy * yy;
            w = 1.0f - 0.35f * yy2;
            c = pixel_color(pal, rgb565, row[ix]);
            write_pixel(dst + ((size_t)y * (size_t)sw * (size_t)scale + (size_t)x) * 4,
                        c->r * w, c->g * w, c->b * w, 0);
        }
    }
}

static void apply_grayscale_rows(const uint16_t *src, int sw, int sh, uint8_t *dst, int scale,
                                 int row0, int row1, int rgb565)
{
    const DotColor *pal = rgb565 ? g_colors565 : g_colors;
    int y, x;
    for (y = row0 * scale; y < row1 * scale; y++) {
        int iy = y / scale;
        const uint16_t *row = src + iy * sw;
        for (x = 0; x < sw * scale; x++) {
            const DotColor *c = pixel_color(pal, rgb565, row[x / scale]);
            float luma = 0.299f * c->r + 0.587f * c->g + 0.114f * c->b;
            uint8_t *o = dst + ((size_t)y * (size_t)sw * (size_t)scale + (size_t)x) * 4;
            uint8_t g = to_u8(luma);
            o[0] = g;
            o[1] = g;
            o[2] = g;
            o[3] = 255;
        }
    }
}

void ng_filter_apply_rows_fmt(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                              uint8_t *dst, int scale, int row0, int row1, int rgb565)
{
    if (!src || !dst || src_w <= 0 || src_h <= 0) {
        return;
    }
    if (scale < 1) {
        scale = 1;
    }
    if (row0 < 0) {
        row0 = 0;
    }
    if (row1 > src_h) {
        row1 = src_h;
    }
    if (row0 >= row1) {
        return;
    }
    init_tables();
    switch (filter) {
    case NG_FILTER_DOT:
        apply_dot_rows(src, src_w, src_h, dst, scale, row0, row1, 0, rgb565);
        break;
    case NG_FILTER_DOT_PSP_COLOR:
        apply_dot_rows(src, src_w, src_h, dst, scale, row0, row1, 1, rgb565);
        break;
    case NG_FILTER_LCD:
        apply_lcd_rows(src, src_w, src_h, dst, scale, row0, row1, rgb565);
        break;
    case NG_FILTER_GRAYSCALE:
        apply_grayscale_rows(src, src_w, src_h, dst, scale, row0, row1, rgb565);
        break;
    default:
        break;
    }
}

void ng_filter_apply_rows(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                          uint8_t *dst, int scale, int row0, int row1)
{
    ng_filter_apply_rows_fmt(filter, src, src_w, src_h, dst, scale, row0, row1, 0);
}

void ng_filter_apply(NgScreenFilter filter, const uint16_t *src, int src_w, int src_h,
                     uint8_t *dst, int scale)
{
    ng_filter_apply_rows_fmt(filter, src, src_w, src_h, dst, scale, 0, src_h, 0);
}
