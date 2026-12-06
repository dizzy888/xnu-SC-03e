#!/usr/bin/env python3
"""Wave 34A-1 host test: Exynos 4210 PL310 1 MiB L2 Cache safe enablement,
TrustZone write-block degradation, and 32B PA/VA Outer Cache maintenance."""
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
ARM_DIR = REPO / "osfmk/arm"

# 1. Source-level integration gates
files_arm = (REPO / "osfmk/conf/files.arm").read_text(encoding="utf-8")
assert "osfmk/arm/i9100_pl310.c" in files_arm, "Missing i9100_pl310.c in files.arm"

makefile_arm = (REPO / "osfmk/conf/Makefile.arm").read_text(encoding="utf-8")
assert "i9100_pl310.o_CFLAGS_ADD += -O2 -msoft-float -mfpu=none -fno-stack-protector" in makefile_arm

arm_init = (ARM_DIR / "arm_init.c").read_text(encoding="utf-8")
assert '#include "i9100_pl310.h"' in arm_init
assert "i9100_pl310_init();" in arm_init

cache_s = (ARM_DIR / "armv/cache.s").read_text(encoding="utf-8")
assert "_i9100_pl310_enabled" in cache_s
# Verify ARMv7 ordering in cache.s:
# invalidate_dcache_region: L2 inv BEFORE L1 inv
inv_block = cache_s[cache_s.index("EnterARM(invalidate_dcache_region)"):cache_s.index("EnterARM(dcache_incoherent_io_store64)")]
assert inv_block.index("_i9100_pl310_inv_va_range") < inv_block.index("bl      _arm_dcache_inv_range")
# clean_dcache_region: L1 clean BEFORE L2 clean
cln_block = cache_s[cache_s.index("EnterARM_NoAlign(clean_dcache_region)"):cache_s.index("EnterARM(cleanflush_dcache)")]
assert cln_block.index("bl      _arm_dcache_wb_range") < cln_block.index("_i9100_pl310_clean_va_range")
# cleanflush_dcache_region: L1 clean -> L2 clean_inv -> L1 wbinv
cf_block = cache_s[cache_s.index("EnterARM_NoAlign(cleanflush_dcache_region)"):cache_s.index("EnterARM(flush_dcache64)")]
assert cf_block.index("bl      _arm_dcache_wb_range") < cf_block.index("_i9100_pl310_clean_inv_va_range") < cf_block.index("bl      _arm_dcache_wbinv_range")

pmap_c = (ARM_DIR / "pmap.c").read_text(encoding="utf-8")
assert '#include "i9100_pl310.h"' in pmap_c
assert pmap_c.count("i9100_pl310_clean_range(") >= 4
assert "i9100_pl310_clean_inv_range(" in pmap_c
assert "i9100_pl310_clean_va_range(" in pmap_c

HARNESS = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "i9100_pl310.h"

struct WriteLog {
    uint32_t off;
    uint32_t val;
};

static struct {
    int boot_arg_present;
    uint32_t boot_arg_val;
    int io_map_fail;
    int tz_block_writes;
    int inv_way_hang;
    uint32_t io_map_calls;
    uint32_t cache_id;
    uint32_t ctrl;
    uint32_t aux;
    uint32_t inv_way_polls_left;
    uint32_t sync_polls_left;
    uint32_t wcount;
    struct WriteLog wlog[128];
} g_mock;

static void mock_reset(void) {
    memset(&g_mock, 0, sizeof(g_mock));
    g_mock.cache_id = 0x410000C8U; /* PL310 r3p2 */
    g_mock.ctrl = 0x00000000U;
    g_mock.aux = 0x00460000U;      /* 16-way, 64KB way-size = 1 MiB */
    g_mock.inv_way_polls_left = 2U;
    g_mock.sync_polls_left = 1U;
    memset((void *)&i9100_pl310_diag, 0, sizeof(i9100_pl310_diag));
    i9100_pl310_enabled = 0U;
}

int i9100_pl310_mock_parse_boot_arg(const char *name, uint32_t *val) {
    assert(strcmp(name, "i9100l2cache") == 0);
    if (!g_mock.boot_arg_present)
        return 0;
    *val = g_mock.boot_arg_val;
    return 1;
}

uintptr_t i9100_pl310_mock_io_map(uint32_t pa, uint32_t size) {
    assert(pa == I9100_PL310_PA);
    assert(size == I9100_PL310_SIZE);
    g_mock.io_map_calls++;
    return g_mock.io_map_fail ? 0U : (uintptr_t)0xF0502000UL;
}

void i9100_pl310_mock_dsb(void) {}

