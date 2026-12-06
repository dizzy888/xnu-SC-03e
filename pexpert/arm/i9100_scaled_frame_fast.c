/* Wave 31A-1: Standalone -O2 pure-integer ARMv7 GPR SWAR 360x600 -> 480x800
 * Row-Major scaler with 200x 3-source-row 64-bit dirty-group skipping.
 * Compiled ONLY for this unit with -O2 -mgeneral-regs-only -fno-stack-protector.
 * Zero VFP/NEON instructions; bit-exact (0 LSB) with i9100_blend4 oracle. */
#include <stdint.h>
#include "i9100_scaled_frame.h"

/* [0]=frames, [1]=full_frames, [2]=groups_drawn, [3]=groups_skipped */
volatile uint32_t i9100_scaled_dirty_diag[4];

/* 200 x 8B = 1.6 KB static signature table for 3-source-row groups. */
static uint64_t i9100_rowgrp_sig[200];
static uint64_t i9100_cur_sig[200];
static uintptr_t i9100_rowgrp_dst;
static uint32_t i9100_rowgrp_valid;

/* Wave 35A-1: 267 x 8B static signature table for 2-source-row groups (320x534 -> 480x800). */
static uint64_t i9100_rowgrp320_sig[267];
static uint64_t i9100_cur320_sig[267];
static uintptr_t i9100_rowgrp320_dst;
static uint32_t i9100_rowgrp320_valid;

/* Wave 36B-1: 400 x 8B static signature table for 3-source-row groups (720x1200 @2x -> 480x800). */
static uint64_t i9100_rowgrp720_sig[400];
static uint64_t i9100_cur720_sig[400];
static uintptr_t i9100_rowgrp720_dst;
static uint32_t i9100_rowgrp720_valid;

/* Wave 36B-1: 267 x 8B static signature table for 4-source-row groups (640x1066 @2x -> 480x800). */
static uint64_t i9100_rowgrp640_sig[267];
static uint64_t i9100_cur640_sig[267];
static uintptr_t i9100_rowgrp640_dst;
static uint32_t i9100_rowgrp640_valid;

/* Static row scratch buffers keep ARMv7 kernel stack usage near zero. */
static uint32_t i9100_hA_rb[480], i9100_hA_ga[480];
static uint32_t i9100_hB_rb[480], i9100_hB_ga[480];
static uint32_t i9100_hC_rb[480];
static uint32_t i9100_out_line[480];

void i9100_expand_canvas_invalidate(void)
{
    i9100_rowgrp_valid = 0U;
    i9100_rowgrp_dst = 0U;
    i9100_rowgrp320_valid = 0U;
    i9100_rowgrp320_dst = 0U;
    i9100_rowgrp720_valid = 0U;
    i9100_rowgrp720_dst = 0U;
    i9100_rowgrp640_valid = 0U;
    i9100_rowgrp640_dst = 0U;
}

static inline uint64_t i9100_hash_3rows(const uint32_t *row_ptr, uint32_t stride_w, unsigned g)
{
    uint32_t h0 = 0x811c9dc5U ^ (g * 0x9e3779b1U);
    uint32_t h1 = 0x01000193U ^ (g * 0x85ebca6bU);
    for (unsigned r = 0; r < 3U; r++) {
        const uint32_t *p = row_ptr;
        for (unsigned x = 0; x < 360U; x += 4U) {
            uint32_t w0 = p[x];
            uint32_t w1 = p[x + 1U];
            uint32_t w2 = p[x + 2U];
            uint32_t w3 = p[x + 3U];
            h0 = (h0 ^ w0) * 0x01000193U;
            h1 = (h1 ^ w1) * 0x85ebca6bU;
            h0 = (h0 ^ w2) * 0x01000193U;
            h1 = (h1 ^ w3) * 0x85ebca6bU;
        }
        row_ptr += stride_w;
    }
    h0 ^= h1 >> 16;
    h1 ^= h0 >> 13;
    return ((uint64_t)h0 << 32) | (uint64_t)h1;
}

/* Horizontally expand 360 source pixels into 480 unshifted x4 SWAR sums:
 * each 16-bit lane holds 0..1020 (no cross-lane overflow), zero multiplies. */
