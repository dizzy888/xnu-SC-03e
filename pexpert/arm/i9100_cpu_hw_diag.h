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

/* Wave 33A-1: Exynos 4210 safe 800->1200 MHz APLL boost (i9100cpu1200=1). */
#define I9100_MAX8997_REG_BUCK1DVS1    0x19U /* 650 mV + reg * 25 mV */
#define I9100_MAX8997_BUCK1_1250MV     0x18U /* 1.250 V */
#define I9100_MAX8997_BUCK1_1275MV     0x19U /* 1.275 V (+25 mV margin for 1.2 GHz) */
#define I9100_MAX8997_BUCK1_SETTLE_US  200U

#define I9100_CMU_CPU_PA               0x10044000U
#define I9100_CMU_APLL_LOCK_OFF        0x000U
#define I9100_CMU_APLL_CON0_OFF        0x100U
#define I9100_CMU_CLK_SRC_CPU_OFF      0x200U
#define I9100_CMU_CLK_MUX_STAT_CPU_OFF 0x400U
#define I9100_CMU_CLK_DIV_CPU0_OFF     0x500U
#define I9100_CMU_CLK_DIV_CPU1_OFF     0x504U
#define I9100_CMU_CLK_DIV_STAT_CPU0_OFF 0x600U
#define I9100_CMU_CLK_DIV_STAT_CPU1_OFF 0x604U

#define I9100_APLL_LOCK_1200MHZ        0x00000384U /* 300 * PDIV(3) = 900 */
#define I9100_APLL_CON0_1200MHZ        0x80960301U /* EN=1, M=150, P=3, S=1 -> 1200 MHz */
#define I9100_APLL_CON0_LOCKED_BIT     (1U << 29)
#define I9100_CLK_SRC_MUX_CORE_SEL     (1U << 16)
#define I9100_CLK_DIV_CPU0_1200MHZ     0x07143730U /* CORE=/1,COREM0=/4,COREM1=/8,PERIPH=/4,ATB=/5,PCLK_DBG=/2,APLL=/8 */
#define I9100_CLK_DIV_CPU1_1200MHZ     0x00000005U /* COPY=/6, HPM=/1 */
#define I9100_CPU_BOOST_POLL_LIMIT     100000U

enum i9100_cpu_boost_stage {
	I9100_CPU_BOOST_STAGE_IDLE        = 0U,
	I9100_CPU_BOOST_STAGE_MAP         = 1U,
	I9100_CPU_BOOST_STAGE_PMIC_READ   = 2U,
	I9100_CPU_BOOST_STAGE_PMIC_WRITE  = 3U,
	I9100_CPU_BOOST_STAGE_PMIC_VERIFY = 4U,
	I9100_CPU_BOOST_STAGE_MUX_TO_MPLL = 5U,
	I9100_CPU_BOOST_STAGE_APLL_LOCK   = 6U,
	I9100_CPU_BOOST_STAGE_DIV_CPU     = 7U,
	I9100_CPU_BOOST_STAGE_MUX_TO_APLL = 8U,
	I9100_CPU_BOOST_STAGE_DONE        = 9U
};

