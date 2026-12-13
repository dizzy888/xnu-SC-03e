#!/usr/bin/env python3
"""Host unit test for Wave 32A-1 FRM2 RLE16 frame capture and CPU/APLL diag."""
import os, sys, subprocess, tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7", sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]

code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "i9100_frame2_rle16.h"
#include "i9100_cpu_hw_diag.h"

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Strict FRM2 RLE16 decoder matching host protocol */
static unsigned decode_band(const uint8_t *buf, unsigned total,
                            uint16_t *dst_rgb565, unsigned expected_w, unsigned expected_h,
                            unsigned expected_scale, unsigned expected_y0) {
    assert(total >= 20U);
    assert(memcmp(buf, "FRM2", 4) == 0);
    uint16_t w = get16(buf + 4);
    uint16_t h = get16(buf + 6);
    uint16_t y0 = get16(buf + 8);
    uint16_t rows = get16(buf + 10);
    uint16_t scale = get16(buf + 12);
    uint16_t flags = get16(buf + 14);
    uint32_t payload = get32(buf + 16);
    assert(w == expected_w);
    assert(h == expected_h);
    assert(y0 == expected_y0);
    assert(scale == expected_scale);
    assert(flags == I9100_FRM2_FLAG_RLE16);
    assert(20U + payload == total);
    assert(y0 + rows <= h);

    unsigned pos = 20U;
    unsigned px_out = 0U;
    unsigned px_want = (unsigned)rows * (unsigned)w;
    uint16_t *out = dst_rgb565 + (size_t)y0 * w;
    while (pos < total) {
        assert(pos + 2U <= total);
        uint16_t hdr = get16(buf + pos);
        pos += 2U;
        unsigned count = (hdr & 0x7FFFU) + 1U;
        if (hdr & 0x8000U) {
            assert(pos + 2U <= total);
            uint16_t px = get16(buf + pos);
            pos += 2U;
            assert(px_out + count <= px_want);
            for (unsigned i = 0; i < count; i++) out[px_out++] = px;
        } else {
            assert(pos + count * 2U <= total);
            assert(px_out + count <= px_want);
            for (unsigned i = 0; i < count; i++) {
                out[px_out++] = get16(buf + pos);
                pos += 2U;
            }
        }
    }
    assert(pos == total);
    assert(px_out == px_want);
    return rows;
}

static void verify_full_frame(const uint32_t *fb, unsigned scale, unsigned cap,
                              const char *name, unsigned *out_bands) {
    unsigned w = 480U / scale, h = 800U / scale;
    uint16_t *decoded = calloc((size_t)w * h, sizeof(uint16_t));
    uint8_t *band = malloc(cap);
    assert(decoded && band);
    unsigned y0 = 0U, bands = 0U;
    while (y0 < h) {
        unsigned rows = 0U;
        memset(band, 0xCC, cap);
        unsigned total = i9100_frame2_encode_band(fb, 480U, 800U, scale, y0, band, cap, &rows);
        assert(total >= 20U && total <= cap);
        assert(rows > 0U);
        unsigned dec_rows = decode_band(band, total, decoded, w, h, scale, y0);
        assert(dec_rows == rows);
        y0 += rows;
        bands++;
        assert(bands <= h);
    }
    for (unsigned y = 0; y < h; y++) {
        for (unsigned x = 0; x < w; x++) {
            uint16_t ref = i9100_bgrx32_to_rgb565le(fb[(size_t)(y * scale) * 480U + (x * scale)]);
            if (decoded[(size_t)y * w + x] != ref) {
                fprintf(stderr, "MISMATCH %s scale=%u at (%u,%u): got=0x%04x ref=0x%04x\n",
                        name, scale, x, y, decoded[(size_t)y * w + x], ref);
                abort();
            }
        }
    }
    if (out_bands) *out_bands = bands;
    free(decoded);
    free(band);
}