static inline void i9100_swar_expand_h360(const uint32_t *src,
                                          uint32_t *h_rb, uint32_t *h_ga)
{
    const uint32_t M = 0x00ff00ffU;
    uint32_t p0 = src[0];
    uint32_t rb0 = p0 & M, ga0 = (p0 >> 8) & M;
    for (unsigned g = 0; g < 119U; g++) {
        const uint32_t *sp = src + g * 3U;
        uint32_t p1 = sp[1], p2 = sp[2], p3 = sp[3];
        uint32_t rb1 = p1 & M, ga1 = (p1 >> 8) & M;
        uint32_t rb2 = p2 & M, ga2 = (p2 >> 8) & M;
        uint32_t rb3 = p3 & M, ga3 = (p3 >> 8) & M;
        unsigned d = g * 4U;
        h_rb[d]      = rb0 << 2;
        h_ga[d]      = ga0 << 2;
        h_rb[d + 1U] = rb0 + rb1 + (rb1 << 1);
        h_ga[d + 1U] = ga0 + ga1 + (ga1 << 1);
        h_rb[d + 2U] = (rb1 + rb2) << 1;
        h_ga[d + 2U] = (ga1 + ga2) << 1;
        h_rb[d + 3U] = rb2 + (rb2 << 1) + rb3;
        h_ga[d + 3U] = ga2 + (ga2 << 1) + ga3;
        rb0 = rb3;
        ga0 = ga3;
    }
    {
        uint32_t p1 = src[358], p2 = src[359];
        uint32_t rb1 = p1 & M, ga1 = (p1 >> 8) & M;
        uint32_t rb2 = p2 & M, ga2 = (p2 >> 8) & M;
        h_rb[476] = rb0 << 2;
        h_ga[476] = ga0 << 2;
        h_rb[477] = rb0 + rb1 + (rb1 << 1);
        h_ga[477] = ga0 + ga1 + (ga1 << 1);
        h_rb[478] = (rb1 + rb2) << 1;
        h_ga[478] = (ga1 + ga2) << 1;
        h_rb[479] = rb2 << 2;
        h_ga[479] = ga2 << 2;
    }
}

static inline void i9100_swar_emit_w0_480(uint32_t *dst,
                                          const uint32_t *h_rb, const uint32_t *h_ga)
{
    const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R2 = 0x00020002U;
    for (unsigned i = 0; i < 480U; i += 4U) {
        uint32_t v0 = (((h_rb[i]      + R2) >> 2) & M) | (((h_ga[i]      + R2) << 6) & N);
        uint32_t v1 = (((h_rb[i + 1U] + R2) >> 2) & M) | (((h_ga[i + 1U] + R2) << 6) & N);
        uint32_t v2 = (((h_rb[i + 2U] + R2) >> 2) & M) | (((h_ga[i + 2U] + R2) << 6) & N);
        uint32_t v3 = (((h_rb[i + 3U] + R2) >> 2) & M) | (((h_ga[i + 3U] + R2) << 6) & N);
        dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
    }
}

/* wy=3: (1*a + 3*b + 8) >> 4 */
static inline void i9100_swar_emit_w13_480(uint32_t *dst,
                                           const uint32_t *a_rb, const uint32_t *a_ga,
                                           const uint32_t *b_rb, const uint32_t *b_ga)
{
    const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R8 = 0x00080008U;
    for (unsigned i = 0; i < 480U; i += 4U) {
        uint32_t b0r = b_rb[i],      b0g = b_ga[i];
        uint32_t b1r = b_rb[i + 1U], b1g = b_ga[i + 1U];
        uint32_t b2r = b_rb[i + 2U], b2g = b_ga[i + 2U];
        uint32_t b3r = b_rb[i + 3U], b3g = b_ga[i + 3U];
        uint32_t v0 = (((a_rb[i]      + b0r + (b0r << 1) + R8) >> 4) & M) |
                      (((a_ga[i]      + b0g + (b0g << 1) + R8) << 4) & N);
        uint32_t v1 = (((a_rb[i + 1U] + b1r + (b1r << 1) + R8) >> 4) & M) |
                      (((a_ga[i + 1U] + b1g + (b1g << 1) + R8) << 4) & N);
        uint32_t v2 = (((a_rb[i + 2U] + b2r + (b2r << 1) + R8) >> 4) & M) |
                      (((a_ga[i + 2U] + b2g + (b2g << 1) + R8) << 4) & N);
        uint32_t v3 = (((a_rb[i + 3U] + b3r + (b3r << 1) + R8) >> 4) & M) |
                      (((a_ga[i + 3U] + b3g + (b3g << 1) + R8) << 4) & N);
        dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
    }
}

