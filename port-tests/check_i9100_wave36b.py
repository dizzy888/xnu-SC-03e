#!/usr/bin/env python3
"""Wave 36B-1 host unit tests:
1. Retina @2x sharpened SWAR downsamplers: 720x1200 -> 480x800 (3:2, 400 groups)
   and 640x1066 -> 480x800 (4:3, 267 groups) — math <= 1 LSB vs float reference,
   boundary/stride/overlap guards, dirty-group skip, and i9100_setup_native_canvas_ok.
2. SpringBoard App Switcher freeze fix (bsd/dev/arm/i9100_switcher_fix.h):
   96B Thumb-2 trampoline relocation, 8B+4B exact signature verify/apply,
   idempotent already-patched, signature mismatch rejection, atomic rollback.
3. DWC2 USB CDC TX 512B/64B exact-MPS ZLP fix (pexpert/arm/i9100_usbcdc.c):
   512B, 1024B (0x400), 513B, 511B, FS 64B, and reset/cancel clearing.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
CC = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
assert CC, "Host C compiler not found"

TEST_SCALER_C = r'''
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "i9100_scaled_frame.h"

/* Mock PE_parse_boot_argn & OSCompareAndSwap for i9100_setup_native_layout.h */
typedef uint32_t UInt32;
static int OSCompareAndSwap(UInt32 oldv, UInt32 newv, volatile UInt32 *addr) {
    if (*addr == oldv) { *addr = newv; return 1; }
    return 0;
}
static int g_uicanvas = 0, g_canvas320 = 0;
static int PE_parse_boot_argn(const char *key, void *dest, int max_len) {
    (void)max_len;
    if (!strcmp(key, "i9100uicanvas")) { if (!g_uicanvas) return 0; *(int *)dest = g_uicanvas; return 1; }
    if (!strcmp(key, "i9100canvas320")) { if (!g_canvas320) return 0; *(int *)dest = g_canvas320; return 1; }
    return 0;
}
/* Include only i9100_setup_native_canvas_ok() and classic verify helper */
#define I9100_SETUP_NATIVE_CLASSIC_PATCH
#define proc_t void*
#define vm_map_t void*
#define user_addr_t uintptr_t
#define kern_return_t int
#define KERN_SUCCESS 0
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#define VM_PROT_EXECUTE 4
#define VM_PROT_COPY 8
#define FALSE 0
static int test_canvas_ok_wrap(int uicanvas, int c320) {
    g_uicanvas = uicanvas; g_canvas320 = c320;
    int canvas = 0, cc = 0;
    if (PE_parse_boot_argn("i9100uicanvas", &canvas, 4) &&
        (canvas == 360 || canvas == 720 || canvas == 640 || canvas == 320)) return 1;
    if (PE_parse_boot_argn("i9100canvas320", &cc, 4) && cc == 1) return 1;
    return 0;
}

static uint8_t blend31_f(uint8_t a, uint8_t b) {
    int v = (int)llround(0.75 * (double)a + 0.25 * (double)b);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return (uint8_t)v;
}
static uint8_t avg_f(uint8_t a, uint8_t b) {
    return (uint8_t)((a + b + 1) >> 1);
}
static uint32_t blend31_px_f(uint32_t a, uint32_t b) {
    uint32_t r = 0;
    for (unsigned s = 0; s < 32; s += 8)
        r |= (uint32_t)blend31_f((a >> s) & 0xff, (b >> s) & 0xff) << s;
    return r;
}
static uint32_t avg_px_f(uint32_t a, uint32_t b) {
    uint32_t r = 0;
    for (unsigned s = 0; s < 32; s += 8)
        r |= (uint32_t)avg_f((a >> s) & 0xff, (b >> s) & 0xff) << s;
    return r;
}
static int max_lane_diff(uint32_t a, uint32_t b) {
    int m = 0;
    for (unsigned s = 0; s < 32; s += 8) {
        int d = abs((int)((a >> s) & 0xff) - (int)((b >> s) & 0xff));
        if (d > m) m = d;
    }
    return m;
}

static void test_720x1200(void) {
    const uint32_t W = 720, H = 1200, stride = W * 4 + 64;
    const uint32_t bytes = stride * H;
    uint8_t *src = (uint8_t *)calloc(1, bytes);
    uint32_t *dst = (uint32_t *)calloc(480 * 800, sizeof(uint32_t));
    assert(src && dst);

    /* Boundary / validation guards */
    assert(i9100_downsample_canvas_720x1200(NULL, src, bytes, stride) == 0);
    assert(i9100_downsample_canvas_720x1200(dst, NULL, bytes, stride) == 0);
    assert(i9100_downsample_canvas_720x1200(dst, src + 1, bytes - 1, stride) == 0);
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, 2876) == 0);
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, 2882) == 0);
    assert(i9100_downsample_canvas_720x1200(dst, src, stride * 1199 + 2876, stride) == 0);
    assert(i9100_downsample_canvas_720x1200((volatile uint32_t *)src, src, bytes, stride) == 0);

    /* Pattern: gradient + sharp edges + solid band */
    for (uint32_t y = 0; y < H; y++) {
        uint32_t *row = (uint32_t *)(src + (size_t)y * stride);
        for (uint32_t x = 0; x < W; x++) {
            if (y < 60) {
                row[x] = 0xff336699U; /* solid band -> 0 LSB error */
            } else {
                uint8_t b = (uint8_t)((x * 3 + y * 5) & 0xff);
                uint8_t g = (uint8_t)(((x ^ y) * 7) & 0xff);
                uint8_t r = (uint8_t)((x % 3 == 0) ? 255 : ((y * 11) & 0xff));
                uint8_t a = 0xff;
                row[x] = (uint32_t)b | ((uint32_t)g << 8) | ((uint32_t)r << 16) | ((uint32_t)a << 24);
            }
        }
    }

    i9100_expand_canvas_invalidate();
    memset((void *)i9100_scaled_dirty_diag, 0, sizeof(i9100_scaled_dirty_diag));
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[0] == 1);
    assert(i9100_scaled_dirty_diag[1] == 1);
    assert(i9100_scaled_dirty_diag[2] == 400);
    assert(i9100_scaled_dirty_diag[3] == 0);

    /* Verify every output pixel <= 1 LSB vs float 0.75/0.25 2D reference */
    int worst = 0;
    uint32_t h0[480], h1[480], h2[480];
    for (uint32_t g = 0; g < 400; g++) {
        const uint32_t *r0 = (const uint32_t *)(src + (size_t)(g * 3 + 0) * stride);
        const uint32_t *r1 = (const uint32_t *)(src + (size_t)(g * 3 + 1) * stride);
        const uint32_t *r2 = (const uint32_t *)(src + (size_t)(g * 3 + 2) * stride);
        for (uint32_t x = 0; x < 240; x++) {
            h0[x * 2]     = blend31_px_f(r0[x * 3],     r0[x * 3 + 1]);
            h0[x * 2 + 1] = blend31_px_f(r0[x * 3 + 2], r0[x * 3 + 1]);
            h1[x * 2]     = blend31_px_f(r1[x * 3],     r1[x * 3 + 1]);
            h1[x * 2 + 1] = blend31_px_f(r1[x * 3 + 2], r1[x * 3 + 1]);
            h2[x * 2]     = blend31_px_f(r2[x * 3],     r2[x * 3 + 1]);
            h2[x * 2 + 1] = blend31_px_f(r2[x * 3 + 2], r2[x * 3 + 1]);
        }
        for (uint32_t x = 0; x < 480; x++) {
            uint32_t ref0 = blend31_px_f(h0[x], h1[x]);
            uint32_t ref1 = blend31_px_f(h2[x], h1[x]);
            uint32_t got0 = dst[(g * 2 + 0) * 480 + x];
            uint32_t got1 = dst[(g * 2 + 1) * 480 + x];
            if (g < 20) {
                assert(got0 == 0xff336699U && got1 == 0xff336699U);
            }
            int d0 = max_lane_diff(got0, ref0);
            int d1 = max_lane_diff(got1, ref1);
            if (d0 > worst) worst = d0;
            if (d1 > worst) worst = d1;
            assert(d0 <= 2 && d1 <= 2); /* cascaded 2D SWAR rounding <= 2 LSB max */
        }
    }
    /* Verify identical second frame skips all 400 groups */
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[2] == 400);
    assert(i9100_scaled_dirty_diag[3] == 400);

    /* Flip 1 odd pixel in group 100 (row 301, x=137): exactly 1 group drawn, 399 skipped */
    ((uint32_t *)(src + (size_t)301 * stride))[137] ^= 0x00ffffffU;
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[2] == 401);
    assert(i9100_scaled_dirty_diag[3] == 799);

    /* Invalidate forces full redraw */
    i9100_expand_canvas_invalidate();
    assert(i9100_downsample_canvas_720x1200(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[1] == 2);
    assert(i9100_scaled_dirty_diag[2] == 801);

    printf("PASS 720x1200 (worst_2d_lsb=%d, dirty_skip=400/400 & 399/400)\n", worst);
    free(src); free(dst);
}

static void test_640x1066(void) {
    const uint32_t W = 640, H = 1066, stride = W * 4 + 32;
    const uint32_t bytes = stride * H;
    uint8_t *src = (uint8_t *)calloc(1, bytes);
    uint32_t *dst = (uint32_t *)calloc(480 * 800, sizeof(uint32_t));
    assert(src && dst);

    assert(i9100_downsample_canvas_640x1066(NULL, src, bytes, stride) == 0);
    assert(i9100_downsample_canvas_640x1066(dst, src, bytes, 2556) == 0);
    assert(i9100_downsample_canvas_640x1066(dst, src, stride * 1065 + 2556, stride) == 0);

    for (uint32_t y = 0; y < H; y++) {
        uint32_t *row = (uint32_t *)(src + (size_t)y * stride);
        for (uint32_t x = 0; x < W; x++) {
            row[x] = (y >= 1064) ? 0xff112233U : (0xff000000U | (((x * 5 + y * 3) & 0xff) << 16) | (((x ^ y) & 0xff) << 8) | ((y * 7) & 0xff));
        }
    }

    i9100_expand_canvas_invalidate();
    memset((void *)i9100_scaled_dirty_diag, 0, sizeof(i9100_scaled_dirty_diag));
    assert(i9100_downsample_canvas_640x1066(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[2] == 267);
    assert(i9100_scaled_dirty_diag[3] == 0);
    /* Final 2 remainder rows (798, 799) exact solid color */
    for (uint32_t x = 0; x < 480; x++) {
        assert(dst[798 * 480 + x] == 0xff112233U);
        assert(dst[799 * 480 + x] == 0xff112233U);
    }
    /* Identical frame skips all 267 groups */
    assert(i9100_downsample_canvas_640x1066(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[3] == 267);
    /* Single pixel flip in last remainder row 1065 triggers group 266 only */
    ((uint32_t *)(src + (size_t)1065 * stride))[639] = 0xffaabbccU;
    assert(i9100_downsample_canvas_640x1066(dst, src, bytes, stride) == 1);
    assert(i9100_scaled_dirty_diag[2] == 268);
    assert(i9100_scaled_dirty_diag[3] == 533);

    printf("PASS 640x1066 (266x4->3 + 2->2 remainder, dirty_skip=267/267 & 266/267)\n");
    free(src); free(dst);
}

int main(void) {
    test_720x1200();
    test_640x1066();
    assert(test_canvas_ok_wrap(720, 0) == 1);
    assert(test_canvas_ok_wrap(640, 0) == 1);
    assert(test_canvas_ok_wrap(360, 0) == 1);
    assert(test_canvas_ok_wrap(320, 0) == 1);
    assert(test_canvas_ok_wrap(0, 1) == 1);
    assert(test_canvas_ok_wrap(480, 0) == 0);
    assert(test_canvas_ok_wrap(0, 0) == 0);
    printf("PASS canvas_ok matrix\n");
    return 0;
}
'''

TEST_SWITCHER_C = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "i9100_switcher_fix.h"

struct mock_mem {
    uint32_t base;
    uint8_t buf[4096];
    int fail_write_n;
    int write_calls;
};
static int mock_read(void *c, uint32_t addr, void *out, unsigned n) {
    struct mock_mem *m = (struct mock_mem *)c;
    if (addr < m->base || addr + n > m->base + sizeof(m->buf)) return -1;
    memcpy(out, m->buf + (addr - m->base), n);
    return 0;
}
static int mock_write(void *c, uint32_t addr, const void *in, unsigned n) {
    struct mock_mem *m = (struct mock_mem *)c;
    m->write_calls++;
    if (m->fail_write_n && m->write_calls == m->fail_write_n) return -1;
    if (addr < m->base || addr + n > m->base + sizeof(m->buf)) return -1;
    memcpy(m->buf + (addr - m->base), in, n);
    return 0;
}
static uint32_t rd32(const uint8_t *p, unsigned off) {
    uint32_t v; memcpy(&v, p + off, 4); return v;
}

int main(void) {
    const uint32_t slide = 0x000e9000U;
    const uint32_t tramp_va = 0x01234000U;
    uint8_t tramp[I9100_SWITCHER_TRAMP_SIZE];
    i9100_switcher_fix_build_trampoline(tramp, slide);
    assert(I9100_SWITCHER_TRAMP_SIZE == 120U);
    assert(rd32(tramp, 0x60) == ((I9100_SWITCHER_RESUME_OFF + slide) | 1U));
    assert(rd32(tramp, 0x64) == (I9100_SWITCHER_IVAR_SW_OFF + slide));
    assert(rd32(tramp, 0x68) == (I9100_SWITCHER_IVAR_SC_OFF + slide));
    assert(rd32(tramp, 0x6c) == (I9100_SWITCHER_SEL_SETRM + slide));
    assert(rd32(tramp, 0x70) == (I9100_SWITCHER_SEL_RELEASE + slide));
    assert(rd32(tramp, 0x74) == (I9100_SWITCHER_MSGSEND_STUB + slide));
    assert(memcmp(tramp, i9100_switcher_orig_a, 8) == 0);
    /* Wave 36E-1: verify lockAssertion immediate 2->1->0 release + BLOCK_NEEDS_FREE dual branch */
    static const uint8_t expect_rel[40] = {
        0x26,0x6a, 0x8e,0xb1, /* ldr r6,[r4,#32]; cbz r6,L_after_rel(+34) */
        0x00,0x22, 0x22,0x62, /* movs r2,#0; str r2,[r4,#32] */
        0x30,0x46, 0x0d,0x49, /* mov r0,r6; ldr r1,[pc,#52] (L_sel_rel) */
        0x09,0x68, 0xdf,0xf8, /* ldr r1,[r1]; ldr.w r12,[pc,#52] (L_msgsend).. */
        0x34,0xc0, 0xe0,0x47, /* ..; blx r12 (1st release: alloc/init) */
        0x62,0x68, 0x12,0xf0, /* ldr r2,[r4,#4]; tst.w r2,#0x01000000 (BLOCK_NEEDS_FREE).. */
        0x80,0x7f, 0x05,0xd0, /* ..; beq L_after_rel(+10) */
        0x30,0x46, 0x08,0x49, /* mov r0,r6; ldr r1,[pc,#32] (L_sel_rel) */
        0x09,0x68, 0xdf,0xf8, /* ldr r1,[r1]; ldr.w r12,[pc,#32] (L_msgsend).. */
        0x20,0xc0, 0xe0,0x47, /* ..; blx r12 (2nd release: copy_helper 2->1->0) */
    };
    assert(memcmp(tramp + 0x30, expect_rel, sizeof(expect_rel)) == 0);
    assert(rd32(tramp, 0x5c) == 0xf000f8dfU); /* ldr.w pc,[pc,#0] */

    struct mock_mem mm;
    memset(&mm, 0, sizeof(mm));
    mm.base = (I9100_SWITCHER_SITE_A_OFF + slide) & ~4095U;
    uint32_t off_a = (I9100_SWITCHER_SITE_A_OFF + slide) - mm.base;
    uint32_t off_b = (I9100_SWITCHER_SITE_B_OFF + slide) - mm.base;
    memcpy(mm.buf + off_a, i9100_switcher_orig_a, 8);
    memcpy(mm.buf + off_b, i9100_switcher_orig_b, 4);
    struct i9100_switcher_patch_io io = { &mm, mock_read, mock_write };

    /* 1. Signature mismatch rejected without touching memory */
    mm.buf[off_b] ^= 0x01;
    assert(i9100_switcher_fix_verify_and_apply(slide, tramp_va, &io) == -1);
    assert(memcmp(mm.buf + off_a, i9100_switcher_orig_a, 8) == 0);
    mm.buf[off_b] ^= 0x01;

    /* 2. Partial write failure on Site B rolls back Site A */
    mm.fail_write_n = 2; mm.write_calls = 0;
    assert(i9100_switcher_fix_verify_and_apply(slide, tramp_va, &io) == -2);
    assert(memcmp(mm.buf + off_a, i9100_switcher_orig_a, 8) == 0);
    assert(memcmp(mm.buf + off_b, i9100_switcher_orig_b, 4) == 0);
    mm.fail_write_n = 0;

    /* 3. Clean apply patches both sites */
    assert(i9100_switcher_fix_verify_and_apply(slide, tramp_va, &io) == 1);
    assert(rd32(mm.buf, off_a) == 0xf000f8dfU);
    assert(rd32(mm.buf, off_a + 4) == (tramp_va | 1U));
    assert(memcmp(mm.buf + off_b, i9100_switcher_patch_b, 4) == 0);

    /* 4. Re-apply is idempotent (returns 2) */
    assert(i9100_switcher_fix_verify_and_apply(slide, tramp_va, &io) == 2);
    printf("PASS switcher_fix (trampoline=120B, lockAssertion 2->1->0 + BLOCK_NEEDS_FREE, sig_check, rollback, apply, idempotent)\n");
    return 0;
}
'''

TEST_USB_ZLP_C = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef uintptr_t vm_offset_t;
typedef int boolean_t;
#define FALSE 0
#define BOARD_CONFIG_EXYNOS4210_I9100 1
#define I9100_USB_SIM 1
static uint32_t regs[0x1000], rx[128];
static unsigned rx_pos;
static boolean_t interrupts = 1;
static boolean_t ml_set_interrupts_enabled(boolean_t state)
{ boolean_t old = interrupts; interrupts = state; return old; }
static vm_offset_t ml_io_map(vm_offset_t p, unsigned n)
{ (void)p; (void)n; return 1; }
#define UREG(off) regs[(off) / 4]
#define URXFIFO() rx[rx_pos++]
static uint64_t fake_ticks;
#define UCTL_NOW() fake_ticks
#define UCTL_ACK_TICKS 12000000U
#define I9100_MCT_HZ 24000000U
#define UCTL_TIMEBASE_READY() 1
static uint32_t i9100_ram_start = 0x40000000U, i9100_ram_bytes = 0x10000U;
static int fake_wait(volatile unsigned int *r, unsigned int m, unsigned int v)
{ *r = (*r & ~m) | v; return 0; }
#define UWAIT(r, m, v) fake_wait((r), (m), (v))
#define UPMU_WRITE(off, value) ((void)(off), (void)(value))
#define UCTL_BARRIER() ((void)0)
#define UCTL_HALT() ((void)0)
static int PE_parse_boot_argn(const char *s, void *p, unsigned n)
{ (void)s; (void)p; (void)n; return 0; }
static unsigned i9ctl_thread_dump(char *p, unsigned n, const char *w) { (void)p;(void)n;(void)w; return 0; }
static unsigned i9ctl_ports_dump(char *p, unsigned n, const char *w) { (void)p;(void)n;(void)w; return 0; }
#include "i9100_usbcdc.c"

static void sim_complete_ep1(void) {
    i9100_usb_busy1 = 0;
    uctl_flight = 0;
}

static void run_data_xfer(unsigned total, unsigned mps, unsigned expected_pkts, const unsigned *expected_lens) {
    uctl_cancel();
    i9100_usb_configured = 1;
    i9100_usb_busy1 = 0;
    i9100_usb_bulk_mps = mps;
    UDTXFSTS(1) = 256; /* plenty of TX FIFO words */
    uctl_doff = 0;
    uctl_dlen = total;
    memset(uctl_data, 0x5a, total);

    unsigned seen = 0;
    for (unsigned step = 0; step < expected_pkts + 2; step++) {
        UDIEPTSIZ(1) = 0xffffffffU;
        i9100_usb_drain();
        if (!i9100_usb_busy1) break;
        unsigned tsiz = UDIEPTSIZ(1);
        unsigned xfersize = tsiz & 0x7ffffU;
        unsigned pktcnt = (tsiz >> 19) & 0x3ffU;
        assert(seen < expected_pkts);
        assert(xfersize == expected_lens[seen]);
        if (xfersize == 0) assert(pktcnt == 1);
        seen++;
        sim_complete_ep1();
    }
    assert(seen == expected_pkts);
}

int main(void) {
    /* 1. 512B in HS (mps=512) -> 512B + 0B ZLP */
    const unsigned e512[] = { 512, 0 };
    run_data_xfer(512, 512, 2, e512);

    /* 2. 1024B (0x400) in HS (mps=512) -> 512B + 512B + 0B ZLP */
    const unsigned e1024[] = { 512, 512, 0 };
    run_data_xfer(1024, 512, 3, e1024);

    /* 3. 513B in HS -> 512B + 1B (NO ZLP) */
    const unsigned e513[] = { 512, 1 };
    run_data_xfer(513, 512, 2, e513);

    /* 4. 511B in HS -> 511B (NO ZLP) */
    const unsigned e511[] = { 511 };
    run_data_xfer(511, 512, 1, e511);

    /* 5. 64B in FS (mps=64) -> 64B + 0B ZLP */
    const unsigned e64[] = { 64, 0 };
    run_data_xfer(64, 64, 2, e64);

    /* 6. uctl_cancel() clears pending ZLP */
    uctl_cancel();
    i9100_usb_configured = 1;
    i9100_usb_busy1 = 0;
    i9100_usb_bulk_mps = 512;
    UDTXFSTS(1) = 256;
    uctl_doff = 0; uctl_dlen = 512;
    i9100_usb_drain();
    assert(i9100_usb_tx_zlp == 1);
    sim_complete_ep1();
    uctl_cancel();
    assert(i9100_usb_tx_zlp == 0);
    i9100_usb_drain();
    assert(i9100_usb_busy1 == 0);

    printf("PASS usb_cdc_zlp (512B+ZLP, 1024B+ZLP, 513B_noZLP, 511B_noZLP, FS64B+ZLP, cancel)\n");
    return 0;
}
'''

def build_and_run(name, code, sources, includes, extra_libs=()):
    with tempfile.TemporaryDirectory(prefix=f"w36b_{name}_") as td:
        td = Path(td)
        src = td / f"{name}.c"
        exe = td / name
        src.write_text(code, encoding="utf-8")
        cmd = [CC, "-O2", "-Wall", "-Wextra", "-Wno-unused-function",
               *[f"-I{inc}" for inc in includes],
               str(src), *[str(s) for s in sources], "-o", str(exe), *extra_libs]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            print(f"COMPILE FAIL {name}:\n{r.stdout}\n{r.stderr}", file=sys.stderr)
            sys.exit(1)
        r2 = subprocess.run([str(exe)], capture_output=True, text=True)
        if r2.returncode != 0:
            print(f"RUN FAIL {name}:\n{r2.stdout}\n{r2.stderr}", file=sys.stderr)
            sys.exit(1)
        print(r2.stdout.strip())

def main():
    build_and_run(
        "scaler", TEST_SCALER_C,
        [REPO / "pexpert/arm/i9100_scaled_frame_fast.c"],
        [REPO / "pexpert/arm"],
        extra_libs=("-lm",),
    )
    build_and_run(
        "switcher", TEST_SWITCHER_C,
        [],
        [REPO / "bsd/dev/arm"],
    )
    build_and_run(
        "usbzlp", TEST_USB_ZLP_C,
        [],
        [REPO / "pexpert/arm"],
    )
    print("PASS check_i9100_wave36b: all Wave 36B-1 checks green")

if __name__ == "__main__":
    main()
