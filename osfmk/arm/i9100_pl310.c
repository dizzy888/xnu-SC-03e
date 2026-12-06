/*
 * Samsung Galaxy S2 (GT-I9100 / Exynos 4210) ARM PL310 1 MiB L2 Cache
 * Safe opt-in enablement (boot-arg i9100l2cache=1) and Outer Cache maintenance.
 */
#include "i9100_pl310.h"

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)

#ifndef I9100_PL310_POLL_LIMIT
#define I9100_PL310_POLL_LIMIT 1000000U
#endif

#if defined(I9100_PL310_HOST_TEST)
extern int i9100_pl310_mock_parse_boot_arg(const char *name, uint32_t *val);
extern uintptr_t i9100_pl310_mock_io_map(uint32_t pa, uint32_t size);
extern uint32_t i9100_pl310_mock_r32(uintptr_t base, uint32_t off);
extern void i9100_pl310_mock_w32(uintptr_t base, uint32_t off, uint32_t val);
extern int i9100_pl310_mock_va_to_pa(uintptr_t va, uint32_t *pa_out);
extern void i9100_pl310_mock_dsb(void);
#define pl310_kprintf(...) ((void)0)
#else
#include <mach/vm_param.h>
#include <kern/debug.h>
#include <pexpert/pexpert.h>
#include <machine/machine_routines.h>
#define pl310_kprintf kprintf
#endif

volatile uint32_t i9100_pl310_enabled = 0U;
volatile struct i9100_pl310_diag i9100_pl310_diag = {
	I9100_PL310_DIAG_MAGIC,
	I9100_PL310_DIAG_VERSION,
	0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U,
	0U, 0U
};

static uintptr_t i9100_pl310_base = 0U;