/* wy=2: (2*a + 2*b + 8) >> 4 == (a + b + 4) >> 3 */
static inline void i9100_swar_emit_w22_480(uint32_t *dst,
                                           const uint32_t *a_rb, const uint32_t *a_ga,
                                           const uint32_t *b_rb, const uint32_t *b_ga)
{
    const uint32_t M = 0x00ff00ffU, N = 0xff00ff00U, R4 = 0x00040004U;
    for (unsigned i = 0; i < 480U; i += 4U) {
        uint32_t v0 = (((a_rb[i]      + b_rb[i]      + R4) >> 3) & M) |
                      (((a_ga[i]      + b_ga[i]      + R4) << 5) & N);
        uint32_t v1 = (((a_rb[i + 1U] + b_rb[i + 1U] + R4) >> 3) & M) |
                      (((a_ga[i + 1U] + b_ga[i + 1U] + R4) << 5) & N);
        uint32_t v2 = (((a_rb[i + 2U] + b_rb[i + 2U] + R4) >> 3) & M) |
                      (((a_ga[i + 2U] + b_ga[i + 2U] + R4) << 5) & N);
        uint32_t v3 = (((a_rb[i + 3U] + b_rb[i + 3U] + R4) >> 3) & M) |
                      (((a_ga[i + 3U] + b_ga[i + 3U] + R4) << 5) & N);
        dst[i] = v0; dst[i + 1U] = v1; dst[i + 2U] = v2; dst[i + 3U] = v3;
    }
}

/* wy=1: (3*a + 1*b + 8) >> 4 == emit_w13(dst, b, a) */
static inline void i9100_swar_emit_w31_480(uint32_t *dst,
                                           const uint32_t *a_rb, const uint32_t *a_ga,
                                           const uint32_t *b_rb, const uint32_t *b_ga)
{
    i9100_swar_emit_w13_480(dst, b_rb, b_ga, a_rb, a_ga);
}

static inline void i9100_swar_flush480(volatile uint32_t *destination, const uint32_t line[480])
{
    __builtin_memcpy((void *)(uintptr_t)destination, line, 480U * sizeof(uint32_t));
}

