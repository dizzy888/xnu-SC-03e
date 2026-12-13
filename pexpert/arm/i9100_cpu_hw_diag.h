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
#define I9100_MAX8997_BUCK1_1000MV     0x0EU /* 1.000 V (+25 mV margin for 400 MHz) */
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
#define I9100_CLK_DIV_CPU0_400MHZ      0x07143732U /* CORE=/3 (400 MHz), other dividers unchanged */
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
	/* Wave 122B: screen-off safe DVFS (1200 MHz @ 1.275V <-> 400 MHz @ 1.000V) */
	uint32_t dvfs_mode;        /* 0x64: 0=1200 MHz, 1=400 MHz */
	uint32_t dvfs_down_count;  /* 0x68: successful 1200->400 transitions */
	uint32_t dvfs_up_count;    /* 0x6C: successful 400->1200 transitions */
	uint32_t dvfs_err_count;   /* 0x70: failed transitions (auto-disables DVFS) */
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

/* Wave 122B: Glitch-free screen-off DVFS (1200 MHz @ 1.275V <-> 400 MHz @ 1.000V).
 * Strict SSOT invariant:
 *   - Scale DOWN (low_power=1): lower CLK_DIV_CPU0 (CORE=/3 -> 400 MHz) FIRST,
 *     wait for CLK_DIV_STAT_CPU0==0, THEN lower BUCK1DVS1 to 1.000V (0x0E).
 *   - Scale UP   (low_power=0): raise BUCK1DVS1 to 1.275V (0x19) + verify +
 *     200us settle FIRST, THEN restore CLK_DIV_CPU0 (CORE=/1 -> 1200 MHz).
 * Never reprograms APLL -> wake latency < 0.3 ms. */
static inline int
i9100_cpu_dvfs_set_mode_exec(const struct I9100CpuBoostIo *io,
                             volatile struct I9100CpuHwDiag *diag,
                             uint32_t low_power)
{
	if (!io || !diag || !io->pmic_read || !io->pmic_write ||
	    !io->cmu_read || !io->cmu_write || !io->delay_us ||
	    !io->irq_disable || !io->irq_restore)
		return (int)I9100_CPU_BOOST_RC_BAD_ARG;

	uint32_t limit = io->poll_limit ? io->poll_limit : I9100_CPU_BOOST_POLL_LIMIT;
	uint32_t target_mode = low_power ? 1U : 0U;
	if (diag->dvfs_mode == target_mode)
		return (int)I9100_CPU_BOOST_RC_OK;

	if (target_mode == 1U) {
		/* Step 1 (DOWN): Lower CORE divider to /3 (400 MHz) under IRQ-off */
		uint32_t was_irq = io->irq_disable(io->cookie);
		uint32_t orig_div0 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, I9100_CLK_DIV_CPU0_400MHZ);
		if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit)) {
			io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, orig_div0);
			(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit);
			io->irq_restore(io->cookie, was_irq);
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT;
		}
		io->irq_restore(io->cookie, was_irq);

		/* Step 2 (DOWN): Lower BUCK1DVS1 to 1.000V (0x0E) and verify */
		if (!io->pmic_write(io->cookie, I9100_MAX8997_REG_BUCK1DVS1,
		                    (uint8_t)I9100_MAX8997_BUCK1_1000MV)) {
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
		}
		uint8_t b1_chk = 0U;
		if (!io->pmic_read(io->cookie, I9100_MAX8997_REG_BUCK1DVS1, &b1_chk) ||
		    b1_chk != I9100_MAX8997_BUCK1_1000MV) {
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
		}
		diag->buck1_after = b1_chk;
		diag->div0_after = I9100_CLK_DIV_CPU0_400MHZ;
		diag->armclk_after_mhz = 400U;
		diag->dvfs_mode = 1U;
		diag->dvfs_down_count++;
		return (int)I9100_CPU_BOOST_RC_OK;
	} else {
		/* Step 1 (UP): Raise BUCK1DVS1 to 1.275V (0x19) + verify + 200us settle FIRST */
		if (!io->pmic_write(io->cookie, I9100_MAX8997_REG_BUCK1DVS1,
		                    (uint8_t)I9100_MAX8997_BUCK1_1275MV)) {
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_PMIC_WRITE_FAIL;
		}
		uint8_t b1_chk = 0U;
		if (!io->pmic_read(io->cookie, I9100_MAX8997_REG_BUCK1DVS1, &b1_chk) ||
		    b1_chk != I9100_MAX8997_BUCK1_1275MV) {
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_PMIC_VERIFY_FAIL;
		}
		io->delay_us(io->cookie, I9100_MAX8997_BUCK1_SETTLE_US);

		/* Step 2 (UP): Restore CORE divider to /1 (1200 MHz) under IRQ-off */
		uint32_t was_irq = io->irq_disable(io->cookie);
		uint32_t orig_div0 = io->cmu_read(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF);
		io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, I9100_CLK_DIV_CPU0_1200MHZ);
		if (!i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit)) {
			io->cmu_write(io->cookie, I9100_CMU_CLK_DIV_CPU0_OFF, orig_div0);
			(void)i9100_cpu_boost_poll_eq(io, I9100_CMU_CLK_DIV_STAT_CPU0_OFF, 0xFFFFFFFFU, 0U, limit);
			io->irq_restore(io->cookie, was_irq);
			diag->dvfs_err_count++;
			return (int)I9100_CPU_BOOST_RC_DIV_TIMEOUT;
		}
		io->irq_restore(io->cookie, was_irq);
		diag->buck1_after = b1_chk;
		diag->div0_after = I9100_CLK_DIV_CPU0_1200MHZ;
		diag->armclk_after_mhz = 1200U;
		diag->dvfs_mode = 0U;
		diag->dvfs_up_count++;
		return (int)I9100_CPU_BOOST_RC_OK;
	}
}

#endif /* I9100_CPU_HW_DIAG_H */
