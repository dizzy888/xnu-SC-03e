/*
 * Samsung Galaxy S2 (GT-I9100 / Exynos 4210) ARM PL310 1 MiB L2 Cache
 * Safe opt-in enablement (boot-arg i9100l2cache=1) and Outer Cache maintenance.
 *
 * Zero-regression guarantee: disabled by default (_i9100_pl310_enabled == 0);
 * if TrustZone blocks direct Non-Secure CTRL writes, safely degrades to OFF.
 */
#ifndef _ARM_I9100_PL310_H_
#define _ARM_I9100_PL310_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define I9100_PL310_PA               0x10502000U
#define I9100_PL310_SIZE             0x00001000U
#define I9100_PL310_LINE_SIZE        32U

#define I9100_PL310_REG_CACHE_ID     0x000U
#define I9100_PL310_REG_CTRL         0x100U
#define I9100_PL310_REG_AUX_CTRL     0x104U
#define I9100_PL310_REG_TAG_LATENCY  0x108U
#define I9100_PL310_REG_DATA_LATENCY 0x10CU
#define I9100_PL310_REG_CACHE_SYNC   0x730U
#define I9100_PL310_REG_INV_PA       0x770U
#define I9100_PL310_REG_INV_WAY      0x77CU
#define I9100_PL310_REG_CLEAN_PA     0x7B0U
#define I9100_PL310_REG_CLEAN_INV_PA 0x7F0U
#define I9100_PL310_REG_CLEAN_INV_WAY 0x7FCU

#define I9100_PL310_AUX_SHARED_OVERRIDE (1U << 22)
#define I9100_PL310_AUX_DATA_PREFETCH (1U << 28)
#define I9100_PL310_AUX_INST_PREFETCH (1U << 29)
#define I9100_PL310_INV_WAY_ALL       0x0000FFFFU

/* Little-endian ASCII "L2C1" */
#define I9100_PL310_DIAG_MAGIC       0x3143324CU
#define I9100_PL310_DIAG_VERSION     2U

struct i9100_pl310_diag {
	uint32_t magic;
	uint32_t version;
	uint32_t cache_id;
	uint32_t boot_arg_on;
	uint32_t mapped;
	uint32_t tz_blocked;
	uint32_t ctrl_before;
	uint32_t ctrl_after;
	uint32_t aux_before;
	uint32_t aux_after;
	uint32_t clean_calls;
	uint32_t inv_calls;
	uint32_t clean_inv_calls;
	uint32_t sync_calls;
	uint32_t inv_way_timeout;
	uint32_t sync_timeout;
	uint32_t l1_cleaned;
	uint32_t clean_inv_all_calls;
	uint32_t va_to_pa_fail;
	uint32_t tag_lat_after;
	uint32_t data_lat_after;
};

extern volatile uint32_t i9100_pl310_enabled;
extern volatile struct i9100_pl310_diag i9100_pl310_diag;

void i9100_pl310_init(void);
void i9100_pl310_sync(void);
void i9100_pl310_clean_range(uint32_t pa, uint32_t len);
void i9100_pl310_inv_range(uint32_t pa, uint32_t len);
void i9100_pl310_clean_inv_range(uint32_t pa, uint32_t len);
void i9100_pl310_clean_inv_all(void);

void i9100_pl310_clean_va_range(uintptr_t va, uint32_t len);
void i9100_pl310_inv_va_range(uintptr_t va, uint32_t len);
void i9100_pl310_clean_inv_va_range(uintptr_t va, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* _ARM_I9100_PL310_H_ */