int i9100_expand_canvas(volatile uint32_t *destination, const uint8_t *source,
                        uint32_t bytes, uint32_t stride)
{
    if (!destination || !source || (((uintptr_t)destination | (uintptr_t)source) & 3U) ||
        stride < 1440U || (stride & 3U) || (uint64_t)stride * 599U + 1440U > bytes)
        return 0;
    uintptr_t dest = (uintptr_t)destination, src = (uintptr_t)source;
    uint64_t span = (uint64_t)stride * 599U + 1440U;
    if (span > UINTPTR_MAX - src || 1536000U > UINTPTR_MAX - dest ||
        (src < dest + 1536000U && dest < src + span))
        return 0;

    const uint32_t stride_w = stride >> 2;
    const uint32_t *src_base = (const uint32_t *)source;
    const unsigned force_full = (!i9100_rowgrp_valid || i9100_rowgrp_dst != dest) ? 1U : 0U;

    /* Pass 1: compute 64-bit signatures for all 200 3-source-row groups. */
    for (unsigned g = 0; g < 200U; g++) {
        i9100_cur_sig[g] = i9100_hash_3rows(src_base + (uintptr_t)(g * 3U) * stride_w, stride_w, g);
    }

    uint32_t *cur_rb = i9100_hA_rb, *cur_ga = i9100_hA_ga;
    uint32_t *nxt_rb = i9100_hB_rb, *nxt_ga = i9100_hB_ga;
    unsigned have_cur = 0U;
    uint32_t drawn = 0U, skipped = 0U;

    /* Pass 2: Row-Major 3-src -> 4-dst contiguous 1920B burst writes with dirty skip.
     * Group g's row 4g+3 blends source rows 3g+2 and 3g+3 (first row of group g+1),
     * so group g is dirty if either cur_sig[g] or cur_sig[g+1] changed. */
    for (unsigned g = 0; g < 200U; g++) {
        unsigned dirty = force_full ||
            (i9100_cur_sig[g] != i9100_rowgrp_sig[g]) ||
            (g < 199U && i9100_cur_sig[g + 1U] != i9100_rowgrp_sig[g + 1U]);
        if (!dirty) {
            have_cur = 0U;
            skipped++;
            continue;
        }
        const uint32_t *srow = src_base + (uintptr_t)(g * 3U) * stride_w;
        volatile uint32_t *drow = destination + (uintptr_t)(g * 4U) * 480U;
        if (!have_cur) {
            i9100_swar_expand_h360(srow, cur_rb, cur_ga);
        }
        /* dy = 4g+0 (sy = 3g+0, wy = 0) */
        i9100_swar_emit_w0_480(i9100_out_line, cur_rb, cur_ga);
        i9100_swar_flush480(drow, i9100_out_line);
        /* dy = 4g+1 (sy = 3g+0 & 3g+1, wy = 3) */
        srow += stride_w;
        i9100_swar_expand_h360(srow, nxt_rb, nxt_ga);
        i9100_swar_emit_w13_480(i9100_out_line, cur_rb, cur_ga, nxt_rb, nxt_ga);
        i9100_swar_flush480(drow + 480U, i9100_out_line);
        /* dy = 4g+2 (sy = 3g+1 & 3g+2, wy = 2) */
        srow += stride_w;
        i9100_swar_expand_h360(srow, cur_rb, cur_ga);
        i9100_swar_emit_w22_480(i9100_out_line, nxt_rb, nxt_ga, cur_rb, cur_ga);
        i9100_swar_flush480(drow + 960U, i9100_out_line);
        /* dy = 4g+3 (sy = 3g+2 & 3g+3, wy = 1; clamp at last row 599) */
        if (g < 199U) {
            srow += stride_w;
            i9100_swar_expand_h360(srow, nxt_rb, nxt_ga);
            i9100_swar_emit_w31_480(i9100_out_line, cur_rb, cur_ga, nxt_rb, nxt_ga);
            i9100_swar_flush480(drow + 1440U, i9100_out_line);
            uint32_t *tr = cur_rb; cur_rb = nxt_rb; nxt_rb = tr;
            uint32_t *tg = cur_ga; cur_ga = nxt_ga; nxt_ga = tg;
            have_cur = 1U;
        } else {
            i9100_swar_emit_w0_480(i9100_out_line, cur_rb, cur_ga);
            i9100_swar_flush480(drow + 1440U, i9100_out_line);
            have_cur = 0U;
        }
        drawn++;
    }

    for (unsigned g = 0; g < 200U; g++) {
        i9100_rowgrp_sig[g] = i9100_cur_sig[g];
    }
    i9100_rowgrp_dst = dest;
    i9100_rowgrp_valid = 1U;
    i9100_scaled_dirty_diag[0]++;
    if (force_full) i9100_scaled_dirty_diag[1]++;
    i9100_scaled_dirty_diag[2] += drawn;
    i9100_scaled_dirty_diag[3] += skipped;
    return 1;
}

static inline uint32_t i9100_swar_avg_round(uint32_t a, uint32_t b);
static inline void i9100_swar_avg_row_480(uint32_t *dst, const uint32_t *a, const uint32_t *b);

/* Wave 36B-1: Pure-integer SWAR 0.75*a + 0.25*b sharpened blend:
 * avg_round(a, avg_round(a, b)), zero multiplies, zero VFP/NEON, <= 1 LSB vs float. */
static inline uint32_t i9100_swar_blend_3_1(uint32_t a, uint32_t b)
{
    uint32_t mid = i9100_swar_avg_round(a, b);
    return i9100_swar_avg_round(a, mid);
}