int main(void) {
    uint32_t *fb = calloc(480U * 800U, sizeof(uint32_t));
    assert(fb);

    /* 1. All-black frame (scale=1 and scale=2) */
    unsigned bands = 0;
    verify_full_frame(fb, 1U, 32768U, "all-black", &bands);
    assert(bands == 1U);
    verify_full_frame(fb, 2U, 32768U, "all-black", &bands);
    assert(bands == 1U);

    /* 2. Gradient frame (scale=1 and scale=2) */
    for (unsigned y = 0; y < 800U; y++) {
        for (unsigned x = 0; x < 480U; x++) {
            uint32_t r = (x * 255U) / 479U;
            uint32_t g = (y * 255U) / 799U;
            uint32_t b = ((x + y) * 255U) / 1278U;
            fb[y * 480U + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
        }
    }
    unsigned grad_bands1 = 0, grad_bands2 = 0;
    verify_full_frame(fb, 1U, 32768U, "gradient", &grad_bands1);
    verify_full_frame(fb, 2U, 32768U, "gradient", &grad_bands2);

    /* 3. Worst-case alternating high-entropy checkerboard + mixed runs */
    uint32_t rng = 0xCAFEBABEU;
    for (unsigned y = 0; y < 800U; y++) {
        for (unsigned x = 0; x < 480U; x++) {
            if (y % 4 == 0) {
                /* pure alternating 2-color checkerboard */
                fb[y * 480U + x] = (x & 1U) ? 0x00F80000U : 0x000000F8U;
            } else if (y % 4 == 1) {
                /* runs of 1, 2, 3, 4 pixels */
                unsigned block = (x / 10U) % 4U;
                fb[y * 480U + x] = (block == 0) ? (x * 0x00080408U) :
                                   (block == 1) ? ((x >> 1) * 0x00100810U) :
                                   (block == 2) ? ((x / 3U) * 0x00180C18U) : 0x00ABCDEFU;
            } else {
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                fb[y * 480U + x] = rng;
            }
        }
    }
    unsigned noise_bands1 = 0, noise_bands2 = 0;
    verify_full_frame(fb, 1U, 32768U, "mixed-noise", &noise_bands1);
    verify_full_frame(fb, 2U, 32768U, "mixed-noise", &noise_bands2);

    /* 4. Exact single-row full-boundary & rollback test */
    uint8_t small[2048];
    unsigned r0 = 0;
    /* Measure exact encoded bytes for row 0 (checkerboard: 480 literals -> 2 + 960 = 962 B) */
    unsigned t_full = i9100_frame2_encode_band(fb, 480U, 800U, 1U, 0U, small, 20U + 962U, &r0);
    assert(r0 == 1U && t_full == 20U + 962U);
    unsigned r_under = 99;
    unsigned t_under = i9100_frame2_encode_band(fb, 480U, 800U, 1U, 0U, small, 20U + 961U, &r_under);
    assert(r_under == 0U && t_under == 20U && get32(small + 16) == 0U);

    /* 5. Invalid argument checks */
    assert(i9100_frame2_encode_band(NULL, 480U, 800U, 1U, 0U, small, sizeof(small), NULL) == 0U);
    assert(i9100_frame2_encode_band(fb, 480U, 800U, 0U, 0U, small, sizeof(small), NULL) == 0U);
    assert(i9100_frame2_encode_band(fb, 480U, 800U, 3U, 0U, small, sizeof(small), NULL) == 0U);
    assert(i9100_frame2_encode_band(fb, 480U, 800U, 1U, 800U, small, sizeof(small), NULL) == 0U);
    assert(i9100_frame2_encode_band(fb, 480U, 800U, 2U, 400U, small, sizeof(small), NULL) == 0U);
    assert(i9100_frame2_encode_band(fb, 480U, 800U, 1U, 0U, small, 19U, NULL) == 0U);

    /* 6. CPU/APLL/PL310 diag struct & clock calculation checks */
    assert(__builtin_offsetof(struct I9100CpuHwDiag, boost_enabled) == 64U);
    assert(sizeof(struct I9100CpuHwDiag) == 116U);
    uint32_t apll = 0, armclk = 0;
    /* 1200 MHz: ENABLE=1, MDIV=150, PDIV=3, SDIV=1 */
    i9100_cpu_hw_calc_clocks((1U << 31) | (150U << 16) | (3U << 8) | 1U, 1U, 0U, &apll, &armclk);
    assert(apll == 1200U && armclk == 1200U);
    /* 1000 MHz: ENABLE=1, MDIV=250, PDIV=6, SDIV=1 */
    i9100_cpu_hw_calc_clocks((1U << 31) | (250U << 16) | (6U << 8) | 1U, 1U, 0U, &apll, &armclk);
    assert(apll == 1000U && armclk == 1000U);
    /* 800 MHz with CORE_RATIO=1 (div 2) -> 400 MHz */
    i9100_cpu_hw_calc_clocks((1U << 31) | (100U << 16) | (3U << 8) | 1U, 1U, 1U, &apll, &armclk);
    assert(apll == 800U && armclk == 400U);
    /* 200 MHz: ENABLE=1, MDIV=100, PDIV=3, SDIV=3 */
    i9100_cpu_hw_calc_clocks((1U << 31) | (100U << 16) | (3U << 8) | 3U, 1U, 0U, &apll, &armclk);
    assert(apll == 200U && armclk == 200U);
    /* Bypass (MUX_APLL_SEL=0) -> 24 MHz */
    i9100_cpu_hw_calc_clocks((1U << 31) | (150U << 16) | (3U << 8) | 1U, 0U, 0U, &apll, &armclk);
    assert(apll == 1200U && armclk == 24U);

    free(fb);
    printf("PASS frame2_rle16 + cpu_hw_diag (grad_bands=%u/%u noise_bands=%u/%u)\n",
           grad_bands1, grad_bands2, noise_bands1, noise_bands2);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    src = Path(td) / "test_frame2.c"
    exe = Path(td) / "test_frame2"
    src.write_text(code, encoding="utf-8")
    subprocess.run(
        ["clang", "-O2", "-Wall", "-Wextra", "-Werror",
         "-I" + str(repo / "pexpert/arm"), str(src), "-o", str(exe)],
        check=True,
    )
    r = subprocess.run([str(exe)], check=True, text=True, capture_output=True)
    print(r.stdout.strip())