enum i9100_cpu_boost_rc {
	I9100_CPU_BOOST_RC_OK               = 0U,
	I9100_CPU_BOOST_RC_BAD_ARG          = 1U,
	I9100_CPU_BOOST_RC_CMU_MAP_FAIL     = 2U,
	I9100_CPU_BOOST_RC_PMIC_READ_FAIL   = 3U,
	I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL  = 4U,
	I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL = 5U,
	I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT = 6U,
	I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT= 7U,
	I9100_CPU_BOOST_RC_DIV_TIMEOUT      = 8U,
	I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT = 9U
};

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
	/* Wave 33A-1 backward-compatible extension (offsets 0x40..0x60) */
	uint32_t boost_enabled;    /* 0x40: 1 if i9100cpu1200=1 requested */
	uint32_t boost_stage;      /* 0x44: last I9100_CPU_BOOST_STAGE_* */
	uint32_t boost_rc;         /* 0x48: 0=OK, non-zero=I9100_CPU_BOOST_RC_* */
	uint32_t buck1_before;     /* 0x4C: MAX8997 BUCK1DVS1 (0x19) before */
	uint32_t buck1_after;      /* 0x50: MAX8997 BUCK1DVS1 (0x19) after */
	uint32_t apll_after;       /* 0x54: APLL_CON0 (0x10044100) after boost */
	uint32_t div0_after;       /* 0x58: CLK_DIV_CPU0 (0x10044500) after boost */
	uint32_t div1_after;       /* 0x5C: CLK_DIV_CPU1 (0x10044504) after boost */
	uint32_t armclk_after_mhz; /* 0x60: computed ARMCLK MHz after boost */
};