static inline uint64_t i9100_hash_rows_n(const uint32_t *row_ptr, uint32_t stride_w,
                                         unsigned width, unsigned rows, unsigned g)
{
    uint32_t h0 = 0x811c9dc5U ^ (g * 0x9e3779b1U);
    uint32_t h1 = 0x01000193U ^ (g * 0x85ebca6bU);
    for (unsigned r = 0; r < rows; r++) {
        const uint32_t *p = row_ptr;
        for (unsigned x = 0; x < width; x += 4U) {
            uint32_t w0 = p[x];
            uint32_t w1 = p[x + 1U];
            uint32_t w2 = p[x + 2U];
            uint32_t w3 = p[x + 3U];
            h0 = (h0 ^ w0) * 0x01000193U;
            h1 = (h1 ^ w1) * 0x85ebca6bU;
            h0 = (h0 ^ w2) * 0x01000193U;
            h1 = (h1 ^ w3) * 0x85ebca6bU;
        }
        row_ptr += stride_w;
    }
    h0 ^= h1 >> 16;
    h1 ^= h0 >> 13;
    return ((uint64_t)h0 << 32) | (uint64_t)h1;
}

/* Horizontally downsample 720 -> 480 pixels (exact 3:2, 240 groups):
 * (p0, p1, p2) -> (0.75*p0 + 0.25*p1, 0.25*p1 + 0.75*p2). */
static inline void i9100_swar_downsample_h720(const uint32_t *src, uint32_t *dst)
{
    for (unsigned g = 0; g < 240U; g++) {
        const uint32_t *sp = src + g * 3U;
        uint32_t p0 = sp[0];
        uint32_t p1 = sp[1];
        uint32_t p2 = sp[2];
        unsigned d = g * 2U;
        dst[d]      = i9100_swar_blend_3_1(p0, p1);
        dst[d + 1U] = i9100_swar_blend_3_1(p2, p1);
    }
}

/* Vertically blend 480-pixel row: 0.75*a + 0.25*b. */
static inline void i9100_swar_blend31_row_480(uint32_t *dst,
                                              const uint32_t *a, const uint32_t *b)
{
    for (unsigned i = 0; i < 480U; i += 4U) {
        dst[i]      = i9100_swar_blend_3_1(a[i],      b[i]);
        dst[i + 1U] = i9100_swar_blend_3_1(a[i + 1U], b[i + 1U]);
        dst[i + 2U] = i9100_swar_blend_3_1(a[i + 2U], b[i + 2U]);
        dst[i + 3U] = i9100_swar_blend_3_1(a[i + 3U], b[i + 3U]);
    }
}

/* Wave 36B-1 Champion: Pure-integer SWAR 3:2 sharpened downsampler 720x1200 @2x -> 480x800.
 * 400 independent 3-source-row -> 2-destination-row groups (0 remainder rows, 0 cross-group deps),
 * 64-bit dirty-group skipping, and contiguous 1920B Row-Major WC burst writes. */
