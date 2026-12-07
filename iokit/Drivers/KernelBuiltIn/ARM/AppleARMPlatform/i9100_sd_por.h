/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Samsung Galaxy S2 (GT-I9100) MicroSD (SDHCI2 / MAX8997 LDO17) true POR
 * power-cycle with GPK2 anti-back-powering drain.
 *
 * Strictly touches ONLY SD2 pins GPK2[0,1,3,4,5,6]; GPK2[2] (ALS SDA) and
 * GPK2[7] are masked out and guaranteed invariant across CON/DAT/PUD writes.
 */

#ifndef IOS7_I9100_SD_POR_H
#define IOS7_I9100_SD_POR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Exynos 4210 GPK2 register word offsets from GPIO2 base (0x11000000). */
#define I9100_GPK2_CON_OFF  (0x80U / 4U)
#define I9100_GPK2_DAT_OFF  (0x84U / 4U)
#define I9100_GPK2_PUD_OFF  (0x88U / 4U)
#define I9100_GPK2_DRV_OFF  (0x8cU / 4U)

/* SD2 pin masks: pins {0, 1, 3, 4, 5, 6}. Pin 2 (ALS SDA) and Pin 7 excluded. */
#define I9100_GPK2_SD2_CON_MASK  0x0ffff0ffU
#define I9100_GPK2_SD2_CON_OUT   0x01111011U
#define I9100_GPK2_SD2_DAT_MASK  0x0000007bU
#define I9100_GPK2_SD2_PUD_MASK  0x00003fcfU

/* MAX8997 PMIC (I2C5 slave 0x66) LDO17CTRL (VTF 3.0V). */
#define I9100_MAX8997_LDO17_REG  0x4bU
#define I9100_MAX8997_LDO17_OFF  0x2cU /* bit[7:6]=00 OFF, sel=0x2c (3.0V) */
#define I9100_MAX8997_LDO17_ON   0xecU /* bit[7:6]=11 ON,  sel=0x2c (3.0V) */
#define I9100_MAX8997_LDO_MODE_MASK 0xc0U

/* POR timing & deep-retry policy. */
#define I9100_SD_POR_OFF_US_FIRST      100000U
#define I9100_SD_POR_OFF_US_DEEP       250000U
#define I9100_SD_POR_ON_SETTLE_US      25000U
#define I9100_SD_POR_SDSC_SECTOR_LIMIT 4194304ULL /* 2 GiB (SDSC max) */
#define I9100_SD_POR_DIAG_MAGIC        0x504f5231U /* 'POR1' */

struct i9100_sd_por_diag {
	uint32_t magic;
	uint32_t por_runs;
	uint32_t por_ok_runs;
	uint32_t last_off_delay_us;
	uint32_t ldo17_before;
	uint32_t ldo17_off;
	uint32_t ldo17_on;
	uint32_t ldo17_verified;
	uint32_t gpk2_saved_con;
	uint32_t gpk2_saved_dat;
	uint32_t gpk2_saved_pud;
	uint32_t gpk2_drained_con;
	uint32_t gpk2_drained_dat;
	uint32_t gpk2_drained_pud;
	uint32_t gpk2_restored_con;
	uint32_t gpk2_restored_dat;
	uint32_t gpk2_restored_pud;
	int32_t  pass1_rc;
	uint32_t pass1_sdhc;
	uint32_t pass1_ocr;
	uint32_t pass1_sectors_lo;
	uint32_t pass1_sectors_hi;
	int32_t  pass2_rc;
	uint32_t pass2_sdhc;
	uint32_t pass2_ocr;
	uint32_t pass2_sectors_lo;
	uint32_t pass2_sectors_hi;
	uint32_t deep_retry_triggered;
	uint32_t card_absent;
};

struct i9100_sd_por_ops {
	void *ctx;
	void (*stop_host)(void *ctx);
	int  (*drain_gpk2)(void *ctx, uint32_t *saved_con, uint32_t *saved_dat,
	                   uint32_t *saved_pud, uint32_t *drained_con,
	                   uint32_t *drained_dat, uint32_t *drained_pud);
	int  (*restore_gpk2)(void *ctx, uint32_t *restored_con,
	                     uint32_t *restored_dat, uint32_t *restored_pud);
	int  (*pmic_begin)(void *ctx);
	int  (*pmic_read)(void *ctx, uint8_t reg, uint8_t *val);
	int  (*pmic_write)(void *ctx, uint8_t reg, uint8_t val);
	void (*pmic_end)(void *ctx);
	void (*delay_us)(void *ctx, uint32_t us);
	void (*reset_card)(void *ctx);
	int  (*probe_card)(void *ctx, int *out_sdhc, uint32_t *out_ocr,
	                   uint64_t *out_sectors);
	/* Optional card-detect check: return non-zero if microSD slot is empty. */
	int  (*card_detect_absent)(void *ctx);
};

