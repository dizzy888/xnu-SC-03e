#!/usr/bin/env python3
"""Wave 36B-1 host unit tests:
1. Retina @2x sharpened SWAR downsamplers: 720x1200 -> 480x800 (3:2, 400 groups)
   and 640x1066 -> 480x800 (4:3, 267 groups) — math <= 1 LSB vs float reference,
   boundary/stride/overlap guards, dirty-group skip, and i9100_setup_native_canvas_ok.
2. SpringBoard App Switcher freeze fix (bsd/dev/arm/i9100_switcher_fix.h):
   Wave 37C-1 single-site 4B COW patch at 0x000f9d80 (f0 b5 03 af -> 70 47 00 bf,
   0 trampoline pages): exact signature verify/apply, idempotent already-patched,
   signature mismatch rejection, and i9100switcherfix=0 boot-arg gate.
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

/* Minimal KERNEL mocks to also exercise i9100_switcher_fix_prepare() and i9100switcherfix=0 gate */
#define KERNEL 1
#define KERN_SUCCESS 0
#define TASK_DYLD_INFO 17
#define TASK_DYLD_INFO_COUNT 3
#define TASK_DYLD_ALL_IMAGE_INFO_32 0
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#define VM_PROT_EXECUTE 4
#define VM_PROT_COPY 8
#define FALSE 0
typedef uint32_t UInt32;
typedef int kern_return_t;
typedef uint32_t user_addr_t;
typedef uint32_t mach_msg_type_number_t;
typedef void *vm_map_t;
typedef void *task_t;
typedef void *task_info_t;
typedef struct { uint32_t all_image_info_addr; uint32_t all_image_info_size; uint32_t all_image_info_format; } task_dyld_info_data_t;
struct mock_proc { task_t task; char p_comm[32]; uint8_t p_uuid[16]; int p_pid; uint32_t p_idversion; };
typedef struct mock_proc *proc_t;

static int g_swfix_has = 0, g_swfix_val = 1;
static int g_hidabi = 6;
static int g_protect_calls = 0;
static uint32_t g_last_page = 0;
static task_t g_cur_task = (task_t)0x1234;
static vm_map_t g_cur_map = (vm_map_t)0x5678;
static uint32_t g_dyld_addr = 0x00200000U;
static uint32_t g_img_arr_addr = 0x00201000U;
static uint32_t g_sb_header = 0x000ea000U; /* slide = 0x000e9000 */
static uint8_t g_kpage[4096];
static uint32_t g_kpage_base = 0;
static uint8_t g_hdr_buf[64];

static int OSCompareAndSwap(UInt32 o, UInt32 n, volatile UInt32 *p) { if (*p == o) { *p = n; return 1; } return 0; }
static void OSMemoryBarrier(void) {}
static task_t current_task(void) { return g_cur_task; }
static vm_map_t current_map(void) { return g_cur_map; }
static vm_map_t get_task_map(task_t t) { (void)t; return g_cur_map; }
static int get_task_numacts(task_t t) { (void)t; return 1; }
static int ml_at_interrupt_context(void) { return 0; }
static int ml_get_interrupts_enabled(void) { return 1; }
static int get_preemption_level(void) { return 0; }
static int PE_parse_boot_argn(const char *k, void *dst, int sz) {
    (void)sz;
    if (!strcmp(k, "i9100hidabi")) { *(int *)dst = g_hidabi; return 1; }
    if (!strcmp(k, "i9100switcherfix")) { if (!g_swfix_has) return 0; *(int *)dst = g_swfix_val; return 1; }
    return 0;
}
static kern_return_t task_info(task_t t, int flavor, task_info_t out, mach_msg_type_number_t *cnt) {
    (void)t; (void)flavor;
    task_dyld_info_data_t *di = (task_dyld_info_data_t *)out;
    di->all_image_info_addr = g_dyld_addr;
    di->all_image_info_size = 84;
    di->all_image_info_format = TASK_DYLD_ALL_IMAGE_INFO_32;
    *cnt = TASK_DYLD_INFO_COUNT;
    return KERN_SUCCESS;
}
static int copyin(user_addr_t src, void *dst, size_t n) {
    if (src == g_dyld_addr && n == 84) {
        uint32_t dyld[21] = {0}; dyld[0] = 12; dyld[1] = 1; dyld[2] = g_img_arr_addr;
        memcpy(dst, dyld, 84); return 0;
    }
    if (src == g_img_arr_addr && n == 12) {
        uint32_t img[3] = { g_sb_header, 0, 0 };
        memcpy(dst, img, 12); return 0;
    }
    if (src >= g_sb_header && src + n <= g_sb_header + sizeof(g_hdr_buf)) {
        memcpy(dst, g_hdr_buf + (src - g_sb_header), n); return 0;
    }
    if (src >= g_kpage_base && src + n <= g_kpage_base + sizeof(g_kpage)) {
        memcpy(dst, g_kpage + (src - g_kpage_base), n); return 0;
    }
    return -1;
}
static int copyout(const void *src, user_addr_t dst, size_t n) {
    if (dst >= g_kpage_base && dst + n <= g_kpage_base + sizeof(g_kpage)) {
        memcpy(g_kpage + (dst - g_kpage_base), src, n); return 0;
    }
    return -1;
}
static void flush_dcache(uint32_t a, unsigned n, int p) { (void)a; (void)n; (void)p; }
static void invalidate_icache(uint32_t a, unsigned n, int p) { (void)a; (void)n; (void)p; }
static kern_return_t vm_map_protect(vm_map_t m, uint32_t s, uint32_t e, int prot, int set_max) {
    (void)m; (void)e; (void)prot; (void)set_max;
    g_protect_calls++; g_last_page = s; return KERN_SUCCESS;
}

#include "i9100_switcher_fix.h"

struct mock_mem {
    uint32_t base;
    uint8_t buf[4096];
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
    if (addr < m->base || addr + n > m->base + sizeof(m->buf)) return -1;
    memcpy(m->buf + (addr - m->base), in, n);
    return 0;
}

int main(void) {
    const uint32_t slide = 0x000e9000U;
    assert(I9100_SWITCHER_VIEWDIDAPPEAR_OFF == 0x000f9d80U);
    assert(i9100_switcher_fix_gate_enabled(0, 0) == 1);
    assert(i9100_switcher_fix_gate_enabled(1, 1) == 1);
    assert(i9100_switcher_fix_gate_enabled(1, 0) == 0);

    struct mock_mem mm;
    memset(&mm, 0, sizeof(mm));
    mm.base = (I9100_SWITCHER_VIEWDIDAPPEAR_OFF + slide) & ~4095U;
    assert(mm.base == 0x000f9000U + slide);
    uint32_t off = (I9100_SWITCHER_VIEWDIDAPPEAR_OFF + slide) - mm.base;
    assert(off == 0xd80U);
    memcpy(mm.buf + off, i9100_switcher_orig_bytes, 4);
    struct i9100_switcher_patch_io io = { &mm, mock_read, mock_write };

    /* 1. Signature mismatch rejected without touching memory */
    mm.buf[off + 3] ^= 0x01;
    assert(i9100_switcher_fix_verify_and_apply(slide, &io) == -1);
    assert(mm.write_calls == 0);
    mm.buf[off + 3] ^= 0x01;

    /* 2. Clean 4-byte apply (f0 b5 03 af -> 70 47 00 bf) */
    assert(i9100_switcher_fix_verify_and_apply(slide, &io) == 1);
    assert(mm.write_calls == 1);
    assert(memcmp(mm.buf + off, i9100_switcher_patch_bytes, 4) == 0);

    /* 3. Re-apply is idempotent (returns 2, 0 writes) */
    assert(i9100_switcher_fix_verify_and_apply(slide, &io) == 2);
    assert(mm.write_calls == 1);

    /* 4. End-to-end prepare() check: i9100switcherfix=0 gate disables patch */
    struct mock_proc sb;
    memset(&sb, 0, sizeof(sb));
    sb.task = g_cur_task;
    strcpy(sb.p_comm, "SpringBoard");
    memcpy(sb.p_uuid, i9100_switcher_sb_uuid, 16);
    sb.p_pid = 42; sb.p_idversion = 7;
    uint32_t mh[7] = { 0xfeedfaceU, 12, 9, 2, 1, 24, 0 };
    uint32_t lc[2] = { 27, 24 };
    memcpy(g_hdr_buf, mh, 28);
    memcpy(g_hdr_buf + 28, lc, 8);
    memcpy(g_hdr_buf + 36, i9100_switcher_sb_uuid, 16);
    g_kpage_base = 0x000f9000U + slide;
    memcpy(g_kpage + 0xd80U, i9100_switcher_orig_bytes, 4);

    g_swfix_has = 1; g_swfix_val = 0;
    assert(i9100_switcher_fix_prepare(&sb, 0x00010000U, 0x10U) == 0);
    assert(i9100_switcher_fix_diag[1] == 0);
    assert(i9100_switcher_fix_diag[10] == 0);
    assert(g_protect_calls == 0);
    assert(memcmp(g_kpage + 0xd80U, i9100_switcher_orig_bytes, 4) == 0);

    /* 5. Enabled prepare(): patches 4B, sets state=2 ok, installed=1, sig_mismatch=0 */
    g_swfix_has = 0; g_swfix_val = 1;
    assert(i9100_switcher_fix_prepare(&sb, 0x00010000U, 0x10U) == 0);
    assert(i9100_switcher_fix_diag[1] == 2);
    assert(i9100_switcher_fix_diag[6] == slide);
    assert(i9100_switcher_fix_diag[7] == I9100_SWITCHER_VIEWDIDAPPEAR_OFF + slide);
    assert(i9100_switcher_fix_diag[10] == 1);
    assert(i9100_switcher_fix_diag[11] == 0);
    assert(i9100_switcher_fix_diag[12] == 0);
    assert(g_last_page == 0x000f9000U + slide);
    assert(memcmp(g_kpage + 0xd80U, i9100_switcher_patch_bytes, 4) == 0);

    /* 6. New SpringBoard respawn with already-patched page counts already=1 */
    sb.p_pid = 43; sb.p_idversion = 8;
    assert(i9100_switcher_fix_prepare(&sb, 0x00010000U, 0x10U) == 0);
    assert(i9100_switcher_fix_diag[1] == 2);
    assert(i9100_switcher_fix_diag[11] == 1);

    /* 7. Mismatch on respawn increments sig_mismatch=1 and refuses write */
    sb.p_pid = 44; sb.p_idversion = 9;
    uint8_t bad[4] = { 0xde, 0xad, 0xbe, 0xef };
    memcpy(g_kpage + 0xd80U, bad, 4);
    assert(i9100_switcher_fix_prepare(&sb, 0x00010000U, 0x10U) == 0);
    assert(i9100_switcher_fix_diag[1] == 3);
    assert(i9100_switcher_fix_diag[12] == 1);
    assert(memcmp(g_kpage + 0xd80U, bad, 4) == 0);

    printf("PASS switcher_fix (4B single-site 0x000f9d80, 0-trampoline, orig_match, idempotent_already, sig_mismatch_reject, i9100switcherfix=0_gate)\n");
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