/* Exynos 4210 (S5PV310) / Exynos 4412 (SC-03E) PLL45XX APLL formula (FINPLL = 24 MHz):
 *   Exynos 4210: FOUT_APLL = (MDIV * 24) / (PDIV * 2^(SDIV - 1)) [when SDIV >= 1]
 *   Exynos 4412: FOUT_APLL = (MDIV * 24) / (PDIV * 2^SDIV)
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
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	uint32_t s_shift = sdiv;
#else
	uint32_t s_shift = (sdiv > 0U) ? (sdiv - 1U) : 0U;
#endif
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

struct I9100CpuBoostIo {
	void *cookie;
	int (*pmic_read)(void *cookie, unsigned reg, uint8_t *val);
	int (*pmic_write)(void *cookie, unsigned reg, uint8_t val);
	uint32_t (*cmu_read)(void *cookie, unsigned off);
	void (*cmu_write)(void *cookie, unsigned off, uint32_t val);
	void (*delay_us)(void *cookie, unsigned us);
	uint32_t (*irq_disable)(void *cookie);
	void (*irq_restore)(void *cookie, uint32_t prev);
	uint32_t poll_limit;
};

static inline int
i9100_cpu_boost_poll_eq(const struct I9100CpuBoostIo *io, unsigned off,
                        uint32_t mask, uint32_t expect, uint32_t limit)
{
	for (uint32_t n = 0U; n < limit; n++) {
		if ((io->cmu_read(io->cookie, off) & mask) == expect)
			return 1;
	}
	return 0;
}

static inline int
i9100_cpu_boost_1200mhz_exec(const struct I9100CpuBoostIo *io,
                             volatile struct I9100CpuHwDiag *diag)
{
	if (!io || !diag || !io->pmic_read || !io->pmic_write ||
	    !io->cmu_read || !io->cmu_write || !io->delay_us ||
	    !io->irq_disable || !io->irq_restore) {
		if (diag) {
			diag->boost_stage = I9100_CPU_BOOST_STAGE_MAP;
			diag->boost_rc = I9100_CPU_BOOST_RC_BAD_ARG;
		}
		return (int)I9100_CPU_BOOST_RC_BAD_ARG;
	}

	uint32_t limit = io->poll_limit ? io->poll_limit : I9100_CPU_BOOST_POLL_LIMIT;
	diag->boost_enabled = 1U;
	diag->boost_rc = I9100_CPU_BOOST_RC_OK;

	/* Step 1: Raise MAX8997 BUCK1DVS1 (0x19) to >= 1.275 V (0x19) BEFORE touching APLL. */
	diag->boost_stage = I9100_CPU_BOOST_STAGE_PMIC_READ;
	uint8_t b1 = 0U;
	if (!io->pmic_read(io->cookie, I9100_MAX8997_REG_BUCK1DVS1, &b1)) {
		diag->boost_rc = I9100_CPU_BOOST_RC_PMIC_READ_FAIL;
		return (int)I9100_CPU_BOOST_RC_PMIC_READ_FAIL;
	}
	diag->buck1_before = b1;
	if (b1 < I9100_MAX8997_BUCK1_1275MV) {
		diag->boost_stage = I9100_CPU_BOOST_STAGE_PMIC_WRITE;
		if (!io->pmic_write(io->cookie, I9100_MAX8997_REG_BUCK1DVS1,
		                    (uint8_t)I9100_MAX8997_BUCK1_1275MV)) {
			diag->boost_rc = I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
			return (int)I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
		}
		diag->boost_stage = I9100_CPU_BOOST_STAGE_PMIC_VERIFY;
		uint8_t b1_chk = 0U;
		if (!io->pmic_read(io->cookie, I9100_MAX8997_REG_BUCK1DVS1, &b1_chk) ||
		    b1_chk != I9100_MAX8997_BUCK1_1275MV) {
			diag->buck1_after = b1_chk;
			diag->boost_rc = I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
			return (int)I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
		}
		diag->buck1_after = b1_chk;
		io->delay_us(io->cookie, I9100_MAX8997_BUCK1_SETTLE_US);
	} else {
		diag->buck1_after = b1;
	}

	/* Step 2: Glitch-free IRQ-disabled Exynos 4210 APLL 800 -> 1200 MHz switch. */
	uint32_t was_irq = io->irq_disable(io->cookie);
	uint32_t orig_src  = io->cmu_read(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF);
	uint32_t orig_apll = io->cmu_read(io->cookie, I9100_CMU_APLL_CON0_OFF);
	uint32_t orig_div0 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
	uint32_t orig_div1 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF);

	/* 2a: Switch MUX_CORE_SEL -> MPLL (800 MHz) */
	diag->boost_stage = I9100_CPU_BOOST_STAGE_MUX_TO_MPLL;
	io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src | I9100_CLK_SRC_MUX_CORE_SEL);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
	                             0x7U << 16, 0x2U << 16, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		io->irq_restore(io->cookie, was_irq);
		diag->boost_rc = I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
		return (int)I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
	}

	/* 2b: Reprogram APLL to 1200 MHz and wait for LOCKED (bit 29) */
	diag->boost_stage = I9100_CPU_BOOST_STAGE_APLL_LOCK;
	io->cmu_write(io->cookie, I9100_CMU_APLL_LOCK_OFF, I9100_APLL_LOCK_1200MHZ);
	io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, I9100_APLL_CON0_1200MHZ);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
	                             I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, orig_apll);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
		                              I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit);
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
		                              0x7U << 16, 0x1U << 16, limit);
		io->irq_restore(io->cookie, was_irq);
		diag->boost_rc = I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT;
		return (int)I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT;
	}

	/* 2c: Program 1200 MHz safe dividers and wait for DIV_STAT == 0 */
	diag->boost_stage = I9100_CPU_BOOST_STAGE_DIV_CPU;
	io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, I9100_CLK_DIV_CPU0_1200MHZ);
	io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF, I9100_CLK_DIV_CPU1_1200MHZ);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit) ||
	    !i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU1_OFF, 0xFFFFFFFFU, 0U, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, orig_div0);
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF, orig_div1);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU1_OFF, 0xFFFFFFFFU, 0U, limit);
		io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, orig_apll);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
		                              I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit);
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
		                              0x7U << 16, 0x1U << 16, limit);
		io->irq_restore(io->cookie, was_irq);
		diag->boost_rc = I9100_CPU_BOOST_RC_DIV_TIMEOUT;
		return (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT;
	}

	/* 2d: Switch MUX_CORE_SEL back -> MOUTAPLL (1200 MHz) */
	diag->boost_stage = I9100_CPU_BOOST_STAGE_MUX_TO_APLL;
	io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF,
	              (orig_src & ~I9100_CLK_SRC_MUX_CORE_SEL) | 1U);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
	                             0x7U << 16, 0x1U << 16, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		io->irq_restore(io->cookie, was_irq);
		diag->boost_rc = I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT;
		return (int)I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT;
	}

	/* 2e: Re-enable interrupts and record post-boost hardware telemetry */
	io->irq_restore(io->cookie, was_irq);
	uint32_t apll_after = io->cmu_read(io->cookie, I9100_CMU_APLL_CON0_OFF);
	uint32_t src_after  = io->cmu_read(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF);
	uint32_t div0_after = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
	uint32_t div1_after = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF);
	uint32_t apll_mhz = 0U, armclk_mhz = 0U;
	i9100_cpu_hw_calc_clocks(apll_after, src_after, div0_after, &apll_mhz, &armclk_mhz);
	diag->apll_after = apll_after;
	diag->div0_after = div0_after;
	diag->div1_after = div1_after;
	diag->armclk_after_mhz = armclk_mhz;
	diag->boost_stage = I9100_CPU_BOOST_STAGE_DONE;
	diag->boost_rc = I9100_CPU_BOOST_RC_OK;
	return (int)I9100_CPU_BOOST_RC_OK;
}