int i9100_downsample_canvas_720x1200(volatile uint32_t *destination, const uint8_t *source,
                                     uint32_t bytes, uint32_t stride)
{
    if (!destination || !source || (((uintptr_t)destination | (uintptr_t)source) & 3U) ||
        stride < 2880U || (stride & 3U) || (uint64_t)stride * 1199U + 2880U > bytes)
        return 0;
    uintptr_t dest = (uintptr_t)destination, src = (uintptr_t)source;
    uint64_t span = (uint64_t)stride * 1199U + 2880U;
    if (span > UINTPTR_MAX - src || 1536000U > UINTPTR_MAX - dest ||
        (src < dest + 1536000U && dest < src + span))
        return 0;

    const uint32_t stride_w = stride >> 2;
    const uint32_t *src_base = (const uint32_t *)source;
    const unsigned force_full = (!i9100_rowgrp720_valid || i9100_rowgrp720_dst != dest) ? 1U : 0U;

    for (unsigned g = 0; g < 400U; g++) {
        i9100_cur720_sig[g] = i9100_hash_rows_n(
            src_base + (uintptr_t)(g * 3U) * stride_w, stride_w, 720U, 3U, g);
    }

    uint32_t drawn = 0U, skipped = 0U;
    for (unsigned g = 0; g < 400U; g++) {
        if (!force_full && i9100_cur720_sig[g] == i9100_rowgrp720_sig[g]) {
            skipped++;
            continue;
        }
        const uint32_t *srow = src_base + (uintptr_t)(g * 3U) * stride_w;
        volatile uint32_t *drow = destination + (uintptr_t)(g * 2U) * 480U;
        i9100_swar_downsample_h720(srow, i9100_hA_rb);
        i9100_swar_downsample_h720(srow + stride_w, i9100_hB_rb);
        i9100_swar_downsample_h720(srow + (uintptr_t)stride_w * 2U, i9100_hC_rb);
        /* dst row 2g+0 = 0.75*h0 + 0.25*h1 */
        i9100_swar_blend31_row_480(i9100_out_line, i9100_hA_rb, i9100_hB_rb);
        i9100_swar_flush480(drow, i9100_out_line);
        /* dst row 2g+1 = 0.25*h1 + 0.75*h2 */
        i9100_swar_blend31_row_480(i9100_out_line, i9100_hC_rb, i9100_hB_rb);
        i9100_swar_flush480(drow + 480U, i9100_out_line);
        drawn++;
    }

    for (unsigned g = 0; g < 400U; g++) {
        i9100_rowgrp720_sig[g] = i9100_cur720_sig[g];
    }
    i9100_rowgrp720_dst = dest;
    i9100_rowgrp720_valid = 1U;
    i9100_scaled_dirty_diag[0]++;
    if (force_full) i9100_scaled_dirty_diag[1]++;
    i9100_scaled_dirty_diag[2] += drawn;
    i9100_scaled_dirty_diag[3] += skipped;
    return 1;
}

/* Horizontally downsample 640 -> 480 pixels (exact 4:3, 160 groups):
 * (p0, p1, p2, p3) -> (0.75*p0+0.25*p1, 0.5*p1+0.5*p2, 0.25*p2+0.75*p3). */
static inline void i9100_swar_downsample_h640(const uint32_t *src, uint32_t *dst)
{
    for (unsigned g = 0; g < 160U; g++) {
        const uint32_t *sp = src + g * 4U;
        uint32_t p0 = sp[0];
        uint32_t p1 = sp[1];
        uint32_t p2 = sp[2];
        uint32_t p3 = sp[3];
        unsigned d = g * 3U;
        dst[d]      = i9100_swar_blend_3_1(p0, p1);
        dst[d + 1U] = i9100_swar_avg_round(p1, p2);
        dst[d + 2U] = i9100_swar_blend_3_1(p3, p2);
    }
}

/* Wave 36B-1 A/B Option: Pure-integer SWAR 4:3 sharpened downsampler 640x1066 @2x -> 480x800.
 * 266 groups of 4 src rows -> 3 dst rows (src 0..1063 -> dst 0..797);
 * final group g=266 maps remaining 2 src rows (1064..1065) -> dst rows 798..799. */