/* Apply anti-back-powering drain to GPK2[0,1,3,4,5,6] ONLY:
 *   1. Clear PUD -> Pull-None
 *   2. Clear DAT -> Output latch 0
 *   3. Set CON   -> Output (0x1) driving 0V
 * GPK2[2] (ALS SDA) and GPK2[7] bits are never modified. */
static inline void i9100_sd_gpk2_drain_apply(
	volatile uint32_t *gpio,
	uint32_t *saved_con, uint32_t *saved_dat, uint32_t *saved_pud,
	uint32_t *drained_con, uint32_t *drained_dat, uint32_t *drained_pud)
{
	uint32_t con = gpio[I9100_GPK2_CON_OFF];
	uint32_t dat = gpio[I9100_GPK2_DAT_OFF];
	uint32_t pud = gpio[I9100_GPK2_PUD_OFF];

	if (saved_con) *saved_con = con;
	if (saved_dat) *saved_dat = dat;
	if (saved_pud) *saved_pud = pud;

	gpio[I9100_GPK2_PUD_OFF] = pud & ~I9100_GPK2_SD2_PUD_MASK;
	gpio[I9100_GPK2_DAT_OFF] = dat & ~I9100_GPK2_SD2_DAT_MASK;
	gpio[I9100_GPK2_CON_OFF] = (con & ~I9100_GPK2_SD2_CON_MASK) | I9100_GPK2_SD2_CON_OUT;

	if (drained_con) *drained_con = gpio[I9100_GPK2_CON_OFF];
	if (drained_dat) *drained_dat = gpio[I9100_GPK2_DAT_OFF];
	if (drained_pud) *drained_pud = gpio[I9100_GPK2_PUD_OFF];
}

static inline int i9100_sd_por_needs_deep_retry(int rc, int sdhc, uint64_t sectors)
{
	if (rc != 0) return 1;
	if (sdhc == 0) return 1;
	if (sectors <= I9100_SD_POR_SDSC_SECTOR_LIMIT) return 1;
	return 0;
}

/* Execute one complete anti-back-powering LDO17 POR cycle.
 * Returns 0 if GPIO drain/restore succeeded (check diag->ldo17_verified for PMIC),
 * or non-zero if GPIO drain or restore failed. */
static inline int i9100_sd_por_cycle(
	const struct i9100_sd_por_ops *ops,
	uint32_t off_delay_us,
	struct i9100_sd_por_diag *diag)
{
	uint32_t sc = 0, sd = 0, sp = 0, dc = 0, dd = 0, dp = 0;
	uint32_t rc_con = 0, rc_dat = 0, rc_pud = 0;
	uint8_t before = 0, off_val = 0, on_val = 0;
	int pmic_open = 0, off_written = 0, off_ok = 0, on_ok = 0;
	int drain_rc, restore_rc;

	if (!ops || !diag) return -1;

	if (ops->stop_host) ops->stop_host(ops->ctx);

	drain_rc = ops->drain_gpk2(ops->ctx, &sc, &sd, &sp, &dc, &dd, &dp);
	if (drain_rc != 0) return drain_rc;

	diag->por_runs++;
	diag->last_off_delay_us = off_delay_us;
	if (diag->por_runs == 1U) {
		diag->gpk2_saved_con = sc;
		diag->gpk2_saved_dat = sd;
		diag->gpk2_saved_pud = sp;
	}
	diag->gpk2_drained_con = dc;
	diag->gpk2_drained_dat = dd;
	diag->gpk2_drained_pud = dp;