/* ================= SC-03E (Exynos 4412 + MAX77686 BUCK2) DVFS ================= */
#define SC03E_CPUFREQ_DIAG_MAGIC     0x46504353U /* "SCPF" little-endian */
#define SC03E_MAX77686_BUCK2CTRL1    0x12U
#define SC03E_MAX77686_BUCK2DVS1     0x14U /* 600 mV + reg * 12.5 mV */
#define SC03E_MAX77686_BUCK2_MIN_SAFE 0x1CU /* 950 mV absolute floor */
#define SC03E_MAX77686_BUCK2_MAX_SAFE 0x40U /* 1400 mV absolute ceiling */
#define SC03E_CMU_MUX_MPLL_USER_C    (1U << 24)
#define SC03E_APLL_LOCK_VAL          0x00000384U /* 300 * PDIV(3) = 900 */

struct I9100Sc03eOpp {
	uint32_t mhz;
	uint32_t apll_con0;
	uint32_t div0;
	uint32_t div1;
	uint8_t  buck2_dvs;
};

struct I9100Sc03eCpufreqDiag {
	uint32_t magic;
	uint32_t enabled;
	uint32_t probed;
	uint32_t buck2_ctrl_boot;
	uint32_t buck2_dvs_boot;
	uint32_t cur_mhz;
	uint32_t target_mhz;
	uint32_t buck2_dvs_cur;
	uint32_t apll_con0;
	uint32_t clk_div_cpu0;
	uint32_t last_busy_pct;
	uint32_t switches_ok;
	uint32_t switches_err;
	uint32_t last_stage;
	uint32_t last_rc;
	uint32_t switches_200;
	uint32_t switches_400;
	uint32_t switches_800;
	uint32_t switches_1200;
	uint32_t dvfs_ticks;
	uint32_t div1_boot;
};

/* Conservative Exynos 4412 (midas / SC-03E) OPP table:
 *   Android live SC-03E used 1.1375 V (0x2B) at 1200 MHz; add +37.5 mV margin.
 *   Keep 200/400 MHz at 1.000 V (0x20) >= 0.950 V absolute floor.
 *   FOUT_APLL = (MDIV * 24) / (PDIV * 2^SDIV). */