int i9100_downsample_canvas_640x1066(volatile uint32_t *destination, const uint8_t *source,
                                     uint32_t bytes, uint32_t stride)
{
    if (!destination || !source || (((uintptr_t)destination | (uintptr_t)source) & 3U) ||
        stride < 2560U || (stride & 3U) || (uint64_t)stride * 1065U + 2560U > bytes)
        return 0;
    uintptr_t dest = (uintptr_t)destination, src = (uintptr_t)source;
    uint64_t span = (uint64_t)stride * 1065U + 2560U;
    if (span > UINTPTR_MAX - src || 1536000U > UINTPTR_MAX - dest ||
        (src < dest + 1536000U && dest < src + span))
        return 0;

    const uint32_t stride_w = stride >> 2;
    const uint32_t *src_base = (const uint32_t *)source;
    const unsigned force_full = (!i9100_rowgrp640_valid || i9100_rowgrp640_dst != dest) ? 1U : 0U;

    for (unsigned g = 0; g < 267U; g++) {
        unsigned rows = (g < 266U) ? 4U : 2U;
        i9100_cur640_sig[g] = i9100_hash_rows_n(
            src_base + (uintptr_t)(g * 4U) * stride_w, stride_w, 640U, rows, g);
    }

    uint32_t drawn = 0U, skipped = 0U;
    for (unsigned g = 0; g < 267U; g++) {
        if (!force_full && i9100_cur640_sig[g] == i9100_rowgrp640_sig[g]) {
            skipped++;
            continue;
        }
        const uint32_t *srow = src_base + (uintptr_t)(g * 4U) * stride_w;
        volatile uint32_t *drow = destination + (uintptr_t)(g * 3U) * 480U;
        if (g < 266U) {
            /* Reuse hA_rb=h0, hB_rb=h1, hC_rb=h2, hA_ga=h3 (zero extra BSS). */
            i9100_swar_downsample_h640(srow, i9100_hA_rb);
            i9100_swar_downsample_h640(srow + stride_w, i9100_hB_rb);
            i9100_swar_downsample_h640(srow + (uintptr_t)stride_w * 2U, i9100_hC_rb);
            i9100_swar_downsample_h640(srow + (uintptr_t)stride_w * 3U, i9100_hA_ga);
            i9100_swar_blend31_row_480(i9100_out_line, i9100_hA_rb, i9100_hB_rb);
            i9100_swar_flush480(drow, i9100_out_line);
            i9100_swar_avg_row_480(i9100_out_line, i9100_hB_rb, i9100_hC_rb);
            i9100_swar_flush480(drow + 480U, i9100_out_line);
            i9100_swar_blend31_row_480(i9100_out_line, i9100_hA_ga, i9100_hC_rb);
            i9100_swar_flush480(drow + 960U, i9100_out_line);
        } else {
            /* Final 2 source rows (1064, 1065) -> final 2 dst rows (798, 799). */
            i9100_swar_downsample_h640(srow, i9100_hA_rb);
            i9100_swar_downsample_h640(srow + stride_w, i9100_hB_rb);
            i9100_swar_flush480(drow, i9100_hA_rb);
            i9100_swar_flush480(drow + 480U, i9100_hB_rb);
        }
        drawn++;
    }

    for (unsigned g = 0; g < 267U; g++) {
        i9100_rowgrp640_sig[g] = i9100_cur640_sig[g];
    }
    i9100_rowgrp640_dst = dest;
    i9100_rowgrp640_valid = 1U;
    i9100_scaled_dirty_diag[0]++;
    if (force_full) i9100_scaled_dirty_diag[1]++;
    i9100_scaled_dirty_diag[2] += drawn;
    i9100_scaled_dirty_diag[3] += skipped;
    return 1;
}

/* Wave 35A-1: Pure-integer SWAR rounded average (a + b + 1) >> 1 per 8-bit lane.
 * Zero overflow, zero cross-lane borrow, zero VFP/NEON instructions. */
static inline uint32_t i9100_swar_avg_round(uint32_t a, uint32_t b)
{
    return (a | b) - (((a ^ b) & 0xfefefefeU) >> 1);
}

static inline uint64_t i9100_hash_2rows_320(const uint32_t *row_ptr, uint32_t stride_w, unsigned g)
{
    uint32_t h0 = 0x811c9dc5U ^ (g * 0x9e3779b1U);
    uint32_t h1 = 0x01000193U ^ (g * 0x85ebca6bU);
    for (unsigned r = 0; r < 2U; r++) {
        const uint32_t *p = row_ptr;
        for (unsigned x = 0; x < 320U; x += 4U) {
            uint32_t w0 = p[x];
            uint32_t w1 = p[x + 1U];
            uint32_t w2 = p[x + 2U];
            uint32_t w3 = p[x + 3U];
            h0 = (h0 ^ w0) * 0x01000193U;
            h1 = (h1 ^ w1) * 0x85ebca6bU;
            h0 = (h0 ^ w2) * 0x01000193U;
            h1 = (h1 ^ w3) * 0x85ebca6bU;
        }
        row_ptr += stride_w;
    }
    h0 ^= h1 >> 16;
    h1 ^= h0 >> 13;
    return ((uint64_t)h0 << 32) | (uint64_t)h1;
}

/* Horizontally expand 320 source pixels -> 480 destination pixels (exact 3:2):
 * every 2 source pixels (p0, p1) emit 3 destination pixels: p0, avg(p0,p1), p1. */
