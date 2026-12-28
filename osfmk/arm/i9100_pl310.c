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
extern void i9100_pl310_mock_clean_l1(void);
extern uint32_t i9100_pl310_mock_irq_save(void);
extern void i9100_pl310_mock_irq_restore(uint32_t cpsr);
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
	0U, 0U,
	0U, 0U, 0U,
	0U, 0U
};

static uintptr_t i9100_pl310_base = 0U;
static volatile uint32_t i9100_pl310_spinlock = 0U;

static inline void pl310_smp_lock(void)
{
#if defined(__arm__) && !defined(I9100_PL310_HOST_TEST)
	uint32_t tmp, one = 1U;
	__asm__ __volatile__(
		"1: ldrex %0, [%1]\n\t"
		"   cmp %0, #0\n\t"
		"   beq 2f\n\t"
		"   wfe\n\t"
		"   b 1b\n\t"
		"2: strex %0, %2, [%1]\n\t"
		"   cmp %0, #0\n\t"
		"   bne 1b\n\t"
		"   dmb ish\n\t"
		: "=&r"(tmp)
		: "r"(&i9100_pl310_spinlock), "r"(one)
		: "cc", "memory");
#endif
}

static inline void pl310_smp_unlock(void)
{
#if defined(__arm__) && !defined(I9100_PL310_HOST_TEST)
	uint32_t zero = 0U;
	__asm__ __volatile__(
		"dmb ish\n\t"
		"str %1, [%0]\n\t"
		"dsb ish\n\t"
		"sev\n\t"
		:
		: "r"(&i9100_pl310_spinlock), "r"(zero)
		: "memory");
#endif
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && !defined(I9100_PL310_HOST_TEST) && defined(__arm__)
static uint32_t pl310_exynos_smc(uint32_t cmd, uint32_t arg1, uint32_t arg2, uint32_t arg3)
{
	register uint32_t r0 __asm__("r0") = cmd;
	register uint32_t r1 __asm__("r1") = arg1;
	register uint32_t r2 __asm__("r2") = arg2;
	register uint32_t r3 __asm__("r3") = arg3;
	__asm__ __volatile__(
		".arch_extension sec\n\t"
		"stmfd sp!, {r4-r11, lr}\n\t"
		"dsb sy\n\t"
		"smc #0\n\t"
		"dsb sy\n\t"
		"ldmfd sp!, {r4-r11, lr}"
		: "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
		:
		: "r12", "memory", "cc");
	return r0;
}
#endif

static inline uint32_t pl310_irq_save(void)
{
#if defined(I9100_PL310_HOST_TEST)
	return i9100_pl310_mock_irq_save();
#elif defined(__arm__)
	uint32_t cpsr;
	__asm__ __volatile__(
		"mrs %0, cpsr\n\t"
		"cpsid if\n\t"
		: "=r"(cpsr)
		:
		: "memory");
	return cpsr;
#else
	return 0U;
#endif
}

static inline void pl310_irq_restore(uint32_t cpsr)
{
#if defined(I9100_PL310_HOST_TEST)
	i9100_pl310_mock_irq_restore(cpsr);
#elif defined(__arm__)
	__asm__ __volatile__(
		"msr cpsr_c, %0\n\t"
		:
		: "r"(cpsr)
		: "memory");
#else
	(void)cpsr;
#endif
}

static void pl310_clean_l1_dcache_all(void)
{
#if defined(I9100_PL310_HOST_TEST)
	i9100_pl310_mock_clean_l1();
#elif defined(__arm__)
	/* Clean all L1 D-cache lines by Set/Way (DCCSW, level 0) to DRAM
	 * before enabling PL310 L2 so no dirty L1 lines are torn. */
	uint32_t ccsidr, line_shift, sets, ways, way_shift;
	uint32_t w, s;
	__asm__ __volatile__(
		"mov r0, #0\n\t"
		"mcr p15, 2, r0, c0, c0, 0\n\t"
		"isb\n\t"
		"mrc p15, 1, %0, c0, c0, 0\n\t"
		: "=r"(ccsidr)
		:
		: "r0", "memory");
	line_shift = (ccsidr & 7U) + 4U;
	ways = ((ccsidr >> 3) & 0x3FFU) + 1U;
	sets = ((ccsidr >> 13) & 0x7FFFU) + 1U;
	way_shift = (ways > 1U) ? (uint32_t)__builtin_clz(ways - 1U) : 0U;
	for (w = 0U; w < ways; w++) {
		for (s = 0U; s < sets; s++) {
			uint32_t sw = (w << way_shift) | (s << line_shift);
			__asm__ __volatile__(
				"mcr p15, 0, %0, c7, c10, 2"
				:: "r"(sw) : "memory");
		}
	}
	__asm__ __volatile__("dsb sy\n\tisb sy" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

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
	uint32_t tag_lat_after = 0U, data_lat_after = 0U;

	i9100_pl310_enabled = 0U;
	i9100_pl310_base = 0U;
	i9100_pl310_diag.magic = I9100_PL310_DIAG_MAGIC;
	i9100_pl310_diag.version = I9100_PL310_DIAG_VERSION;
	i9100_pl310_diag.boot_arg_on = 0U;
	i9100_pl310_diag.mapped = 0U;
	i9100_pl310_diag.tz_blocked = 0U;
	i9100_pl310_diag.inv_way_timeout = 0U;
	i9100_pl310_diag.sync_timeout = 0U;
	i9100_pl310_diag.l1_cleaned = 0U;
	i9100_pl310_diag.clean_inv_all_calls = 0U;
	i9100_pl310_diag.va_to_pa_fail = 0U;
	i9100_pl310_diag.tag_lat_after = 0U;
	i9100_pl310_diag.data_lat_after = 0U;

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
		uint32_t cpsr = pl310_irq_save();
		pl310_clean_l1_dcache_all();
		pl310_dsb();

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && !defined(I9100_PL310_HOST_TEST) && defined(__arm__)
		/* Exynos 4412 runs Non-Secure SVC under Samsung TrustZone: match the
		 * exact Stock SC-03E Android 4.3 exynos4_l2x0_init SMC parameters
		 * (AUX_CTRL=0x7C470001 mask=0xC200FFFF -> 0x7E470001, with FOZ bit 0=1
		 * matching TrustZone ACTLR.FOZ on all 4 cores; mismatching FOZ between
		 * Cortex-A9 ACTLR and PL310 causes AXI SLVERR / FSR=0x406 imprecise
		 * external aborts!). Keep PREFETCH_CTRL=0x30000007 & POWER_CTRL=0x3
		 * matching live Stock Android (0x10502F60/0x10502F80). */
		(void)pl310_exynos_smc((uint32_t)-22, 0x110U, 0x120U, 0x30000007U); /* SMC_CMD_L2X0SETUP1 */
		(void)pl310_exynos_smc((uint32_t)-23, 0x3U, 0x7C470001U, 0xC200FFFFU); /* SMC_CMD_L2X0SETUP2 */
		(void)pl310_exynos_smc((uint32_t)-24, 0U, 0U, 0U); /* SMC_CMD_L2X0INVALL */
		(void)pl310_exynos_smc((uint32_t)-21, 1U, 0U, 0U); /* SMC_CMD_L2X0CTRL */
		pl310_dsb();
		ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
#else
		{
			int inv_ok, sync_ok;
			/* Wave 36E-1: Clean all dirty L1 D-cache lines to DRAM while IRQs are
			 * masked, then program Exynos 4210 1200 MHz SRAM latencies (<2 2 1>,
			 * 0x110) and AUX_CTRL bit 22 (Shared Attribute Override) while keeping
			 * Data/Inst Prefetch bits 28/29 clear, BEFORE INV_WAY=0xFFFF & CTRL=1. */
			pl310_w32(base, I9100_PL310_REG_TAG_LATENCY, 0x00000110U);
			pl310_w32(base, I9100_PL310_REG_DATA_LATENCY, 0x00000110U);
			pl310_w32(base, I9100_PL310_REG_AUX_CTRL,
			          (aux_before & ~(I9100_PL310_AUX_DATA_PREFETCH |
			                          I9100_PL310_AUX_INST_PREFETCH)) |
			          I9100_PL310_AUX_SHARED_OVERRIDE);
			pl310_dsb();

			pl310_w32(base, I9100_PL310_REG_INV_WAY, I9100_PL310_INV_WAY_ALL);
			pl310_dsb();
			inv_ok = pl310_wait_clear(base, I9100_PL310_REG_INV_WAY, I9100_PL310_INV_WAY_ALL);
			if (!inv_ok) {
				ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
				aux_after  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
				tag_lat_after  = pl310_r32(base, I9100_PL310_REG_TAG_LATENCY);
				data_lat_after = pl310_r32(base, I9100_PL310_REG_DATA_LATENCY);
				pl310_irq_restore(cpsr);
				i9100_pl310_diag.l1_cleaned = 1U;
				i9100_pl310_diag.inv_way_timeout++;
				i9100_pl310_diag.ctrl_after = ctrl_after;
				i9100_pl310_diag.aux_after = aux_after;
				i9100_pl310_diag.tag_lat_after = tag_lat_after;
				i9100_pl310_diag.data_lat_after = data_lat_after;
				pl310_kprintf("i9100 PL310: INV_WAY timeout; L2 stays OFF\n");
				return;
			}

			sync_ok = pl310_sync_base(base);
			if (!sync_ok) {
				ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
				aux_after  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
				tag_lat_after  = pl310_r32(base, I9100_PL310_REG_TAG_LATENCY);
				data_lat_after = pl310_r32(base, I9100_PL310_REG_DATA_LATENCY);
				pl310_irq_restore(cpsr);
				i9100_pl310_diag.l1_cleaned = 1U;
				i9100_pl310_diag.ctrl_after = ctrl_after;
				i9100_pl310_diag.aux_after = aux_after;
				i9100_pl310_diag.tag_lat_after = tag_lat_after;
				i9100_pl310_diag.data_lat_after = data_lat_after;
				pl310_kprintf("i9100 PL310: CACHE_SYNC timeout; L2 stays OFF\n");
				return;
			}

			pl310_w32(base, I9100_PL310_REG_CTRL, 1U);
			pl310_dsb();
			ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
		}
#endif
		aux_after  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
		tag_lat_after  = pl310_r32(base, I9100_PL310_REG_TAG_LATENCY);
		data_lat_after = pl310_r32(base, I9100_PL310_REG_DATA_LATENCY);
		pl310_irq_restore(cpsr);
		i9100_pl310_diag.l1_cleaned = 1U;
	} else {
		ctrl_after = pl310_r32(base, I9100_PL310_REG_CTRL);
		aux_after  = pl310_r32(base, I9100_PL310_REG_AUX_CTRL);
		tag_lat_after  = pl310_r32(base, I9100_PL310_REG_TAG_LATENCY);
		data_lat_after = pl310_r32(base, I9100_PL310_REG_DATA_LATENCY);
	}

	/* TrustZone safety probe: verify CTRL bit 0 actually latched. */
	i9100_pl310_diag.ctrl_after = ctrl_after;
	i9100_pl310_diag.aux_after = aux_after;
	i9100_pl310_diag.tag_lat_after = tag_lat_after;
	i9100_pl310_diag.data_lat_after = data_lat_after;

	if ((ctrl_after & 1U) == 0U) {
		i9100_pl310_diag.tz_blocked = 1U;
		i9100_pl310_enabled = 0U;
		pl310_kprintf("i9100 PL310: TZ blocked direct CTRL write (id=%08x ctrl=%08x->%08x aux=%08x->%08x); L2 stays OFF\n",
		              cache_id, ctrl_before, ctrl_after, aux_before, aux_after);
		return;
	}

	pl310_dsb();
	i9100_pl310_enabled = 1U;
	pl310_kprintf("i9100 PL310: 1 MiB L2 enabled (id=%08x ctrl=%08x->%08x aux=%08x->%08x tag=%08x data=%08x)\n",
	              cache_id, ctrl_before, ctrl_after, aux_before, aux_after, tag_lat_after, data_lat_after);
}

void i9100_pl310_sync(void)
{
	uint32_t cpsr;
	if (!i9100_pl310_enabled || !i9100_pl310_base)
		return;
	cpsr = pl310_irq_save();
	pl310_smp_lock();
	(void)pl310_sync_base(i9100_pl310_base);
	pl310_smp_unlock();
	pl310_irq_restore(cpsr);
}

void i9100_pl310_clean_range(uint32_t pa, uint32_t len)
{
	uint32_t addr, rem, cpsr;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	cpsr = pl310_irq_save();
	pl310_smp_lock();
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
	pl310_smp_unlock();
	pl310_irq_restore(cpsr);
}

void i9100_pl310_inv_range(uint32_t pa, uint32_t len)
{
	uint32_t start, end, cpsr;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	cpsr = pl310_irq_save();
	pl310_smp_lock();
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
			pl310_smp_unlock();
			pl310_irq_restore(cpsr);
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
	pl310_smp_unlock();
	pl310_irq_restore(cpsr);
}

void i9100_pl310_clean_inv_range(uint32_t pa, uint32_t len)
{
	uint32_t addr, rem, cpsr;
	if (!i9100_pl310_enabled || !i9100_pl310_base || len == 0U)
		return;
	cpsr = pl310_irq_save();
	pl310_smp_lock();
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
	pl310_smp_unlock();
	pl310_irq_restore(cpsr);
}

void i9100_pl310_clean_inv_all(void)
{
	uint32_t cpsr;
	if (!i9100_pl310_enabled || !i9100_pl310_base)
		return;
	cpsr = pl310_irq_save();
	pl310_smp_lock();
	pl310_dsb();
	pl310_w32(i9100_pl310_base, I9100_PL310_REG_CLEAN_INV_WAY, I9100_PL310_INV_WAY_ALL);
	pl310_dsb();
	(void)pl310_wait_clear(i9100_pl310_base, I9100_PL310_REG_CLEAN_INV_WAY, I9100_PL310_INV_WAY_ALL);
	i9100_pl310_diag.clean_inv_all_calls++;
	(void)pl310_sync_base(i9100_pl310_base);
	pl310_smp_unlock();
	pl310_irq_restore(cpsr);
}

static int pl310_va_to_pa(uintptr_t va, uint32_t *pa_out)
{
#if defined(I9100_PL310_HOST_TEST)
	return i9100_pl310_mock_va_to_pa(va, pa_out);
#elif defined(__arm__)
	uint32_t cpsr, par;
	__asm__ __volatile__(
		"mrs %0, cpsr\n\t"
		"cpsid if\n\t"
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
		uintptr_t next;
		if (chunk > rem)
			chunk = rem;
		if (pl310_va_to_pa(cur, &pa))
			op(pa, chunk);
		else
			i9100_pl310_diag.va_to_pa_fail++;
		next = cur + chunk;
		rem -= chunk;
		if (next < cur)
			break;
		cur = next;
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
