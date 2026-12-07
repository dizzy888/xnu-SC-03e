#!/usr/bin/env python3
"""Wave 39B host test: MAX8997 LDO17 + GPK2[0,1,3,4,5,6] anti-back-powering POR
mask protection (GPK2[2] ALS SDA & GPK2[7] invariant) and two-pass POR state machine."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7",
         sys.executable, "-B", __file__, *sys.argv[1:]],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

REPO = Path(__file__).resolve().parents[1]
PLATFORM = REPO / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform"

# 1. Static integration & extract-marker invariants
sd_cpp = (PLATFORM / "IOS7I9100SDMMC.cpp").read_text(encoding="utf-8")
assert '#include "i9100_sd_por.h"' in sd_cpp
assert "struct i9100_sd_por_diag i9100_sd_por_diag;" in sd_cpp
assert ">>> i9100_sd2_gpio2_setup extract begin >>>" in sd_cpp
assert "<<< i9100_sd2_gpio2_setup extract end <<<" in sd_cpp
assert "writeMMIO16(this, 0x2c, 0);" in sd_cpp
assert "writeMMIO8(this, 0x29, 0x00);" in sd_cpp
assert "i9100_sd_por_probe_with_retry(&porOps, &i9100_sd_por_diag)" in sd_cpp
assert "porCardAbsent" in sd_cpp

HARNESS = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "i9100_sd_por.h"

#define MAX_EVENTS 128
enum EvKind {
    EV_STOP_HOST = 1,
    EV_DRAIN_GPK2,
    EV_RESTORE_GPK2,
    EV_PMIC_BEGIN,
    EV_PMIC_READ,
    EV_PMIC_WRITE,
    EV_PMIC_END,
    EV_DELAY,
    EV_RESET_CARD,
    EV_PROBE
};

struct Event {
    int kind;
    uint32_t a, b;
};

struct MockCtx {
    uint32_t gpio[64];
    uint8_t ldo17;
    int pmic_begin_rc;
    int drain_rc;
    int sticky_ldo17_off;
    int card_absent;
    int eject_after_pass1;
    int probe_call;
    int p_rc[4];
    int p_sdhc[4];
    uint32_t p_ocr[4];
    uint64_t p_sectors[4];
    struct Event ev[MAX_EVENTS];
    int nev;
};

static void push_ev(struct MockCtx *m, int kind, uint32_t a, uint32_t b) {
    assert(m->nev < MAX_EVENTS);
    m->ev[m->nev].kind = kind;
    m->ev[m->nev].a = a;
    m->ev[m->nev].b = b;
    m->nev++;
}

static void m_stop_host(void *v) { push_ev(v, EV_STOP_HOST, 0, 0); }

static int m_drain_gpk2(void *v, uint32_t *sc, uint32_t *sd, uint32_t *sp,
                        uint32_t *dc, uint32_t *dd, uint32_t *dp) {
    struct MockCtx *m = v;
    push_ev(m, EV_DRAIN_GPK2, 0, 0);
    if (m->drain_rc != 0) return m->drain_rc;
    i9100_sd_gpk2_drain_apply(m->gpio, sc, sd, sp, dc, dd, dp);
    return 0;
}

static int m_restore_gpk2(void *v, uint32_t *rc, uint32_t *rd, uint32_t *rp) {
    struct MockCtx *m = v;
    push_ev(m, EV_RESTORE_GPK2, 0, 0);
    m->gpio[I9100_GPK2_CON_OFF] = (m->gpio[I9100_GPK2_CON_OFF] & ~0x0ffff0ffU) | 0x02222022U;
    m->gpio[I9100_GPK2_PUD_OFF] = (m->gpio[I9100_GPK2_PUD_OFF] & ~0x3fcfU) | 0x3fc0U;
    *rc = m->gpio[I9100_GPK2_CON_OFF];
    *rd = m->gpio[I9100_GPK2_DAT_OFF];
    *rp = m->gpio[I9100_GPK2_PUD_OFF];
    return 0;
}

static int m_pmic_begin(void *v) {
    struct MockCtx *m = v;
    push_ev(m, EV_PMIC_BEGIN, 0, 0);
    return m->pmic_begin_rc;
}

static int m_pmic_read(void *v, uint8_t reg, uint8_t *val) {
    struct MockCtx *m = v;
    assert(reg == I9100_MAX8997_LDO17_REG);
    *val = m->ldo17;
    push_ev(m, EV_PMIC_READ, reg, *val);
    return 0;
}

static int m_pmic_write(void *v, uint8_t reg, uint8_t val) {
    struct MockCtx *m = v;
    assert(reg == I9100_MAX8997_LDO17_REG);
    push_ev(m, EV_PMIC_WRITE, reg, val);
    if (val == I9100_MAX8997_LDO17_OFF && m->sticky_ldo17_off) {
        m->ldo17 = 0xecU; /* simulate failed disable */
    } else {
        m->ldo17 = val;
    }
    return 0;
}

static void m_pmic_end(void *v) { push_ev(v, EV_PMIC_END, 0, 0); }
static void m_delay_us(void *v, uint32_t us) { push_ev(v, EV_DELAY, us, 0); }
static void m_reset_card(void *v) { push_ev(v, EV_RESET_CARD, 0, 0); }

static int m_probe_card(void *v, int *sdhc, uint32_t *ocr, uint64_t *sec) {
    struct MockCtx *m = v;
    int idx = m->probe_call++;
    assert(idx < 4);
    push_ev(m, EV_PROBE, (uint32_t)idx, 0);
    *sdhc = m->p_sdhc[idx];
    *ocr = m->p_ocr[idx];
    *sec = m->p_sectors[idx];
    if (idx == 0 && m->eject_after_pass1) {
        m->card_absent = 1;
    }
    return m->p_rc[idx];
}

static int m_card_absent(void *v) {
    struct MockCtx *m = v;
    return m->card_absent;
}

static struct i9100_sd_por_ops make_ops(struct MockCtx *m) {
    struct i9100_sd_por_ops ops = {
        m, m_stop_host, m_drain_gpk2, m_restore_gpk2,
        m_pmic_begin, m_pmic_read, m_pmic_write, m_pmic_end,
        m_delay_us, m_reset_card, m_probe_card, m_card_absent
    };
    return ops;
}

static void test_gpk2_mask_invariance(void) {
    uint32_t gpio[64];
    unsigned cases = 0;
    for (uint32_t p2_con = 0; p2_con < 16; p2_con++) {
        for (uint32_t p7_con = 0; p7_con < 16; p7_con++) {
            for (uint32_t p2_dat = 0; p2_dat < 2; p2_dat++) {
                for (uint32_t p7_dat = 0; p7_dat < 2; p7_dat++) {
                    for (uint32_t p2_pud = 0; p2_pud < 4; p2_pud++) {
                        for (uint32_t p7_pud = 0; p7_pud < 4; p7_pud++) {
                            memset(gpio, 0, sizeof(gpio));
                            uint32_t init_con = 0x02222022U | (p2_con << 8) | (p7_con << 28);
                            uint32_t init_dat = 0xdeadbe00U | 0x7bU | (p2_dat << 2) | (p7_dat << 7);
                            uint32_t init_pud = 0xabcd0000U | 0x3fcfU | (p2_pud << 4) | (p7_pud << 14);
                            gpio[I9100_GPK2_CON_OFF] = init_con;
                            gpio[I9100_GPK2_DAT_OFF] = init_dat;
                            gpio[I9100_GPK2_PUD_OFF] = init_pud;

                            uint32_t sc = 0, sd = 0, sp = 0, dc = 0, dd = 0, dp = 0;
                            i9100_sd_gpk2_drain_apply(gpio, &sc, &sd, &sp, &dc, &dd, &dp);

                            assert(sc == init_con && sd == init_dat && sp == init_pud);
                            /* Protected GPK2[2] (ALS SDA) & GPK2[7] + upper bits MUST be 100% invariant */
                            assert((dc & 0xf0000f00U) == (init_con & 0xf0000f00U));
                            assert((dd & 0xffffff84U) == (init_dat & 0xffffff84U));
                            assert((dp & 0xffffc030U) == (init_pud & 0xffffc030U));
                            /* SD2 pins {0,1,3,4,5,6} MUST be Output Low, Pull-None */
                            assert((dc & I9100_GPK2_SD2_CON_MASK) == I9100_GPK2_SD2_CON_OUT);
                            assert((dd & I9100_GPK2_SD2_DAT_MASK) == 0U);
                            assert((dp & I9100_GPK2_SD2_PUD_MASK) == 0U);
                            cases++;
                        }
                    }
                }
            }
        }
    }
    assert(cases == 16384U);
}

static void test_pass1_64gb_order(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.gpio[I9100_GPK2_CON_OFF] = 0xa2222522U; /* pin7=0xa, pin2=0x5 */
    m.gpio[I9100_GPK2_DAT_OFF] = 0x000000ffU; /* pin7=1, pin2=1, SD2=1 */
    m.gpio[I9100_GPK2_PUD_OFF] = 0x0000fff0U; /* pin7=3, pin2=3 */
    m.ldo17 = 0xecU;
    m.p_rc[0] = 0; m.p_sdhc[0] = 1; m.p_ocr[0] = 0xc0ff8000U; m.p_sectors[0] = 122152960ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.magic == I9100_SD_POR_DIAG_MAGIC);
    assert(d.por_runs == 1U && d.por_ok_runs == 1U);
    assert(d.deep_retry_triggered == 0U);
    assert(d.last_off_delay_us == 100000U);
    assert(d.ldo17_before == 0xecU && d.ldo17_off == 0x2cU && d.ldo17_on == 0xecU && d.ldo17_verified == 1U);
    assert(d.pass1_sdhc == 1U && d.pass1_sectors_lo == 122152960U && d.pass1_sectors_hi == 0U);
    /* Verify strict sequence ordering */
    assert(m.nev == 13);
    assert(m.ev[0].kind == EV_STOP_HOST);
    assert(m.ev[1].kind == EV_DRAIN_GPK2);
    assert(m.ev[2].kind == EV_PMIC_BEGIN);
    assert(m.ev[3].kind == EV_PMIC_READ && m.ev[3].b == 0xecU);
    assert(m.ev[4].kind == EV_PMIC_WRITE && m.ev[4].b == 0x2cU);
    assert(m.ev[5].kind == EV_PMIC_READ && m.ev[5].b == 0x2cU);
    assert(m.ev[6].kind == EV_DELAY && m.ev[6].a == 100000U);
    assert(m.ev[7].kind == EV_PMIC_WRITE && m.ev[7].b == 0xecU);
    assert(m.ev[8].kind == EV_PMIC_READ && m.ev[8].b == 0xecU);
    assert(m.ev[9].kind == EV_PMIC_END);
    assert(m.ev[10].kind == EV_DELAY && m.ev[10].a == 25000U);
    assert(m.ev[11].kind == EV_RESTORE_GPK2);
    assert(m.ev[12].kind == EV_PROBE && m.ev[12].a == 0U);
    /* Protected pins still untouched after drain + restore */
    assert((m.gpio[I9100_GPK2_CON_OFF] & 0xf0000f00U) == 0xa0000500U);
    assert((m.gpio[I9100_GPK2_DAT_OFF] & 0x84U) == 0x84U);
    assert((m.gpio[I9100_GPK2_PUD_OFF] & 0xc030U) == 0xc030U);
}

static void test_deep_retry_recovers_64gb(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.ldo17 = 0xecU;
    m.p_rc[0] = 0; m.p_sdhc[0] = 0; m.p_ocr[0] = 0x80ff8080U; m.p_sectors[0] = 3904512ULL;
    m.p_rc[1] = 0; m.p_sdhc[1] = 1; m.p_ocr[1] = 0xc0ff8000U; m.p_sectors[1] = 122152960ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.por_runs == 2U && d.por_ok_runs == 2U);
    assert(d.deep_retry_triggered == 1U);
    assert(d.last_off_delay_us == 250000U);
    assert(d.pass1_sdhc == 0U && d.pass1_sectors_lo == 3904512U);
    assert(d.pass2_sdhc == 1U && d.pass2_sectors_lo == 122152960U);
    assert(m.probe_call == 2);
    int saw_reset = 0, saw_250ms = 0;
    for (int i = 0; i < m.nev; i++) {
        if (m.ev[i].kind == EV_RESET_CARD) saw_reset++;
        if (m.ev[i].kind == EV_DELAY && m.ev[i].a == 250000U) saw_250ms++;
    }
    assert(saw_reset == 1 && saw_250ms == 1);
}

static void test_persistent_2gb_bounded_retry(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.ldo17 = 0xecU;
    m.p_rc[0] = 0; m.p_sdhc[0] = 0; m.p_ocr[0] = 0x80ff8080U; m.p_sectors[0] = 3904512ULL;
    m.p_rc[1] = 0; m.p_sdhc[1] = 0; m.p_ocr[1] = 0x80ff8080U; m.p_sectors[1] = 3904512ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.por_runs == 2U && d.deep_retry_triggered == 1U);
    assert(m.probe_call == 2); /* max 1 retry, never loops */
}

static void test_pass1_fail_recovers_pass2(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.ldo17 = 0xecU;
    m.p_rc[0] = -1; m.p_sdhc[0] = 0; m.p_ocr[0] = 0; m.p_sectors[0] = 0;
    m.p_rc[1] = 0;  m.p_sdhc[1] = 1; m.p_ocr[1] = 0xc0ff8000U; m.p_sectors[1] = 122152960ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.por_runs == 2U && d.deep_retry_triggered == 1U);
    assert(d.pass1_rc == -1 && d.pass2_rc == 0);
}

static void test_pmic_unavailable_still_restores_gpk2(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.pmic_begin_rc = -1;
    m.p_rc[0] = 0; m.p_sdhc[0] = 1; m.p_ocr[0] = 0xc0ff8000U; m.p_sectors[0] = 122152960ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.por_runs == 1U && d.por_ok_runs == 0U && d.ldo17_verified == 0U);
    assert((m.gpio[I9100_GPK2_CON_OFF] & 0x0ffff0ffU) == 0x02222022U);
}

static void test_sticky_off_unverified_still_restores(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.ldo17 = 0xecU;
    m.sticky_ldo17_off = 1;
    m.p_rc[0] = 0; m.p_sdhc[0] = 1; m.p_ocr[0] = 0xc0ff8000U; m.p_sectors[0] = 122152960ULL;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == 0);
    assert(d.ldo17_verified == 0U && d.por_ok_runs == 0U && d.ldo17_off == 0xecU && d.ldo17_on == 0xecU);
    assert((m.gpio[I9100_GPK2_CON_OFF] & 0x0ffff0ffU) == 0x02222022U);
}

static void test_drain_gate_reject_aborts_cleanly(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.drain_rc = -621;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == -621);
    assert(d.por_runs == 0U && m.probe_call == 0);
}

static void test_empty_slot_fast_exit(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.card_absent = 1;
    m.ldo17 = 0xecU;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == -5);
    assert(d.card_absent == 1U && d.por_runs == 0U && d.deep_retry_triggered == 0U);
    assert(m.probe_call == 0 && m.nev == 0);
}

static void test_hot_eject_skips_deep_retry(void) {
    struct MockCtx m;
    struct i9100_sd_por_diag d;
    memset(&m, 0, sizeof(m));
    memset(&d, 0, sizeof(d));
    m.ldo17 = 0xecU;
    m.eject_after_pass1 = 1;
    m.p_rc[0] = -1;

    struct i9100_sd_por_ops ops = make_ops(&m);
    int rc = i9100_sd_por_probe_with_retry(&ops, &d);
    assert(rc == -1);
    assert(d.card_absent == 1U && d.por_runs == 1U && d.deep_retry_triggered == 0U);
    assert(m.probe_call == 1);
}

int main(void) {
    test_gpk2_mask_invariance();
    test_pass1_64gb_order();
    test_deep_retry_recovers_64gb();
    test_persistent_2gb_bounded_retry();
    test_pass1_fail_recovers_pass2();
    test_pmic_unavailable_still_restores_gpk2();
    test_sticky_off_unverified_still_restores();
    test_drain_gate_reject_aborts_cleanly();
    test_empty_slot_fast_exit();
    test_hot_eject_skips_deep_retry();
    printf("PASS i9100_sd_por: 10/10 cases (16384x GPK2[2,7] mask invariance, LDO17 POR order, 250ms deep retry, empty-slot fast exit, hot-eject skip, PMIC/gate fault isolation)\n");
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="i9100_sd_por_test_") as td:
    td_path = Path(td)
    src = td_path / "test.c"
    exe = td_path / "test"
    src.write_text(HARNESS, encoding="utf-8")
    cmd = [
        "clang", "-std=c99", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        "-fno-pie", "-no-pie", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
        f"-I{PLATFORM}", str(src), "-o", str(exe),
    ]
    r = subprocess.run(cmd, text=True, capture_output=True)
    if r.returncode != 0:
        print(r.stdout + r.stderr, file=sys.stderr)
        sys.exit(r.returncode)
    run = subprocess.run([str(exe)], text=True, capture_output=True)
    if run.returncode != 0:
        print(run.stdout + run.stderr, file=sys.stderr)
        sys.exit(run.returncode)
    print(run.stdout.strip())