static inline void i9100_swar_expand_h320(const uint32_t *src, uint32_t *dst)
{
    for (unsigned g = 0; g < 160U; g++) {
        uint32_t p0 = src[g * 2U];
        uint32_t p1 = src[g * 2U + 1U];
        unsigned d = g * 3U;
        dst[d]      = p0;
        dst[d + 1U] = i9100_swar_avg_round(p0, p1);
        dst[d + 2U] = p1;
    }
}

static inline void i9100_swar_avg_row_480(uint32_t *dst, const uint32_t *a, const uint32_t *b)
{
    for (unsigned i = 0; i < 480U; i += 4U) {
        dst[i]      = i9100_swar_avg_round(a[i],      b[i]);
        dst[i + 1U] = i9100_swar_avg_round(a[i + 1U], b[i + 1U]);
        dst[i + 2U] = i9100_swar_avg_round(a[i + 2U], b[i + 2U]);
        dst[i + 3U] = i9100_swar_avg_round(a[i + 3U], b[i + 3U]);
    }
}

/* Wave 35A-1: Pure-integer SWAR 3:2 scaler 320x534 -> 480x800 with 2-Row dirty-group skip.
 * 266 pairs (src rows 0..531) emit 3 dst rows each (dst rows 0..797);
 * final pair g=266 (src rows 532..533) emits 2 dst rows (dst rows 798..799). */
int i9100_expand_canvas_320x534(volatile uint32_t *destination, const uint8_t *source,
                                uint32_t bytes, uint32_t stride)
{
    if (!destination || !source || (((uintptr_t)destination | (uintptr_t)source) & 3U) ||
        stride < 1280U || (stride & 3U) || (uint64_t)stride * 533U + 1280U > bytes)
        return 0;
    uintptr_t dest = (uintptr_t)destination, src = (uintptr_t)source;
    uint64_t span = (uint64_t)stride * 533U + 1280U;
    if (span > UINTPTR_MAX - src || 1536000U > UINTPTR_MAX - dest ||
        (src < dest + 1536000U && dest < src + span))
        return 0;

    const uint32_t stride_w = stride >> 2;
    const uint32_t *src_base = (const uint32_t *)source;
    const unsigned force_full = (!i9100_rowgrp320_valid || i9100_rowgrp320_dst != dest) ? 1U : 0U;

    for (unsigned g = 0; g < 267U; g++) {
        i9100_cur320_sig[g] = i9100_hash_2rows_320(src_base + (uintptr_t)(g * 2U) * stride_w, stride_w, g);
    }

    uint32_t drawn = 0U, skipped = 0U;
    for (unsigned g = 0; g < 267U; g++) {
        if (!force_full && i9100_cur320_sig[g] == i9100_rowgrp320_sig[g]) {
            skipped++;
            continue;
        }
        const uint32_t *srow = src_base + (uintptr_t)(g * 2U) * stride_w;
        volatile uint32_t *drow = destination + (uintptr_t)(g * 3U) * 480U;
        i9100_swar_expand_h320(srow, i9100_hA_rb);
        i9100_swar_expand_h320(srow + stride_w, i9100_hB_rb);
        i9100_swar_flush480(drow, i9100_hA_rb);
        if (g < 266U) {
            i9100_swar_avg_row_480(i9100_out_line, i9100_hA_rb, i9100_hB_rb);
            i9100_swar_flush480(drow + 480U, i9100_out_line);
            i9100_swar_flush480(drow + 960U, i9100_hB_rb);
        } else {
            /* Last 2 source rows (532, 533) align cleanly to dst rows 798..799. */
            i9100_swar_flush480(drow + 480U, i9100_hB_rb);
        }
        drawn++;
    }

    for (unsigned g = 0; g < 267U; g++) {
        i9100_rowgrp320_sig[g] = i9100_cur320_sig[g];
    }
    i9100_rowgrp320_dst = dest;
    i9100_rowgrp320_valid = 1U;
    i9100_scaled_dirty_diag[0]++;
    if (force_full) i9100_scaled_dirty_diag[1]++;
    i9100_scaled_dirty_diag[2] += drawn;
    i9100_scaled_dirty_diag[3] += skipped;
    return 1;
}