uint32_t i9100_pl310_mock_r32(uintptr_t base, uint32_t off) {
    assert(base == (uintptr_t)0xF0502000UL);
    switch (off) {
    case I9100_PL310_REG_CACHE_ID: return g_mock.cache_id;
    case I9100_PL310_REG_CTRL:     return g_mock.ctrl;
    case I9100_PL310_REG_AUX_CTRL: return g_mock.aux;
    case I9100_PL310_REG_INV_WAY:
        if (g_mock.inv_way_hang) return 0x0000FFFFU;
        if (g_mock.inv_way_polls_left > 0U) {
            g_mock.inv_way_polls_left--;
            return 0x0000FFFFU;
        }
        return 0U;
    case I9100_PL310_REG_CACHE_SYNC:
        if (g_mock.sync_polls_left > 0U) {
            g_mock.sync_polls_left--;
            return 1U;
        }
        return 0U;
    default:
        return 0U;
    }
}

void i9100_pl310_mock_w32(uintptr_t base, uint32_t off, uint32_t val) {
    assert(base == (uintptr_t)0xF0502000UL);
    if (g_mock.wcount < 128U) {
        g_mock.wlog[g_mock.wcount].off = off;
        g_mock.wlog[g_mock.wcount].val = val;
        g_mock.wcount++;
    }
    if (g_mock.tz_block_writes && (off == I9100_PL310_REG_CTRL || off == I9100_PL310_REG_AUX_CTRL))
        return;
    if (off == I9100_PL310_REG_CTRL) g_mock.ctrl = val & 1U;
    else if (off == I9100_PL310_REG_AUX_CTRL) g_mock.aux = val;
}

int i9100_pl310_mock_va_to_pa(uintptr_t va, uint32_t *pa_out) {
    /* Map two non-contiguous pages: 0x80100xxx -> 0x41000xxx, 0x80101xxx -> 0x49000xxx */
    if ((va & ~0xFFFUL) == 0x80100000UL) {
        *pa_out = 0x41000000U | (uint32_t)(va & 0xFFFU);
        return 1;
    }
    if ((va & ~0xFFFUL) == 0x80101000UL) {
        *pa_out = 0x49000000U | (uint32_t)(va & 0xFFFU);
        return 1;
    }
    return 0;
}

