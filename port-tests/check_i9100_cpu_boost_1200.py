#!/usr/bin/env python3
"""Host unit test for Wave 33A-1 Exynos 4210 safe 800->1200 MHz APLL boost."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

if os.environ.get("I9100_CPU_CAPPED") != "1":
    os.execvpe(
        "taskset",
        ["taskset", "-c", "0-13", "nice", "-n10", "ionice", "-c2", "-n7",
         sys.executable, "-B", __file__],
        dict(os.environ, I9100_CPU_CAPPED="1"),
    )

repo = Path(__file__).resolve().parents[1]

# Source-level gate check: default OFF (boot-arg i9100cpu1200=1 required)
power_cpp = (repo / "iokit/Drivers/KernelBuiltIn/ARM/AppleARMPlatform/IOS7I9100Power.cpp").read_text(encoding="utf-8")
assert 'PE_parse_boot_argn("i9100cpu1200"' in power_cpp, "Missing i9100cpu1200 boot-arg gate"
assert "i9100_cpu_boost_1200mhz(&hw);" in power_cpp, "Missing i9100_cpu_boost_1200mhz call after PMIC init"

makefile_arm = (repo / "osfmk/conf/Makefile.arm").read_text(encoding="utf-8")
for obj in ("vm_fault.o", "sched_prim.o", "ipc_kmsg.o", "ipc_mqueue.o", "ipc_port.o", "pmap.o"):
    line = f"{obj}_CFLAGS_ADD += -O2 -msoft-float -mfpu=none -fno-stack-protector"
    assert line in makefile_arm, f"Missing Batch B O2 rule: {line}"

code = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "i9100_cpu_hw_diag.h"

struct MockHw {
    /* PMIC state */
    uint8_t buck1;
    int fail_pmic_read;
    int fail_pmic_write;
    int fail_pmic_verify_read;
    uint8_t verify_override;
    int use_verify_override;
    unsigned pmic_reads;
    unsigned pmic_writes;
    unsigned delay_calls;
    unsigned last_delay_us;

    /* CMU state */
    uint32_t apll_lock;
    uint32_t apll_con0;
    uint32_t clk_src_cpu;
    uint32_t clk_mux_stat_cpu;
    uint32_t clk_div_cpu0;
    uint32_t clk_div_cpu1;
    uint32_t clk_div_stat_cpu0;
    uint32_t clk_div_stat_cpu1;
    unsigned cmu_writes;

    /* Failure injection */
    int timeout_mux_mpll;
    int timeout_apll_lock;
    int timeout_div0;
    int timeout_div1;
    int timeout_mux_apll;

    /* IRQ tracking */
    uint32_t irq_enabled;
    unsigned irq_disable_count;
    unsigned irq_restore_count;
    int saw_cmu_write_with_irq_enabled;
    int saw_pmic_op_with_irq_disabled;

    /* Transition trace */
    unsigned seq_idx;
    char seq[32];
};

static void record(struct MockHw *m, char tag) {
    if (m->seq_idx + 1U < sizeof(m->seq)) {
        m->seq[m->seq_idx++] = tag;
        m->seq[m->seq_idx] = '\0';
    }
}

static void mock_init(struct MockHw *m, uint8_t buck1) {
    memset(m, 0, sizeof(*m));
    m->buck1 = buck1;
    /* Realistic S-Boot 800 MHz baseline from Wave 32C live readback */
    m->apll_lock = 0x00000708U;
    m->apll_con0 = 0xA0C80601U; /* EN=1, LOCKED=1, M=200, P=6, S=1 -> 800 MHz */
    m->clk_src_cpu = 0x00000001U; /* MUX_CORE=0 (APLL), MUX_APLL=1 */
    m->clk_mux_stat_cpu = 0x00010002U; /* bits[18:16]=1 (MOUTAPLL) */
    m->clk_div_cpu0 = 0x01133730U;
    m->clk_div_cpu1 = 0x00000003U;
    m->clk_div_stat_cpu0 = 0U;
    m->clk_div_stat_cpu1 = 0U;
    m->irq_enabled = 1U;
}

static int mock_pmic_read(void *c, unsigned reg, uint8_t *val) {
    struct MockHw *m = (struct MockHw *)c;
    assert(reg == I9100_MAX8997_REG_BUCK1DVS1);
    if (!m->irq_enabled) m->saw_pmic_op_with_irq_disabled = 1;
    m->pmic_reads++;
    if (m->pmic_reads == 1U && m->fail_pmic_read) return 0;
    if (m->pmic_reads >= 2U && m->fail_pmic_verify_read) return 0;
    if (m->pmic_reads >= 2U && m->use_verify_override) {
        *val = m->verify_override;
        record(m, 'V');
        return 1;
    }
    *val = m->buck1;
    record(m, m->pmic_reads == 1U ? 'R' : 'V');
    return 1;
}

static int mock_pmic_write(void *c, unsigned reg, uint8_t val) {
    struct MockHw *m = (struct MockHw *)c;
    assert(reg == I9100_MAX8997_REG_BUCK1DVS1);
    if (!m->irq_enabled) m->saw_pmic_op_with_irq_disabled = 1;
    m->pmic_writes++;
    if (m->fail_pmic_write) return 0;
    m->buck1 = val;
    record(m, 'W');
    return 1;
}

static uint32_t mock_cmu_read(void *c, unsigned off) {
    struct MockHw *m = (struct MockHw *)c;
    switch (off) {
    case I9100_CMU_APLL_LOCK_OFF: return m->apll_lock;
    case I9100_CMU_APLL_CON0_OFF: return m->apll_con0;
    case I9100_CMU_CLK_SRC_CPU_OFF: return m->clk_src_cpu;
    case I9100_CMU_CLK_MUX_STAT_CPU_OFF: return m->clk_mux_stat_cpu;
    case I9100_CMU_CLK_DIV_CPU0_OFF: return m->clk_div_cpu0;
    case I9100_CMU_CLK_DIV_CPU1_OFF: return m->clk_div_cpu1;
    case I9100_CMU_CLK_DIV_STAT_CPU0_OFF: return m->clk_div_stat_cpu0;
    case I9100_CMU_CLK_DIV_STAT_CPU1_OFF: return m->clk_div_stat_cpu1;
    default: assert(0 && "Unexpected CMU read offset"); return 0;
    }
}

static void mock_cmu_write(void *c, unsigned off, uint32_t val) {
    struct MockHw *m = (struct MockHw *)c;
    if (m->irq_enabled) m->saw_cmu_write_with_irq_enabled = 1;
    m->cmu_writes++;
    switch (off) {
    case I9100_CMU_APLL_LOCK_OFF:
        m->apll_lock = val;
        record(m, 'L');
        break;
    case I9100_CMU_APLL_CON0_OFF:
        m->apll_con0 = val;
        if (val == I9100_APLL_CON0_1200MHZ && !m->timeout_apll_lock) {
            m->apll_con0 |= I9100_APLL_CON0_LOCKED_BIT;
        }
        record(m, 'P');
        break;
    case I9100_CMU_CLK_SRC_CPU_OFF:
        m->clk_src_cpu = val;
        if (val & I9100_CLK_SRC_MUX_CORE_SEL) {
            if (!m->timeout_mux_mpll) {
                m->clk_mux_stat_cpu = (m->clk_mux_stat_cpu & ~(0x7U << 16)) | (0x2U << 16);
            }
            record(m, 'M');
        } else {
            if (!m->timeout_mux_apll) {
                m->clk_mux_stat_cpu = (m->clk_mux_stat_cpu & ~(0x7U << 16)) | (0x1U << 16);
            }
            record(m, 'A');
        }
        break;
    case I9100_CMU_CLK_DIV_CPU0_OFF:
        m->clk_div_cpu0 = val;
        m->clk_div_stat_cpu0 = ((val == I9100_CLK_DIV_CPU0_1200MHZ || val == I9100_CLK_DIV_CPU0_400MHZ) && m->timeout_div0) ? 1U : 0U;
        record(m, '0');
        break;
    case I9100_CMU_CLK_DIV_CPU1_OFF:
        m->clk_div_cpu1 = val;
        m->clk_div_stat_cpu1 = (val == I9100_CLK_DIV_CPU1_1200MHZ && m->timeout_div1) ? 1U : 0U;
        record(m, '1');
        break;
    default:
        assert(0 && "Unexpected CMU write offset");
    }
}

static void mock_delay_us(void *c, unsigned us) {
    struct MockHw *m = (struct MockHw *)c;
    m->delay_calls++;
    m->last_delay_us = us;
    record(m, 'D');
}

static uint32_t mock_irq_disable(void *c) {
    struct MockHw *m = (struct MockHw *)c;
    uint32_t prev = m->irq_enabled;
    m->irq_enabled = 0U;
    m->irq_disable_count++;
    record(m, 'i');
    return prev;
}

static void mock_irq_restore(void *c, uint32_t prev) {
    struct MockHw *m = (struct MockHw *)c;
    m->irq_enabled = prev;
    m->irq_restore_count++;
    record(m, 'I');
}

static struct I9100CpuBoostIo make_io(struct MockHw *m) {
    struct I9100CpuBoostIo io = {
        m, mock_pmic_read, mock_pmic_write,
        mock_cmu_read, mock_cmu_write, mock_delay_us,
        mock_irq_disable, mock_irq_restore, 16U
    };
    return io;
}

static void init_diag(struct I9100CpuHwDiag *d) {
    memset(d, 0, sizeof(*d));
    d->magic = I9100_CPU_HW_DIAG_MAGIC;
    d->version = I9100_CPU_HW_DIAG_VERSION;
    d->apll_con0 = 0xA0C80601U;
    d->clk_src_cpu = 1U;
    d->clk_div_cpu0 = 0x01133730U;
    d->apll_fout_mhz = 800U;
    d->armclk_mhz = 800U;
}

int main(void) {
    /* 0. Struct ABI compatibility & register constant sanity */
    assert(__builtin_offsetof(struct I9100CpuHwDiag, reserved) == 0x3CU);
    assert(__builtin_offsetof(struct I9100CpuHwDiag, boost_enabled) == 0x40U);
    assert(__builtin_offsetof(struct I9100CpuHwDiag, armclk_after_mhz) == 0x60U);
    assert(sizeof(struct I9100CpuHwDiag) == 116U);
    assert(I9100_MAX8997_BUCK1_1250MV == 0x18U);
    assert(I9100_MAX8997_BUCK1_1275MV == 0x19U);
    assert(I9100_APLL_LOCK_1200MHZ == 0x00000384U);
    assert(I9100_APLL_CON0_1200MHZ == 0x80960301U);
    assert(I9100_CLK_DIV_CPU0_1200MHZ == 0x07143730U);
    assert(I9100_CLK_DIV_CPU1_1200MHZ == 0x00000005U);

    /* 1. Default OFF (not invoked): diag retains 800 MHz and boost_enabled=0 */
    struct I9100CpuHwDiag d;
    init_diag(&d);
    assert(d.boost_enabled == 0U && d.boost_stage == 0U && d.armclk_mhz == 800U);

    /* 2. PMIC read failure: safe abort, 0 CMU writes, 800 MHz preserved */
    struct MockHw m;
    mock_init(&m, 0x12U);
    m.fail_pmic_read = 1;
    init_diag(&d);
    struct I9100CpuBoostIo io = make_io(&m);
    int rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_PMIC_READ_FAIL);
    assert(d.boost_enabled == 1U && d.boost_stage == I9100_CPU_BOOST_STAGE_PMIC_READ);
    assert(d.boost_rc == I9100_CPU_BOOST_RC_PMIC_READ_FAIL);
    assert(m.cmu_writes == 0U && m.pmic_writes == 0U && m.irq_enabled == 1U);

    /* 3. PMIC write failure: safe abort, 0 CMU writes */
    mock_init(&m, 0x12U);
    m.fail_pmic_write = 1;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_PMIC_WRITE && d.buck1_before == 0x12U);
    assert(m.cmu_writes == 0U && m.delay_calls == 0U && m.irq_enabled == 1U);

    /* 4. PMIC verify mismatch: safe abort, 0 CMU writes */
    mock_init(&m, 0x12U);
    m.use_verify_override = 1;
    m.verify_override = 0x18U;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_PMIC_VERIFY);
    assert(d.buck1_before == 0x12U && d.buck1_after == 0x18U);
    assert(m.cmu_writes == 0U && m.delay_calls == 0U && m.irq_enabled == 1U);

    /* 5. Normal boost: 0x12 (1.10V) -> 0x19 (1.275V), 200us settle, MPLL -> 1200MHz -> DIV -> APLL */
    mock_init(&m, 0x12U);
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_OK);
    assert(d.boost_enabled == 1U && d.boost_stage == I9100_CPU_BOOST_STAGE_DONE && d.boost_rc == 0U);
    assert(d.buck1_before == 0x12U && d.buck1_after == 0x19U);
    assert(m.delay_calls == 1U && m.last_delay_us == 200U);
    assert(d.apll_after == (I9100_APLL_CON0_1200MHZ | I9100_APLL_CON0_LOCKED_BIT));
    assert(d.div0_after == I9100_CLK_DIV_CPU0_1200MHZ);
    assert(d.div1_after == I9100_CLK_DIV_CPU1_1200MHZ);
    assert(d.armclk_after_mhz == 1200U && d.armclk_mhz == 800U);
    assert(m.irq_enabled == 1U && m.irq_disable_count == 1U && m.irq_restore_count == 1U);
    assert(!m.saw_cmu_write_with_irq_enabled && !m.saw_pmic_op_with_irq_disabled);
    assert(strcmp(m.seq, "RWVDiMLP01AI") == 0);

    /* 6. Already >= 0x19 (1.275V): skips redundant PMIC write/delay, still boosts to 1200 MHz */
    mock_init(&m, 0x19U);
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == 0 && d.buck1_before == 0x19U && d.buck1_after == 0x19U);
    assert(m.pmic_writes == 0U && m.delay_calls == 0U && d.armclk_after_mhz == 1200U);
    assert(strcmp(m.seq, "RiMLP01AI") == 0);

    /* 7. Timeout rollback: MUX_TO_MPLL */
    mock_init(&m, 0x18U);
    m.timeout_mux_mpll = 1;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_MUX_TO_MPLL);
    assert(m.clk_src_cpu == 1U && m.apll_con0 == 0xA0C80601U && m.irq_enabled == 1U);

    /* 8. Timeout rollback: APLL_LOCK */
    mock_init(&m, 0x18U);
    m.timeout_apll_lock = 1;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_APLL_LOCK);
    assert(m.apll_con0 == 0xA0C80601U && m.clk_src_cpu == 1U && m.irq_enabled == 1U);

    /* 9. Timeout rollback: DIV_CPU0 */
    mock_init(&m, 0x18U);
    m.timeout_div0 = 1;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_DIV_CPU);
    assert(m.clk_div_cpu0 == 0x01133730U && m.clk_div_cpu1 == 0x00000003U);
    assert(m.apll_con0 == 0xA0C80601U && m.clk_src_cpu == 1U && m.irq_enabled == 1U);

    /* 10. Timeout rollback: MUX_TO_APLL */
    mock_init(&m, 0x18U);
    m.timeout_mux_apll = 1;
    init_diag(&d);
    rc = i9100_cpu_boost_1200mhz_exec(&io, &d);
    assert(rc == (int)I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT);
    assert(d.boost_stage == I9100_CPU_BOOST_STAGE_MUX_TO_APLL);
    assert(m.clk_src_cpu == 1U && m.irq_enabled == 1U);

    /* 11. Wave 122B DVFS DOWN: 1200 -> 400 MHz (div first under IRQ-off, then PMIC 1.000V) */
    mock_init(&m, 0x19U);
    init_diag(&d);
    assert(i9100_cpu_boost_1200mhz_exec(&io, &d) == 0);
    m.seq_idx = 0U; m.seq[0] = '\0';
    m.saw_cmu_write_with_irq_enabled = 0; m.saw_pmic_op_with_irq_disabled = 0;
    rc = i9100_cpu_dvfs_set_mode_exec(&io, &d, 1U);
    assert(rc == 0 && d.dvfs_mode == 1U && d.dvfs_down_count == 1U && d.armclk_after_mhz == 400U);
    assert(d.buck1_after == I9100_MAX8997_BUCK1_1000MV && m.clk_div_cpu0 == I9100_CLK_DIV_CPU0_400MHZ);
    assert(!m.saw_cmu_write_with_irq_enabled && !m.saw_pmic_op_with_irq_disabled);
    assert(strcmp(m.seq, "i0IWV") == 0);

    /* 12. Wave 122B DVFS UP: 400 -> 1200 MHz (PMIC 1.275V + settle first, then div under IRQ-off) */
    m.seq_idx = 0U; m.seq[0] = '\0';
    rc = i9100_cpu_dvfs_set_mode_exec(&io, &d, 0U);
    assert(rc == 0 && d.dvfs_mode == 0U && d.dvfs_up_count == 1U && d.armclk_after_mhz == 1200U);
    assert(d.buck1_after == I9100_MAX8997_BUCK1_1275MV && m.clk_div_cpu0 == I9100_CLK_DIV_CPU0_1200MHZ);
    assert(!m.saw_cmu_write_with_irq_enabled && !m.saw_pmic_op_with_irq_disabled);
    assert(strcmp(m.seq, "WVDi0I") == 0);

    /* 13. Wave 122B DVFS DOWN timeout rollback keeps 1200 MHz & increments dvfs_err_count */
    m.timeout_div0 = 1;
    m.clk_div_stat_cpu0 = 1U;
    rc = i9100_cpu_dvfs_set_mode_exec(&io, &d, 1U);
    assert(rc == (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT && d.dvfs_mode == 0U && d.dvfs_err_count == 1U);
    assert(m.clk_div_cpu0 == I9100_CLK_DIV_CPU0_1200MHZ && m.buck1 == I9100_MAX8997_BUCK1_1275MV && m.irq_enabled == 1U);

    printf("PASS i9100_cpu_boost_1200 (13/13 cases: boost 800->1200 + Wave 122B DVFS 1200<->400 seq=i0IWV/WVDi0I + rollback)\n");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as td:
    src = Path(td) / "test_boost1200.c"
    exe = Path(td) / "test_boost1200"
    src.write_text(code, encoding="utf-8")
    subprocess.run(
        ["clang", "-O2", "-Wall", "-Wextra", "-Werror",
         "-I" + str(repo / "pexpert/arm"), str(src), "-o", str(exe)],
        check=True,
    )
    r = subprocess.run([str(exe)], text=True, capture_output=True)
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        sys.exit(r.returncode)
    print(r.stdout.strip())
