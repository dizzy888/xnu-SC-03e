#ifndef I9100_CPU_HW_DIAG_H
#define I9100_CPU_HW_DIAG_H

#include <stdint.h>

/* Wave 32A-1: Read-only CPU/APLL/SCU/PL310 hardware observation shadow struct.
 * DRAM-readable via read-memory; performs zero hardware writes. */
#define I9100_CPU_HW_DIAG_MAGIC     0x31555043U /* "CPU1" little-endian */
#define I9100_CPU_HW_DIAG_VERSION   1U

#define I9100_CPU_HW_ERR_CMU_MAP    (1U << 0)
#define I9100_CPU_HW_ERR_PMU_MAP    (1U << 1)
#define I9100_CPU_HW_ERR_SCU_MAP    (1U << 2)
#define I9100_CPU_HW_ERR_PL310_MAP  (1U << 3)

#define I9100_CPU_HW_OK_CMU         (1U << 0)
#define I9100_CPU_HW_OK_PMU         (1U << 1)
#define I9100_CPU_HW_OK_SCU         (1U << 2)
#define I9100_CPU_HW_OK_PL310       (1U << 3)

struct I9100CpuHwDiag {
	uint32_t magic;            /* 0x00: "CPU1" (0x31555043) */
	uint32_t version;          /* 0x04: 1 */
	uint32_t error_mask;       /* 0x08: I9100_CPU_HW_ERR_* */
	uint32_t valid_mask;       /* 0x0C: I9100_CPU_HW_OK_* */
	uint32_t apll_con0;        /* 0x10: 0x10044100 */
	uint32_t clk_src_cpu;      /* 0x14: 0x10044200 */
	uint32_t clk_div_cpu0;     /* 0x18: 0x10044500 */
	uint32_t arm_core1_status; /* 0x1C: 0x10022084 */
	uint32_t scu_ctrl;         /* 0x20: 0x10500000 */
	uint32_t scu_config;       /* 0x24: 0x10500004 */
	uint32_t pl310_cache_id;   /* 0x28: 0x10502000 */
	uint32_t pl310_ctrl;       /* 0x2C: 0x10502100 */
	uint32_t pl310_aux_ctrl;   /* 0x30: 0x10502104 */
	uint32_t apll_fout_mhz;    /* 0x34: computed FOUT_APLL in MHz */
	uint32_t armclk_mhz;       /* 0x38: computed ARMCLK in MHz */
	uint32_t reserved;         /* 0x3C: reserved (0) */
};

/* Exynos 4210 (S5PV310) PLL45XX APLL formula (FINPLL = 24 MHz):
 *   FOUT_APLL = (MDIV * 24) / (PDIV * 2^(SDIV - 1))   [when SDIV >= 1]
 *   CLK_SRC_CPU[0]  = MUX_APLL_SEL (0=FINPLL, 1=FOUTAPLL)
 *   CLK_SRC_CPU[16] = MUX_CORE_SEL (0=MOUTAPLL, 1=SCLK_MPLL)
 *   CLK_DIV_CPU0[2:0]   = CORE_RATIO
 *   CLK_DIV_CPU0[30:28] = CORE2_RATIO
 *   ARMCLK = MOUT_CORE / ((CORE_RATIO + 1) * (CORE2_RATIO + 1))
 */
static inline void
i9100_cpu_hw_calc_clocks(uint32_t apll_con0, uint32_t clk_src_cpu,
                         uint32_t clk_div_cpu0,
                         uint32_t *out_apll_mhz, uint32_t *out_armclk_mhz)
{
	uint32_t mdiv = (apll_con0 >> 16) & 0x3FFU;
	uint32_t pdiv = (apll_con0 >> 8) & 0x3FU;
	uint32_t sdiv = apll_con0 & 0x7U;
	uint32_t s_shift = (sdiv > 0U) ? (sdiv - 1U) : 0U;
	uint32_t apll_mhz = 0U;
	if ((apll_con0 & (1U << 31)) && pdiv > 0U) {
		uint32_t denom = pdiv << s_shift;
		if (denom > 0U)
			apll_mhz = (mdiv * 24U) / denom;
	}
	uint32_t armclk_mhz = 0U;
	if ((clk_src_cpu & (1U << 16)) == 0U) {
		uint32_t src_mhz = (clk_src_cpu & 1U) ? apll_mhz : 24U;
		uint32_t core_ratio = clk_div_cpu0 & 0x7U;
		uint32_t core2_ratio = (clk_div_cpu0 >> 28) & 0x7U;
		uint32_t div_total = (core_ratio + 1U) * (core2_ratio + 1U);
		if (div_total > 0U)
			armclk_mhz = src_mhz / div_total;
	}
	if (out_apll_mhz)
		*out_apll_mhz = apll_mhz;
	if (out_armclk_mhz)
		*out_armclk_mhz = armclk_mhz;
}

#endif /* I9100_CPU_HW_DIAG_H */