int main(void) {
    /* Case 1: Default OFF (boot-arg absent) -> zero MMIO, zero overhead */
    mock_reset();
    i9100_pl310_init();
    assert(i9100_pl310_enabled == 0U);
    assert(i9100_pl310_diag.magic == I9100_PL310_DIAG_MAGIC);
    assert(i9100_pl310_diag.boot_arg_on == 0U);
    assert(i9100_pl310_diag.mapped == 0U);
    assert(g_mock.io_map_calls == 0U && g_mock.wcount == 0U);
    i9100_pl310_clean_range(0x40001000U, 64U);
    i9100_pl310_inv_range(0x40001000U, 64U);
    i9100_pl310_clean_inv_range(0x40001000U, 64U);
    i9100_pl310_sync();
    assert(g_mock.wcount == 0U);
    assert(i9100_pl310_diag.clean_calls == 0U && i9100_pl310_diag.inv_calls == 0U);
    assert(i9100_pl310_diag.clean_inv_calls == 0U && i9100_pl310_diag.sync_calls == 0U);

    /* Case 2: TrustZone blocks direct Non-Secure CTRL write -> tz_blocked=1, enabled=0 */
    mock_reset();
    g_mock.boot_arg_present = 1;
    g_mock.boot_arg_val = 1U;
    g_mock.tz_block_writes = 1;
    i9100_pl310_init();
    assert(i9100_pl310_diag.boot_arg_on == 1U);
    assert(i9100_pl310_diag.mapped == 1U);
    assert(i9100_pl310_diag.tz_blocked == 1U);
    assert(i9100_pl310_diag.ctrl_before == 0U && i9100_pl310_diag.ctrl_after == 0U);
    assert(i9100_pl310_enabled == 0U);
    uint32_t w_before = g_mock.wcount;
    i9100_pl310_clean_range(0x40001000U, 64U);
    i9100_pl310_inv_range(0x40001000U, 64U);
    i9100_pl310_clean_inv_range(0x40001000U, 64U);
    assert(g_mock.wcount == w_before);

    /* Case 3: Normal enable -> AUX(Data+Inst prefetch, no FLZ) -> INV_WAY(0xFFFF) -> SYNC -> CTRL=1 */
    mock_reset();
    g_mock.boot_arg_present = 1;
    g_mock.boot_arg_val = 1U;
    i9100_pl310_init();
    assert(i9100_pl310_enabled == 1U);
    assert(i9100_pl310_diag.tz_blocked == 0U);
    assert(i9100_pl310_diag.ctrl_before == 0U && i9100_pl310_diag.ctrl_after == 1U);
    assert(i9100_pl310_diag.aux_before == 0x00460000U);
    assert(i9100_pl310_diag.aux_after == (0x00460000U | (1U << 28) | (1U << 29)));
    assert((i9100_pl310_diag.aux_after & 1U) == 0U); /* Full Line of Zero must remain OFF */
    assert(g_mock.wcount == 4U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_AUX_CTRL && g_mock.wlog[0].val == 0x30460000U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_INV_WAY  && g_mock.wlog[1].val == 0x0000FFFFU);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_CACHE_SYNC && g_mock.wlog[2].val == 0U);
    assert(g_mock.wlog[3].off == I9100_PL310_REG_CTRL && g_mock.wlog[3].val == 1U);

    /* Case 4a: Clean range (unaligned start 0x40001010, len 64 -> 3x 32B lines + SYNC) */
    g_mock.wcount = 0U;
    i9100_pl310_clean_range(0x40001010U, 64U);
    assert(g_mock.wcount == 4U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_CLEAN_PA && g_mock.wlog[0].val == 0x40001000U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_CLEAN_PA && g_mock.wlog[1].val == 0x40001020U);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_CLEAN_PA && g_mock.wlog[2].val == 0x40001040U);
    assert(g_mock.wlog[3].off == I9100_PL310_REG_CACHE_SYNC && g_mock.wlog[3].val == 0U);
    assert(i9100_pl310_diag.clean_calls == 1U);

    /* Case 4b: Inv range aligned (0x40002000, len 96 -> 3x INV_PA + SYNC) */
    g_mock.wcount = 0U;
    i9100_pl310_inv_range(0x40002000U, 96U);
    assert(g_mock.wcount == 4U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_INV_PA && g_mock.wlog[0].val == 0x40002000U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_INV_PA && g_mock.wlog[1].val == 0x40002020U);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_INV_PA && g_mock.wlog[2].val == 0x40002040U);
    assert(g_mock.wlog[3].off == I9100_PL310_REG_CACHE_SYNC);
    assert(i9100_pl310_diag.inv_calls == 1U);

    /* Case 4c: Inv range unaligned edges -> CLEAN_INV_PA on edges, INV_PA on interior */
    g_mock.wcount = 0U;
    i9100_pl310_inv_range(0x40002008U, 64U);
    assert(g_mock.wcount == 4U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_CLEAN_INV_PA && g_mock.wlog[0].val == 0x40002000U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_CLEAN_INV_PA && g_mock.wlog[1].val == 0x40002040U);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_INV_PA       && g_mock.wlog[2].val == 0x40002020U);
    assert(g_mock.wlog[3].off == I9100_PL310_REG_CACHE_SYNC);

    /* Case 4d: Clean+Inv range (0x40003000, len 64 -> 2x CLEAN_INV_PA + SYNC) */
    g_mock.wcount = 0U;
    i9100_pl310_clean_inv_range(0x40003000U, 64U);
    assert(g_mock.wcount == 3U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_CLEAN_INV_PA && g_mock.wlog[0].val == 0x40003000U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_CLEAN_INV_PA && g_mock.wlog[1].val == 0x40003020U);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_CACHE_SYNC);
    assert(i9100_pl310_diag.clean_inv_calls == 1U);

    /* Case 4e: Cross-page VA range walks two disjoint physical pages */
    g_mock.wcount = 0U;
    i9100_pl310_clean_va_range(0x80100FE0UL, 64U);
    assert(g_mock.wcount == 4U);
    assert(g_mock.wlog[0].off == I9100_PL310_REG_CLEAN_PA && g_mock.wlog[0].val == 0x41000FE0U);
    assert(g_mock.wlog[1].off == I9100_PL310_REG_CACHE_SYNC);
    assert(g_mock.wlog[2].off == I9100_PL310_REG_CLEAN_PA && g_mock.wlog[2].val == 0x49000000U);
    assert(g_mock.wlog[3].off == I9100_PL310_REG_CACHE_SYNC);

    /* Case 5: INV_WAY timeout aborts cleanly without enabling L2 */
    mock_reset();
    g_mock.boot_arg_present = 1;
    g_mock.boot_arg_val = 1U;
    g_mock.inv_way_hang = 1;
    i9100_pl310_init();
    assert(i9100_pl310_enabled == 0U);
    assert(i9100_pl310_diag.inv_way_timeout == 1U);

    puts("PASS i9100_pl310_l2: 5/5 cases (default-off, TZ-block safe degrade, AUX/INV_WAY/SYNC/CTRL=1, 32B PA/VA clean/inv/clean_inv, INV_WAY timeout)");
    return 0;
}
"""

def main():
    with tempfile.TemporaryDirectory(prefix="i9100-pl310-") as td:
        tmp = Path(td)
        src = tmp / "test_pl310.c"
        src.write_text(HARNESS, encoding="utf-8")
        exe = tmp / "test_pl310"
        cc = [
            "clang", "-std=c99", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
            "-fno-pie", "-no-pie", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-DBOARD_CONFIG_EXYNOS4210_I9100=1",
            "-DI9100_PL310_HOST_TEST=1",
            "-DI9100_PL310_POLL_LIMIT=64U",
            "-I" + str(ARM_DIR),
            str(ARM_DIR / "i9100_pl310.c"), str(src), "-o", str(exe),
        ]
        r = subprocess.run(cc, capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout + r.stderr, file=sys.stderr)
            r.check_returncode()
        r = subprocess.run([str(exe)], capture_output=True, text=True)
        if r.returncode != 0:
            print(r.stdout + r.stderr, file=sys.stderr)
            r.check_returncode()
        print(r.stdout.strip())

if __name__ == "__main__":
    main()