static inline void pl310_dsb(void)
{
#if defined(I9100_PL310_HOST_TEST)
	i9100_pl310_mock_dsb();
#elif defined(__arm__)
	__asm__ __volatile__("dsb sy" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

static inline uint32_t pl310_r32(uintptr_t base, uint32_t off)
{
#if defined(I9100_PL310_HOST_TEST)
	return i9100_pl310_mock_r32(base, off);
#else
	return *(volatile uint32_t *)(base + off);
#endif
}

static inline void pl310_w32(uintptr_t base, uint32_t off, uint32_t val)
{
#if defined(I9100_PL310_HOST_TEST)
	i9100_pl310_mock_w32(base, off, val);
#else
	*(volatile uint32_t *)(base + off) = val;
#endif
}

static int pl310_wait_clear(uintptr_t base, uint32_t off, uint32_t mask)
{
	uint32_t n;
	for (n = 0U; n < I9100_PL310_POLL_LIMIT; n++) {
		if ((pl310_r32(base, off) & mask) == 0U)
			return 1;
	}
	return 0;
}

static int pl310_sync_base(uintptr_t base)
{
	pl310_dsb();
	pl310_w32(base, I9100_PL310_REG_CACHE_SYNC, 0U);
	if (!pl310_wait_clear(base, I9100_PL310_REG_CACHE_SYNC, 1U)) {
		i9100_pl310_diag.sync_timeout++;
		return 0;
	}
	pl310_dsb();
	i9100_pl310_diag.sync_calls++;
	return 1;
}

void i9100_pl310_init(void)
{
	uint32_t enable_arg = 0U;
	uintptr_t base;
	uint32_t cache_id, ctrl_before, aux_before, ctrl_after, aux_after;

	i9100_pl310_enabled = 0U;
	i9100_pl310_base = 0U;
	i9100_pl310_diag.magic = I9100_PL310_DIAG_MAGIC;
	i9100_pl310_diag.version = I9100_PL310_DIAG_VERSION;
	i9100_pl310_diag.boot_arg_on = 0U;
	i9100_pl310_diag.mapped = 0U;
	i9100_pl310_diag.tz_blocked = 0U;
	i9100_pl310_diag.inv_way_timeout = 0U;
	i9100_pl310_diag.sync_timeout = 0U;

#if defined(I9100_PL310_HOST_TEST)
	if (!i9100_pl310_mock_parse_boot_arg("i9100l2cache", &enable_arg) || !enable_arg)
		return;
	i9100_pl310_diag.boot_arg_on = 1U;
	base = i9100_pl310_mock_io_map(I9100_PL310_PA, I9100_PL310_SIZE);
#else
	if (!PE_parse_boot_argn("i9100l2cache", &enable_arg, sizeof(enable_arg)) || !enable_arg)
		return;
	i9100_pl310_diag.boot_arg_on = 1U;
	base = (uintptr_t)ml_io_map(I9100_PL310_PA, I9100_PL310_SIZE);
#endif
	if (!base) {
		pl310_kprintf("i9100 PL310: ml_io_map(0x%08x) failed; L2 stays OFF\n", I9100_PL310_PA);
		return;
	}

	i9100_pl310_base = base;
	i9100_pl310_diag.mapped = 1U;

	pl310_dsb();
	cache_id    = pl310_r32(base, I9100_PL310_REG_CACHE_ID);
	ctrl_before = pl310_r32(base, I9100_PL310_REG_CTRL);
	aux_before  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
	i9100_pl310_diag.cache_id = cache_id;
	i9100_pl310_diag.ctrl_before = ctrl_before;
	i9100_pl310_diag.aux_before = aux_before;

	if ((ctrl_before & 1U) == 0U) {
		/* Preserve Way-size/Associativity bits; enable Data + Inst Prefetch only.
		 * Do not enable Full Line of Zero (bit 0) to avoid ACTLR mismatch faults. */
		uint32_t aux_new = aux_before | I9100_PL310_AUX_DATA_PREFETCH | I9100_PL310_AUX_INST_PREFETCH;
		pl310_w32(base, I9100_PL310_REG_AUX_CTRL, aux_new);
		pl310_dsb();

		pl310_w32(base, I9100_PL310_REG_INV_WAY, I9100_PL310_INV_WAY_ALL);
		pl310_dsb();
		if (!pl310_wait_clear(base, I9100_PL310_REG_INV_WAY, I9100_PL310_INV_WAY_ALL)) {
			i9100_pl310_diag.inv_way_timeout++;
			i9100_pl310_diag.ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
			i9100_pl310_diag.aux_after = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
			pl310_kprintf("i9100 PL310: INV_WAY timeout; L2 stays OFF\n");
			return;
		}

		if (!pl310_sync_base(base)) {
			i9100_pl310_diag.ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
			i9100_pl310_diag.aux_after = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
			pl310_kprintf("i9100 PL310: CACHE_SYNC timeout; L2 stays OFF\n");
			return;
		}

		pl310_w32(base, I9100_PL310_REG_CTRL, 1U);
		pl310_dsb();
	}

	/* TrustZone safety probe: verify CTRL bit 0 actually latched. */
	ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
	aux_after  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
	i9100_pl310_diag.ctrl_after = ctrl_after;
	i9100_pl310_diag.aux_after = aux_after;

	if ((ctrl_after & 1U) == 0U) {
		i9100_pl310_diag.tz_blocked = 1U;
		i9100_pl310_enabled = 0U;
		pl310_kprintf("i9100 PL310: TZ blocked direct CTRL write (id=%08x ctrl=%08x->%08x aux=%08x->%08x); L2 stays OFF\n",
		              cache_id, ctrl_before, ctrl_after, aux_before, aux_after);
		return;
	}

	pl310_dsb();
	i9100_pl310_enabled = 1U;
	pl310_kprintf("i9100 PL310: 1 MiB L2 enabled (id=%08x ctrl=%08x->%08x aux=%08x->%08x)\n",
	              cache_id, ctrl_before, ctrl_after, aux_before, aux_after);
}

void i9100_pl310_sync(void)
{
	if (!i9100_pl310_enabled || !i9100_pl310_base)
		return;
	(void)pl310_sync_base(i9100_pl310_base);
}

void i9100_pl310_clean_range(uint32_t pa, uint32_t len)
{
	uint32_t addr, rem;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	addr = pa & ~(I9100_PL310_LINE_SIZE - 1U);
	rem = len + (pa & (I9100_PL310_LINE_SIZE - 1U));
	while (rem > 0U) {
		pl310_w32(i9100_pl310_base, I9100_PL310_REG_CLEAN_PA, addr);
		if (rem <= I9100_PL310_LINE_SIZE)
			break;
		addr += I9100_PL310_LINE_SIZE;
		rem -= I9100_PL310_LINE_SIZE;
	}
	i9100_pl310_diag.clean_calls++;
	(void)pl310_sync_base(i9100_pl310_base);
}

void i9100_pl310_inv_range(uint32_t pa, uint32_t len)
{
	uint32_t start, end;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	start = pa;
	end = pa + len;
	if (end < start)
		end = 0xFFFFFFFFU;
	/* Clean+Invalidate partial leading/trailing lines to protect adjacent data. */
	if ((start & (I9100_PL310_LINE_SIZE - 1U)) != 0U) {
		uint32_t aligned = start & ~(I9100_PL310_LINE_SIZE - 1U);
		pl310_w32(i9100_pl310_base, I9100_PL310_REG_CLEAN_INV_PA, aligned);
		start = aligned + I9100_PL310_LINE_SIZE;
		if (start <= aligned) {
			i9100_pl310_diag.inv_calls++;
			(void)pl310_sync_base(i9100_pl310_base);
			return;
		}
	}
	if (start < end && (end & (I9100_PL310_LINE_SIZE - 1U)) != 0U) {
		end &= ~(I9100_PL310_LINE_SIZE - 1U);
		pl310_w32(i9100_pl310_base, I9100_PL310_REG_CLEAN_INV_PA, end);
	}
	while (start < end) {
		pl310_w32(i9100_pl310_base, I9100_PL310_REG_INV_PA, start);
		if (end - start <= I9100_PL310_LINE_SIZE)
			break;
		start += I9100_PL310_LINE_SIZE;
	}
	i9100_pl310_diag.inv_calls++;
	(void)pl310_sync_base(i9100_pl310_base);
}

void i9100_pl310_clean_inv_range(uint32_t pa, uint32_t len)
{
	uint32_t addr, rem;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	addr = pa & ~(I9100_PL310_LINE_SIZE - 1U);
	rem = len + (pa & (I9100_PL310_LINE_SIZE - 1U));
	while (rem > 0U) {
		pl310_w32(i9100_pl310_base, I9100_PL310_REG_CLEAN_INV_PA, addr);
		if (rem <= I9100_PL310_LINE_SIZE)
			break;
		addr += I9100_PL310_LINE_SIZE;
		rem -= I9100_PL310_LINE_SIZE;
	}
	i9100_pl310_diag.clean_inv_calls++;
	(void)pl310_sync_base(i9100_pl310_base);
}

static int pl310_va_to_pa(uintptr_t va, uint32_t *pa_out)
{
#if defined(I9100_PL310_HOST_TEST)
	return i9100_pl310_mock_va_to_pa(va, pa_out);
#elif defined(__arm__)
	uint32_t cpsr, par;
	__asm__ __volatile__(
		"mrs %0, cpsr\n\t"
		"cpsid i\n\t"
		"mcr p15, 0, %2, c7, c8, 0\n\t"
		"isb\n\t"
		"mrc p15, 0, %1, c7, c4, 0\n\t"
		"msr cpsr_c, %0\n\t"
		: "=&r"(cpsr), "=&r"(par)
		: "r"((uint32_t)va)
		: "memory");
	if (par & 1U)
		return 0;
	*pa_out = (par & 0xFFFFF000U) | ((uint32_t)va & 0x00000FFFU);
	return 1;
#else
	*pa_out = (uint32_t)va;
	return 1;
#endif
}

static void pl310_walk_va_range(uintptr_t va, uint32_t len,
                                void (*op)(uint32_t pa, uint32_t chunk))
{
	uint32_t rem = len;
	uintptr_t cur = va;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	while (rem > 0U) {
		uint32_t page_off = (uint32_t)(cur & 0xFFFU);
		uint32_t chunk = 4096U - page_off;
		uint32_t pa = 0U;
		if (chunk > rem)
			chunk = rem;
		if (pl310_va_to_pa(cur, &pa))
			op(pa, chunk);
		cur += chunk;
		rem -= chunk;
	}
}

void i9100_pl310_clean_va_range(uintptr_t va, uint32_t len)
{
	pl310_walk_va_range(va, len, i9100_pl310_clean_range);
}

void i9100_pl310_inv_va_range(uintptr_t va, uint32_t len)
{
	pl310_walk_va_range(va, len, i9100_pl310_inv_range);
}

void i9100_pl310_clean_inv_va_range(uintptr_t va, uint32_t len)
{
	pl310_walk_va_range(va, len, i9100_pl310_clean_inv_range);
}

#endif /* BOARD_CONFIG_EXYNOS4210_I9100 */