static inline int
i9100_sc03e_cpufreq_lookup(uint32_t mhz, struct I9100Sc03eOpp *out)
{
	if (!out)
		return 0;
	switch (mhz) {
	case 200U:
		out->mhz = 200U;
		out->apll_con0 = 0x80640302U; /* M=100, P=3, S=2 -> 200 MHz */
		out->div0 = 0x01113310U;      /* CORE=/1,COREM0=/2,COREM1=/4,PERIPH=/4,ATB=/2,PCLK=/2,APLL=/2 */
		out->div1 = 0x00000001U;
		out->buck2_dvs = 0x24U;       /* 1.050 V safe floor for 4-core SMP + WFI wakeup */
		return 1;
	case 400U:
		out->mhz = 400U;
		out->apll_con0 = 0x80640301U; /* M=100, P=3, S=1 -> 400 MHz */
		out->div0 = 0x01113310U;
		out->div1 = 0x00000001U;
		out->buck2_dvs = 0x24U;       /* 1.050 V safe floor */
		return 1;
	case 800U:
		out->mhz = 800U;
		out->apll_con0 = 0x80640300U; /* M=100, P=3, S=0 -> 800 MHz */
		out->div0 = 0x01137520U;      /* Verified live SC-03E S-Boot value */
		out->div1 = 0x00000002U;
		out->buck2_dvs = 0x24U;       /* 1.050 V */
		return 1;
	case 1200U:
		out->mhz = 1200U;
		out->apll_con0 = 0x80960300U; /* M=150, P=3, S=0 -> 1200 MHz */
		out->div0 = 0x01157730U;      /* CORE=/1,COREM0=/4(300),COREM1=/8(150),PERIPH=/8(150),ATB=/6(200),PCLK=/2,APLL=/2 */
		out->div1 = 0x00000003U;
		out->buck2_dvs = 0x2EU;       /* 1.175 V (+37.5 mV over Android 1.1375 V) */
		return 1;
	default:
		return 0;
	}
}

static inline uint32_t
i9100_sc03e_cpufreq_pick_mhz(uint32_t busy_pct, uint32_t cur_mhz)
{
	/* Simple hysteresis governor to avoid ping-ponging across steps. */
	if (busy_pct >= 55U)
		return 1200U;
	if (busy_pct >= 28U)
		return (cur_mhz == 1200U && busy_pct >= 42U) ? 1200U : 800U;
	if (busy_pct >= 10U)
		return (cur_mhz >= 800U && busy_pct >= 20U) ? 800U : 400U;
	return (cur_mhz >= 400U && busy_pct >= 7U) ? 400U : 200U;
}