	if (ops->pmic_begin && ops->pmic_begin(ops->ctx) == 0) {
		pmic_open = 1;
		if (ops->pmic_read(ops->ctx, I9100_MAX8997_LDO17_REG, &before) == 0) {
			if (diag->por_runs == 1U) diag->ldo17_before = before;
			if (ops->pmic_write(ops->ctx, I9100_MAX8997_LDO17_REG, I9100_MAX8997_LDO17_OFF) == 0) {
				off_written = 1;
				if (ops->pmic_read(ops->ctx, I9100_MAX8997_LDO17_REG, &off_val) == 0 &&
				    (off_val & I9100_MAX8997_LDO_MODE_MASK) == 0U) {
					off_ok = 1;
				}
				ops->delay_us(ops->ctx, off_delay_us);
			}
			if (ops->pmic_write(ops->ctx, I9100_MAX8997_LDO17_REG, I9100_MAX8997_LDO17_ON) == 0) {
				if (ops->pmic_read(ops->ctx, I9100_MAX8997_LDO17_REG, &on_val) == 0 &&
				    on_val == I9100_MAX8997_LDO17_ON) {
					on_ok = 1;
				}
			}
		}
	}
	if (pmic_open && ops->pmic_end) ops->pmic_end(ops->ctx);

	diag->ldo17_off = off_val;
	diag->ldo17_on = on_val;
	diag->ldo17_verified = (off_ok && on_ok) ? 1U : 0U;
	if (diag->ldo17_verified) diag->por_ok_runs++;

	if (on_ok || off_written) {
		ops->delay_us(ops->ctx, I9100_SD_POR_ON_SETTLE_US);
	}

	restore_rc = ops->restore_gpk2(ops->ctx, &rc_con, &rc_dat, &rc_pud);
	diag->gpk2_restored_con = rc_con;
	diag->gpk2_restored_dat = rc_dat;
	diag->gpk2_restored_pud = rc_pud;
	return restore_rc;
}

/* Two-pass POR + probe state machine:
 *   Pass 1: 100 ms POR + probe.
 *   Pass 2 (at most 1 retry): if Pass 1 failed or enumerated SDSC / <= 2 GiB,
 *           reset card state, run 250 ms deep POR, and re-probe. */
static inline int i9100_sd_por_probe_with_retry(
	const struct i9100_sd_por_ops *ops,
	struct i9100_sd_por_diag *diag)
{
	int por_rc, rc;
	int sdhc = 0;
	uint32_t ocr = 0;
	uint64_t sectors = 0;

	if (!ops || !diag) return -1;
	diag->magic = I9100_SD_POR_DIAG_MAGIC;

	/* Fast exit when external microSD slot is empty (e.g. eMMC iOS 6 boot):
	 * avoid pointless 100ms/250ms LDO17 POR cycles and probe timeouts. */
	if (ops->card_detect_absent && ops->card_detect_absent(ops->ctx)) {
		diag->card_absent = 1U;
		diag->pass1_rc = -5; /* I9100_SD_NODEV */
		return -5;
	}

	por_rc = i9100_sd_por_cycle(ops, I9100_SD_POR_OFF_US_FIRST, diag);
	if (por_rc != 0) return por_rc;

	rc = ops->probe_card(ops->ctx, &sdhc, &ocr, &sectors);
	diag->pass1_rc = rc;
	diag->pass1_sdhc = (uint32_t)sdhc;
	diag->pass1_ocr = ocr;
	diag->pass1_sectors_lo = (uint32_t)(sectors & 0xffffffffULL);
	diag->pass1_sectors_hi = (uint32_t)(sectors >> 32);

	if (i9100_sd_por_needs_deep_retry(rc, sdhc, sectors)) {
		if (ops->card_detect_absent && ops->card_detect_absent(ops->ctx)) {
			diag->card_absent = 1U;
			return rc;
		}
		diag->deep_retry_triggered = 1U;
		if (ops->reset_card) ops->reset_card(ops->ctx);
		por_rc = i9100_sd_por_cycle(ops, I9100_SD_POR_OFF_US_DEEP, diag);
		if (por_rc != 0) return por_rc;

		sdhc = 0;
		ocr = 0;
		sectors = 0;
		rc = ops->probe_card(ops->ctx, &sdhc, &ocr, &sectors);
		diag->pass2_rc = rc;
		diag->pass2_sdhc = (uint32_t)sdhc;
		diag->pass2_ocr = ocr;
		diag->pass2_sectors_lo = (uint32_t)(sectors & 0xffffffffULL);
		diag->pass2_sectors_hi = (uint32_t)(sectors >> 32);
	}

	return rc;
}

#ifdef __cplusplus
}
#endif

#endif /* IOS7_I9100_SD_POR_H */