static inline int
i9100_sc03e_cpufreq_set_mhz(const struct I9100CpuBoostIo *io,
                            uint32_t target_mhz,
                            volatile struct I9100Sc03eCpufreqDiag *diag)
{
	struct I9100Sc03eOpp opp;
	if (!io || !diag || !io->pmic_read || !io->pmic_write ||
	    !io->cmu_read || !io->cmu_write || !io->delay_us ||
	    !io->irq_disable || !io->irq_restore ||
	    !i9100_sc03e_cpufreq_lookup(target_mhz, &opp)) {
		if (diag) { diag->last_stage = I9100_CPU_BOOST_STAGE_MAP; diag->last_rc = I9100_CPU_BOOST_RC_BAD_ARG; diag->switches_err++; }
		return (int)I9100_CPU_BOOST_RC_BAD_ARG;
	}
	if (opp.buck2_dvs < SC03E_MAX77686_BUCK2_MIN_SAFE ||
	    opp.buck2_dvs > SC03E_MAX77686_BUCK2_MAX_SAFE) {
		diag->last_stage = I9100_CPU_BOOST_STAGE_PMIC_READ;
		diag->last_rc = I9100_CPU_BOOST_RC_BAD_ARG;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_BAD_ARG;
	}
	uint32_t limit = io->poll_limit ? io->poll_limit : I9100_CPU_BOOST_POLL_LIMIT;
	diag->target_mhz = target_mhz;

	uint8_t ctrl = 0U, cur_dvs = 0U;
	diag->last_stage = I9100_CPU_BOOST_STAGE_PMIC_READ;
	if (!io->pmic_read(io->cookie, SC03E_MAX77686_BUCK2CTRL1, &ctrl) ||
	    !io->pmic_read(io->cookie, SC03E_MAX77686_BUCK2DVS1, &cur_dvs) ||
	    cur_dvs < SC03E_MAX77686_BUCK2_MIN_SAFE ||
	    cur_dvs > SC03E_MAX77686_BUCK2_MAX_SAFE) {
		diag->last_rc = I9100_CPU_BOOST_RC_PMIC_READ_FAIL;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_PMIC_READ_FAIL;
	}
	diag->buck2_dvs_cur = cur_dvs;

	/* Ensure MPLL_USER_C is enabled (bit 24) before switching CORE mux to MPLL. */
	uint32_t src_chk = io->cmu_read(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF);
	if ((src_chk & SC03E_CMU_MUX_MPLL_USER_C) == 0U) {
		diag->last_stage = I9100_CPU_BOOST_STAGE_MUX_TO_MPLL;
		diag->last_rc = I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
	}

	/* Raise voltage BEFORE raising frequency (and ensure >= 1.100 V during 880 MHz MPLL bypass!). */
	uint8_t transit_dvs = (opp.buck2_dvs > 0x28U) ? opp.buck2_dvs : 0x28U;
	if (cur_dvs < transit_dvs) {
		diag->last_stage = I9100_CPU_BOOST_STAGE_PMIC_WRITE;
		if (!io->pmic_write(io->cookie, SC03E_MAX77686_BUCK2DVS1, transit_dvs)) {
			diag->last_rc = I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
			diag->switches_err++;
			return (int)I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
		}
		diag->last_stage = I9100_CPU_BOOST_STAGE_PMIC_VERIFY;
		uint8_t chk = 0U;
		if (!io->pmic_read(io->cookie, SC03E_MAX77686_BUCK2DVS1, &chk) || chk != transit_dvs) {
			diag->buck2_dvs_cur = chk;
			diag->last_rc = I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
			diag->switches_err++;
			return (int)I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
		}
		diag->buck2_dvs_cur = chk;
		cur_dvs = chk;
		io->delay_us(io->cookie, I9100_MAX8997_BUCK1_SETTLE_US);
	}

	/* Glitch-free IRQ-disabled switch via MPLL.
	 * CRITICAL: Before routing 880 MHz MPLL to ARMCLK, apply MPLL-safe bus dividers
	 * (0x01137520: COREM0=/4=220MHz, COREM1=/8=110MHz, PERIPH=/8=110MHz) so secondary
	 * cores never overclock COREM0 to 440 MHz and trigger FSR=0x406 imprecise external abort! */
	uint32_t was_irq = io->irq_disable(io->cookie);
	uint32_t orig_src  = io->cmu_read(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF);
	uint32_t orig_apll = io->cmu_read(io->cookie, I9100_CMU_APLL_CON0_OFF);
	uint32_t orig_div0 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
	uint32_t orig_div1 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF);

	if ((orig_div0 & 0x0FFFFFF0U) == 0x01113310U) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, 0x01137520U);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF,
		                              0x11111111U, 0U, limit);
	}

	diag->last_stage = I9100_CPU_BOOST_STAGE_MUX_TO_MPLL;
	io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src | I9100_CLK_SRC_MUX_CORE_SEL);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
	                             0x7U << 16, 0x2U << 16, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		io->irq_restore(io->cookie, was_irq);
		diag->last_rc = I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_MUX_MPLL_TIMEOUT;
	}

	diag->last_stage = I9100_CPU_BOOST_STAGE_APLL_LOCK;
	io->cmu_write(io->cookie, I9100_CMU_APLL_LOCK_OFF, SC03E_APLL_LOCK_VAL);
	io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, opp.apll_con0);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
	                             I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, orig_apll);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
		                              I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit);
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
		                              0x7U << 16, 0x1U << 16, limit);
		io->irq_restore(io->cookie, was_irq);
		diag->last_rc = I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_APLL_LOCK_TIMEOUT;
	}

	diag->last_stage = I9100_CPU_BOOST_STAGE_DIV_CPU;
	/* Preserve S-Boot HPM_RATIO/CORES_RATIO and upper bits in CLK_DIV_CPU1;
	 * only adjust COPY_RATIO [2:0] if a larger divider is required.
	 * For targets < 800 MHz (tighter COREM0=/2), keep MPLL-safe dividers (0x01137520)
	 * until AFTER MUX switches back to APLL so COREM0 never sees 880/2 = 440 MHz! */
	uint32_t new_div1 = (orig_div1 & ~0x7U) |
	                    (((orig_div1 & 0x7U) > (opp.div1 & 0x7U)) ? (orig_div1 & 0x7U) : (opp.div1 & 0x7U));
	if (opp.mhz >= 800U)
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, opp.div0);
	if (new_div1 != orig_div1)
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF, new_div1);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit) ||
	    !i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU1_OFF, 0xFFFFFFFFU, 0U, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, orig_div0);
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU1_OFF, orig_div1);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU1_OFF, 0xFFFFFFFFU, 0U, limit);
		io->cmu_write(io->cookie, I9100_CMU_APLL_CON0_OFF, orig_apll);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_APLL_CON0_OFF,
		                              I9100_APLL_CON0_LOCKED_BIT, I9100_APLL_CON0_LOCKED_BIT, limit);
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
		                              0x7U << 16, 0x1U << 16, limit);
		io->irq_restore(io->cookie, was_irq);
		diag->last_rc = I9100_CPU_BOOST_RC_DIV_TIMEOUT;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT;
	}

	diag->last_stage = I9100_CPU_BOOST_STAGE_MUX_TO_APLL;
	io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF,
	              (orig_src & ~I9100_CLK_SRC_MUX_CORE_SEL) | 1U);
	if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_MUX_STAT_CPU_OFF,
	                             0x7U << 16, 0x1U << 16, limit)) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF, orig_src);
		io->irq_restore(io->cookie, was_irq);
		diag->last_rc = I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT;
		diag->switches_err++;
		return (int)I9100_CPU_BOOST_RC_MUX_APLL_TIMEOUT;
	}
	if (opp.mhz < 800U) {
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, opp.div0);
		(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit);
	}
	io->irq_restore(io->cookie, was_irq);

	/* Lower voltage AFTER lowering frequency. */
	if (cur_dvs > opp.buck2_dvs) {
		if (io->pmic_write(io->cookie, SC03E_MAX77686_BUCK2DVS1, opp.buck2_dvs)) {
			uint8_t chk = 0U;
			if (io->pmic_read(io->cookie, SC03E_MAX77686_BUCK2DVS1, &chk) && chk == opp.buck2_dvs)
				diag->buck2_dvs_cur = chk;
		}
	}

	uint32_t apll_after = io->cmu_read(io->cookie, I9100_CMU_APLL_CON0_OFF);
	uint32_t src_after  = io->cmu_read(io->cookie, I9100_CMU_CLK_SRC_CPU_OFF);
	uint32_t div0_after = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
	uint32_t apll_mhz = 0U, armclk_mhz = 0U;
	i9100_cpu_hw_calc_clocks(apll_after, src_after, div0_after, &apll_mhz, &armclk_mhz);
	diag->apll_con0 = apll_after;
	diag->clk_div_cpu0 = div0_after;
	diag->cur_mhz = armclk_mhz;
	diag->last_stage = I9100_CPU_BOOST_STAGE_DONE;
	diag->last_rc = I9100_CPU_BOOST_RC_OK;
	diag->switches_ok++;
	if (target_mhz == 200U) diag->switches_200++;
	else if (target_mhz == 400U) diag->switches_400++;
	else if (target_mhz == 800U) diag->switches_800++;
	else if (target_mhz == 1200U) diag->switches_1200++;
	return (int)I9100_CPU_BOOST_RC_OK;
}

#endif /* I9100_CPU_HW_DIAG_H */
