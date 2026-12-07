/*
 * Samsung Galaxy S2 (GT-I9100 / Exynos 4210) Dual-Core Cortex-A9 SMP
 * Stage S1 (i9100smp=1): SCU + ACTLR.SMP|FW + S=1 + IS broadcast (real_ncpus=1)
 * Stage S2 (i9100smp=2): CPU1 wake heartbeat probe + safe WFI park (no scheduler)
 */
#include "i9100_smp.h"

#if defined(BOARD_CONFIG_EXYNOS4210_I9100)

#if defined(I9100_SMP_HOST_TEST)
extern int i9100_smp_mock_parse_boot_arg(const char *name, uint32_t *val);
extern uintptr_t i9100_smp_mock_io_map(uint32_t pa, uint32_t size);
extern uint32_t i9100_smp_mock_r32(uintptr_t base, uint32_t off);
extern void i9100_smp_mock_w32(uintptr_t base, uint32_t off, uint32_t val);
extern uint32_t i9100_smp_mock_read_actlr(void);
extern void i9100_smp_mock_write_actlr(uint32_t val);
extern uint32_t i9100_smp_mock_read_mpidr(void);
extern void i9100_smp_mock_dsb(void);
extern void i9100_smp_mock_isb(void);
extern void i9100_smp_mock_sev(void);
extern uint32_t i9100_smp_mock_kvtophys(uintptr_t va);
extern void i9100_smp_mock_clean_range(uintptr_t va, uint32_t pa, uint32_t len);
extern void i9100_smp_mock_inv_range(uintptr_t va, uint32_t pa, uint32_t len);
extern void i9100_smp_mock_on_poll(struct i9100_smp_cpu1_mailbox *mbox, uint32_t iter);
#define smp_kprintf(...) ((void)0)
#else
#include <mach/vm_param.h>
#include <kern/debug.h>
#include <arm/pmap.h>
#include <pexpert/pexpert.h>
#include <machine/machine_routines.h>
#include "i9100_pl310.h"
extern void arm_dcache_wbinv_range(vm_offset_t va, vm_size_t len);
extern void arm_dcache_inv_range(vm_offset_t va, vm_size_t len);
#define smp_kprintf kprintf
#endif

/* Default OFF (0) for 100% zero-regression on single-core baseline. */
volatile uint32_t i9100_smp_enabled = 0U;
volatile uint32_t i9100_smp_shareable = 0U;
volatile struct i9100_smp_diag i9100_smp_diag = {
	I9100_SMP_DIAG_MAGIC,
	I9100_SMP_DIAG_VERSION,
	0U, 0U,
	0U, 0U, 0U,
	0U, 0U, 0U,
	0U, 0U,
	0U, 0U, 0U, 0U,
	I9100_SMP_ERR_NONE,
	0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U,
	0U, 0U
};

static uint32_t i9100_smp_boot_arg_parsed = 0U;

/*
 * 4 KiB-aligned page holding the position-independent ARMv7 CPU1 wake
 * trampoline at +0x000 and struct i9100_smp_cpu1_mailbox at +0x100.
 * CPU1 executes with MMU OFF & D-cache OFF, writes MPIDR/ACTLR/magic/heartbeat
 * directly to DRAM, issues DSB+SEV, and parks safely in a WFI loop forever.
 */
static uint32_t i9100_smp_cpu1_page[1024] __attribute__((aligned(4096)));

static const uint32_t i9100_smp_cpu1_trampoline[17] = {
	0xF10C01C0U, /* 0x00: cpsid aif */
	0xE28F00F4U, /* 0x04: add   r0, pc, #0xF4  ; r0 = page_pa + 0x100 (mailbox) */
	0xEE101FB0U, /* 0x08: mrc   p15, 0, r1, c0, c0, 5 ; MPIDR */
	0xEE112F30U, /* 0x0C: mrc   p15, 0, r2, c1, c0, 1 ; ACTLR */
	0xE5801008U, /* 0x10: str   r1, [r0, #8]   ; mailbox->mpidr */
	0xE580200CU, /* 0x14: str   r2, [r0, #12]  ; mailbox->actlr */
	0xE59F3020U, /* 0x18: ldr   r3, [pc, #32]  ; literal @ 0x40 ("SMP2") */
	0xE5803000U, /* 0x1C: str   r3, [r0, #0]   ; mailbox->magic */
	0xF57FF04FU, /* 0x20: dsb   sy */
	0xE5903004U, /* 0x24: ldr   r3, [r0, #4]   ; mailbox->heartbeat */
	0xE2833001U, /* 0x28: add   r3, r3, #1 */
	0xE5803004U, /* 0x2C: str   r3, [r0, #4]   ; publish heartbeat */
	0xF57FF04FU, /* 0x30: dsb   sy */
	0xE320F004U, /* 0x34: sev */
	0xE320F003U, /* 0x38: wfi */
	0xEAFFFFFDU, /* 0x3C: b     .-4            ; stay parked in WFI forever */
	I9100_SMP_CPU1_MAGIC /* 0x40: .word 0x32504D53 ("SMP2") */
};

static inline void smp_dsb(void)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_dsb();
#elif defined(__arm__)
	__asm__ __volatile__("dsb sy" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

static inline void smp_isb(void)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_isb();
#elif defined(__arm__)
	__asm__ __volatile__("isb sy" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

static inline void smp_sev(void)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_sev();
#elif defined(__arm__)
	__asm__ __volatile__("dsb sy\n\tsev" ::: "memory");
#else
	__asm__ __volatile__("" ::: "memory");
#endif
}

static inline uint32_t smp_r32(uintptr_t base, uint32_t off)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_r32(base, off);
#else
	return *(volatile uint32_t *)(base + off);
#endif
}

static inline void smp_w32(uintptr_t base, uint32_t off, uint32_t val)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_w32(base, off, val);
#else
	*(volatile uint32_t *)(base + off) = val;
#endif
}

static inline uintptr_t smp_io_map(uint32_t pa, uint32_t size)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_io_map(pa, size);
#else
	return (uintptr_t)ml_io_map(pa, size);
#endif
}

static inline uint32_t smp_read_actlr(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_actlr();
#elif defined(__arm__)
	uint32_t val;
	__asm__ __volatile__("mrc p15, 0, %0, c1, c0, 1" : "=r"(val));
	return val;
#else
	return 0U;
#endif
}

static inline void smp_write_actlr(uint32_t val)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_write_actlr(val);
#elif defined(__arm__)
	__asm__ __volatile__(
		"mcr p15, 0, %0, c1, c0, 1\n\t"
		"isb sy\n\t"
		"dsb sy"
		:: "r"(val) : "memory");
#else
	(void)val;
#endif
}

static inline uint32_t smp_read_mpidr(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_mpidr();
#elif defined(__arm__)
	uint32_t val;
	__asm__ __volatile__("mrc p15, 0, %0, c0, c0, 5" : "=r"(val));
	return val;
#else
	return 0U;
#endif
}

static inline uint32_t smp_kvtophys(uintptr_t va)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_kvtophys(va);
#else
	return (uint32_t)kvtophys((vm_offset_t)va);
#endif
}

static inline void smp_clean_range(uintptr_t va, uint32_t pa, uint32_t len)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_clean_range(va, pa, len);
#else
	arm_dcache_wbinv_range((vm_offset_t)va, (vm_size_t)len);
	i9100_pl310_clean_inv_range(pa, len);
#endif
}

static inline void smp_inv_range(uintptr_t va, uint32_t pa, uint32_t len)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_inv_range(va, pa, len);
#else
	/* L2 invalidate BEFORE L1 invalidate per ARMv7 outer-cache rule. */
	i9100_pl310_inv_range(pa, len);
	arm_dcache_inv_range((vm_offset_t)va, (vm_size_t)len);
#endif
}

void i9100_smp_early_parse_boot_arg(void)
{
	uint32_t stage = 0U;

	i9100_smp_enabled = 0U;
	i9100_smp_shareable = 0U;
	i9100_smp_boot_arg_parsed = 1U;

	i9100_smp_diag.magic = I9100_SMP_DIAG_MAGIC;
	i9100_smp_diag.version = I9100_SMP_DIAG_VERSION;
	i9100_smp_diag.requested_stage = 0U;
	i9100_smp_diag.active_stage = 0U;
	i9100_smp_diag.scu_config = 0U;
	i9100_smp_diag.scu_ctrl_before = 0U;
	i9100_smp_diag.scu_ctrl_after = 0U;
	i9100_smp_diag.actlr_before = 0U;
	i9100_smp_diag.actlr_after = 0U;
	i9100_smp_diag.mpidr_cpu0 = 0U;
	i9100_smp_diag.pmu_core1_status_before = 0U;
	i9100_smp_diag.pmu_core1_status_after = 0U;
	i9100_smp_diag.cpu1_wake_attempted = 0U;
	i9100_smp_diag.cpu1_heartbeat = 0U;
	i9100_smp_diag.cpu1_mpidr = 0U;
	i9100_smp_diag.cpu1_actlr = 0U;
	i9100_smp_diag.error = I9100_SMP_ERR_NONE;
	i9100_smp_diag.sysram_pa_used = 0U;
	i9100_smp_diag.trampoline_pa = 0U;
	i9100_smp_diag.cpu1_magic = 0U;
	i9100_smp_diag.cpu1_poll_loops = 0U;
	i9100_smp_diag.gic_dist_ctrl_before = 0U;
	i9100_smp_diag.gic_dist_ctrl_after = 0U;
	i9100_smp_diag.pmu_power_cycled = 0U;
	i9100_smp_diag.step_a_polls = 0U;
	i9100_smp_diag.step_b_polls = 0U;
	i9100_smp_diag.sysram_readback = 0U;

#if defined(I9100_SMP_HOST_TEST)
	if (!i9100_smp_mock_parse_boot_arg("i9100smp", &stage) || stage == 0U)
		return;
#else
	if (!PE_parse_boot_argn("i9100smp", &stage, sizeof(stage)) || stage == 0U)
		return;
#endif
	if (stage > 2U)
		stage = 2U;
	i9100_smp_diag.requested_stage = stage;
	/* Enable S=1 Shareable PTE attribute for arm_vm_init() when i9100smp >= 1. */
	i9100_smp_shareable = 1U;
}

void i9100_smp_stage1_init(void)
{
	uintptr_t scu_base;
	uint32_t scu_cfg, ctrl_before, ctrl_after;
	uint32_t actlr_before, actlr_after;

	if (!i9100_smp_boot_arg_parsed)
		i9100_smp_early_parse_boot_arg();

	if (i9100_smp_diag.requested_stage < 1U)
		return;

	i9100_smp_diag.mpidr_cpu0 = smp_read_mpidr();

	scu_base = smp_io_map(I9100_SCU_PA, I9100_SCU_SIZE);
	if (!scu_base) {
		i9100_smp_shareable = 0U;
		i9100_smp_enabled = 0U;
		i9100_smp_diag.error = I9100_SMP_ERR_SCU_MAP;
		smp_kprintf("i9100 SMP S1: SCU map failed; staying OFF\n");
		return;
	}

	smp_dsb();
	scu_cfg = smp_r32(scu_base, I9100_SCU_REG_CONFIG);
	ctrl_before = smp_r32(scu_base, I9100_SCU_REG_CTRL);
	i9100_smp_diag.scu_config = scu_cfg;
	i9100_smp_diag.scu_ctrl_before = ctrl_before;

	/* Exynos 4210 dual-core Cortex-A9 reports NCPU=1 (2 cores). */
	if ((scu_cfg & I9100_SCU_CONFIG_NCPU_MASK) < 1U) {
		i9100_smp_shareable = 0U;
		i9100_smp_enabled = 0U;
		i9100_smp_diag.scu_ctrl_after = ctrl_before;
		i9100_smp_diag.error = I9100_SMP_ERR_SCU_NOT_DUALCORE;
		smp_kprintf("i9100 SMP S1: SCU_CONFIG=0x%08x (<2 cores); staying OFF\n", scu_cfg);
		return;
	}

	if ((ctrl_before & I9100_SCU_CTRL_ENABLE) == 0U) {
		/* Invalidate all SCU tag RAMs before enabling snooping (D-cache OFF). */
		smp_w32(scu_base, I9100_SCU_REG_INV_ALL, I9100_SCU_INV_ALL_MASK);
		smp_dsb();
		smp_w32(scu_base, I9100_SCU_REG_CTRL, ctrl_before | I9100_SCU_CTRL_ENABLE);
		smp_dsb();
	}

	ctrl_after = smp_r32(scu_base, I9100_SCU_REG_CTRL);
	i9100_smp_diag.scu_ctrl_after = ctrl_after;
	if ((ctrl_after & I9100_SCU_CTRL_ENABLE) == 0U) {
		i9100_smp_shareable = 0U;
		i9100_smp_enabled = 0U;
		i9100_smp_diag.error = I9100_SMP_ERR_SCU_TZ_BLOCKED;
		smp_kprintf("i9100 SMP S1: SCU_CTRL write blocked by TZ (0x%08x->0x%08x)\n",
		            ctrl_before, ctrl_after);
		return;
	}

	/* Enable Cortex-A9 ACTLR.SMP (bit 6) | ACTLR.FW (bit 0) before D-cache ON. */
	actlr_before = smp_read_actlr();
	i9100_smp_diag.actlr_before = actlr_before;
	smp_write_actlr(actlr_before | I9100_ACTLR_SMP_MASK);
	smp_isb();
	smp_dsb();
	actlr_after = smp_read_actlr();
	i9100_smp_diag.actlr_after = actlr_after;

	if ((actlr_after & I9100_ACTLR_SMP_MASK) != I9100_ACTLR_SMP_MASK) {
		i9100_smp_shareable = 0U;
		i9100_smp_enabled = 0U;
		i9100_smp_diag.error = I9100_SMP_ERR_ACTLR_TZ_BLOCKED;
		smp_kprintf("i9100 SMP S1: ACTLR SMP|FW blocked by TZ (0x%08x->0x%08x)\n",
		            actlr_before, actlr_after);
		return;
	}

	i9100_smp_shareable = 1U;
	i9100_smp_enabled = 1U;
	i9100_smp_diag.active_stage = 1U;
	i9100_smp_diag.error = I9100_SMP_ERR_NONE;
	smp_kprintf("i9100 SMP S1: active (scu_cfg=0x%08x scu=0x%08x->0x%08x actlr=0x%08x->0x%08x mpidr=0x%08x)\n",
	            scu_cfg, ctrl_before, ctrl_after, actlr_before, actlr_after,
	            i9100_smp_diag.mpidr_cpu0);
}

static int smp_write_sysram_vector(uint32_t sysram_pa, uint32_t tramp_pa, uint32_t *rb_out)
{
	uintptr_t va = smp_io_map(sysram_pa, I9100_SYSRAM_SIZE);
	uint32_t rb;
	if (!va)
		return -1;
	smp_w32(va, 0U, tramp_pa);
	smp_dsb();
	rb = smp_r32(va, 0U);
	if (rb_out)
		*rb_out = rb;
	return (rb == tramp_pa) ? 1 : 0;
}

static void smp_signal_cpu1(uintptr_t gic_base)
{
	smp_dsb();
	smp_sev();
	if (gic_base) {
		smp_w32(gic_base, I9100_SMP_GIC_DIST_SOFTINT, I9100_SMP_GIC_SGI0_CPU1);
		smp_dsb();
	}
	smp_sev();
}

static int smp_poll_cpu1_mailbox(volatile struct i9100_smp_cpu1_mailbox *mbox,
                                 uint32_t mbox_pa,
                                 uintptr_t mct_base,
                                 uint32_t *polls_out)
{
	uint32_t start_tick = mct_base ? smp_r32(mct_base, I9100_SMP_MCT_G_CNT_L) : 0U;
	uint32_t iter;

	for (iter = 1U; iter <= I9100_SMP_WAKE_POLL_MAX; iter++) {
#if defined(I9100_SMP_HOST_TEST)
		i9100_smp_mock_on_poll((struct i9100_smp_cpu1_mailbox *)(uintptr_t)mbox, iter);
#endif
		/* Invalidate L2 then L1 (DCIMVAC + DSB) before reading MMU-off CPU1 DRAM writes. */
		smp_inv_range((uintptr_t)mbox, mbox_pa, sizeof(*mbox));
		smp_dsb();
		if (mbox->heartbeat != 0U) {
			if (polls_out)
				*polls_out = iter;
			return 1;
		}
		if (mct_base) {
			uint32_t now = smp_r32(mct_base, I9100_SMP_MCT_G_CNT_L);
			if ((uint32_t)(now - start_tick) >= I9100_SMP_WAKE_TIMEOUT_TICKS)
				break;
		}
	}
	if (polls_out)
		*polls_out = (iter > I9100_SMP_WAKE_POLL_MAX) ? I9100_SMP_WAKE_POLL_MAX : iter;
	return 0;
}

void i9100_smp_stage2_wake_cpu1(void)
{
	uintptr_t pmu_base, gic_base, mct_base, chipid_base;
	uint32_t tramp_pa, mbox_pa, pro_id, primary_sysram;
	uint32_t pmu_before, pmu_after, rb = 0U;
	uint32_t gic_ctrl_before = 0U, gic_ctrl_modified = 0U;
	uint32_t step_a_polls = 0U, step_b_polls = 0U;
	int sr_rc, awake = 0;
	volatile struct i9100_smp_cpu1_mailbox *mbox;
	uint32_t i;

	if (i9100_smp_diag.requested_stage < 2U)
		return;

	if (i9100_smp_diag.active_stage < 1U || !i9100_smp_enabled) {
		if (i9100_smp_diag.error == I9100_SMP_ERR_NONE)
			i9100_smp_diag.error = I9100_SMP_ERR_STAGE1_INACTIVE;
		return;
	}

	i9100_smp_diag.cpu1_wake_attempted = 1U;

	/* Prepare position-independent ARM trampoline + zeroed mailbox page. */
	for (i = 0U; i < 17U; i++)
		i9100_smp_cpu1_page[i] = i9100_smp_cpu1_trampoline[i];
	mbox = (volatile struct i9100_smp_cpu1_mailbox *)((uintptr_t)i9100_smp_cpu1_page + I9100_SMP_CPU1_MAILBOX_OFF);
	mbox->magic = 0U;
	mbox->heartbeat = 0U;
	mbox->mpidr = 0U;
	mbox->actlr = 0U;

	tramp_pa = smp_kvtophys((uintptr_t)i9100_smp_cpu1_page);
	if (tramp_pa == 0U || (tramp_pa & 0xFFFU) != 0U) {
		i9100_smp_diag.error = I9100_SMP_ERR_TRAMPOLINE_PA_FAIL;
		return;
	}
	mbox_pa = tramp_pa + I9100_SMP_CPU1_MAILBOX_OFF;
	i9100_smp_diag.trampoline_pa = tramp_pa;

	/* Clean trampoline + mailbox from L1+L2 to DRAM so MMU-off CPU1 sees it. */
	smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa, I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
	smp_dsb();

	/* Determine Exynos 4210 revision for primary SYSRAM vector (Rev 1.1: 0x02025000). */
	primary_sysram = I9100_SYSRAM_REV11_PA;
	chipid_base = smp_io_map(I9100_CHIPID_PA, I9100_CHIPID_SIZE);
	if (chipid_base) {
		pro_id = smp_r32(chipid_base, 0U);
		if ((pro_id & 0xFFU) == 0x10U)
			primary_sysram = I9100_SYSRAM_REV10_PA;
	}

	/* Write trampoline PA to primary SYSRAM; fallback to NS_SYSRAM if TZ blocks. */
	sr_rc = smp_write_sysram_vector(primary_sysram, tramp_pa, &rb);
	if (sr_rc == 1) {
		i9100_smp_diag.sysram_pa_used = primary_sysram;
		i9100_smp_diag.sysram_readback = rb;
	} else {
		int ns_rc = smp_write_sysram_vector(I9100_SYSRAM_NS_PA, tramp_pa, &rb);
		if (ns_rc == 1) {
			i9100_smp_diag.sysram_pa_used = I9100_SYSRAM_NS_PA;
			i9100_smp_diag.sysram_readback = rb;
		} else if (sr_rc < 0 && ns_rc < 0) {
			i9100_smp_diag.error = I9100_SMP_ERR_SYSRAM_MAP;
			return;
		} else {
			i9100_smp_diag.error = I9100_SMP_ERR_SYSRAM_TZ_BLOCKED;
			return;
		}
	}

	/* Verify / power on CPU1 via PMU ARM_CORE1_CONFIGURATION/STATUS. */
	pmu_base = smp_io_map(I9100_PMU_CORE1_PA, I9100_PMU_CORE1_SIZE);
	if (!pmu_base) {
		i9100_smp_diag.error = I9100_SMP_ERR_PMU_MAP;
		return;
	}

	pmu_before = smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS);
	i9100_smp_diag.pmu_core1_status_before = pmu_before;

	if ((pmu_before & I9100_PMU_CORE_LOCAL_PWR_EN) != I9100_PMU_CORE_LOCAL_PWR_EN) {
		uint32_t p;
		smp_w32(pmu_base, I9100_PMU_ARM_CORE1_CONFIG, I9100_PMU_CORE_LOCAL_PWR_EN);
		smp_dsb();
		for (p = 0U; p < I9100_SMP_PMU_POLL_MAX; p++) {
			if ((smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS) & I9100_PMU_CORE_LOCAL_PWR_EN) ==
			    I9100_PMU_CORE_LOCAL_PWR_EN)
				break;
		}
		pmu_after = smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS);
		i9100_smp_diag.pmu_core1_status_after = pmu_after;
		if ((pmu_after & I9100_PMU_CORE_LOCAL_PWR_EN) != I9100_PMU_CORE_LOCAL_PWR_EN) {
			i9100_smp_diag.error = I9100_SMP_ERR_PMU_POWERON_TIMEOUT;
			return;
		}
	} else {
		i9100_smp_diag.pmu_core1_status_after = pmu_before;
	}

	/*
	 * Enable GIC Distributor bit 0 temporarily if disabled during early boot
	 * so GIC_DIST_SOFTINT (SGI0 -> CPU1) is actually delivered; restore before exit.
	 */
	gic_base = smp_io_map(I9100_SMP_GIC_DIST_PA, I9100_SMP_GIC_DIST_SIZE);
	if (gic_base) {
		gic_ctrl_before = smp_r32(gic_base, I9100_SMP_GIC_DIST_CTRL);
		i9100_smp_diag.gic_dist_ctrl_before = gic_ctrl_before;
		if ((gic_ctrl_before & I9100_SMP_GIC_DIST_CTRL_ENABLE) == 0U) {
			smp_w32(gic_base, I9100_SMP_GIC_DIST_CTRL,
			        gic_ctrl_before | I9100_SMP_GIC_DIST_CTRL_ENABLE);
			smp_dsb();
			gic_ctrl_modified = 1U;
		}
		i9100_smp_diag.gic_dist_ctrl_after = smp_r32(gic_base, I9100_SMP_GIC_DIST_CTRL);
	}

	mct_base = smp_io_map(I9100_SMP_MCT_PA, I9100_SMP_MCT_SIZE);

	/* Step A (Warm wake): SEV + GIC SGI0 -> CPU1 + bounded poll with DCIMVAC. */
	smp_signal_cpu1(gic_base);
	awake = smp_poll_cpu1_mailbox(mbox, mbox_pa, mct_base, &step_a_polls);
	i9100_smp_diag.step_a_polls = step_a_polls;

	/*
	 * Step B (Cold PMU power-cycle wake): If Step A timed out and Core 1 was
	 * already powered on (0x00030003, e.g. stuck in SBL/iROM holding pen),
	 * power-cycle ARM_CORE1_CONFIGURATION (0 -> 3), re-write SYSRAM vector,
	 * clean trampoline/mailbox, and signal SEV + SGI0 again.
	 */
	if (!awake && (pmu_before & I9100_PMU_CORE_LOCAL_PWR_EN) == I9100_PMU_CORE_LOCAL_PWR_EN) {
		uint32_t p;
		smp_w32(pmu_base, I9100_PMU_ARM_CORE1_CONFIG, 0U);
		smp_dsb();
		for (p = 0U; p < I9100_SMP_PMU_POLL_MAX; p++) {
			if ((smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS) & I9100_PMU_CORE_LOCAL_PWR_EN) == 0U)
				break;
		}
		/* Re-write SYSRAM vector and re-clean trampoline + mailbox before power-on. */
		(void)smp_write_sysram_vector(i9100_smp_diag.sysram_pa_used, tramp_pa, &rb);
		i9100_smp_diag.sysram_readback = rb;
		smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa,
		                I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
		smp_dsb();

		smp_w32(pmu_base, I9100_PMU_ARM_CORE1_CONFIG, I9100_PMU_CORE_LOCAL_PWR_EN);
		smp_dsb();
		for (p = 0U; p < I9100_SMP_PMU_POLL_MAX; p++) {
			if ((smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS) & I9100_PMU_CORE_LOCAL_PWR_EN) ==
			    I9100_PMU_CORE_LOCAL_PWR_EN)
				break;
		}
		pmu_after = smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS);
		i9100_smp_diag.pmu_core1_status_after = pmu_after;
		i9100_smp_diag.pmu_power_cycled = 1U;
		if ((pmu_after & I9100_PMU_CORE_LOCAL_PWR_EN) != I9100_PMU_CORE_LOCAL_PWR_EN) {
			if (gic_base && gic_ctrl_modified) {
				smp_w32(gic_base, I9100_SMP_GIC_DIST_CTRL, gic_ctrl_before);
				smp_dsb();
			}
			i9100_smp_diag.cpu1_poll_loops = step_a_polls;
			i9100_smp_diag.error = I9100_SMP_ERR_PMU_POWERON_TIMEOUT;
			return;
		}
		smp_signal_cpu1(gic_base);
		awake = smp_poll_cpu1_mailbox(mbox, mbox_pa, mct_base, &step_b_polls);
		i9100_smp_diag.step_b_polls = step_b_polls;
	}

	/* Always restore GIC_DIST_CTRL if we temporarily enabled it. */
	if (gic_base && gic_ctrl_modified) {
		smp_w32(gic_base, I9100_SMP_GIC_DIST_CTRL, gic_ctrl_before);
		smp_dsb();
	}

	i9100_smp_diag.cpu1_poll_loops = step_a_polls + step_b_polls;

	if (awake) {
		uint32_t magic = mbox->magic;
		uint32_t hb = mbox->heartbeat;
		uint32_t mpidr = mbox->mpidr;
		uint32_t actlr = mbox->actlr;
		i9100_smp_diag.cpu1_magic = magic;
		i9100_smp_diag.cpu1_heartbeat = hb;
		i9100_smp_diag.cpu1_mpidr = mpidr;
		i9100_smp_diag.cpu1_actlr = actlr;
		if (magic == I9100_SMP_CPU1_MAGIC) {
			i9100_smp_diag.active_stage = 2U;
			i9100_smp_diag.error = I9100_SMP_ERR_NONE;
			smp_kprintf("i9100 SMP S2: CPU1 awake! hb=%u mpidr=0x%08x actlr=0x%08x stepA=%u stepB=%u pmu_cyc=%u\n",
			            hb, mpidr, actlr, step_a_polls, step_b_polls,
			            i9100_smp_diag.pmu_power_cycled);
		} else {
			i9100_smp_diag.error = I9100_SMP_ERR_CPU1_BAD_MAGIC;
			smp_kprintf("i9100 SMP S2: CPU1 bad magic=0x%08x hb=%u\n", magic, hb);
		}
		return;
	}

	/* Final cache-invalidated snapshot on timeout to catch partial writes. */
	smp_inv_range((uintptr_t)mbox, mbox_pa, sizeof(*mbox));
	smp_dsb();
	i9100_smp_diag.cpu1_magic = mbox->magic;
	i9100_smp_diag.cpu1_heartbeat = mbox->heartbeat;
	i9100_smp_diag.error = I9100_SMP_ERR_CPU1_WAKE_TIMEOUT;
	smp_kprintf("i9100 SMP S2: CPU1 wake timeout (sysram=0x%08x rb=0x%08x tramp=0x%08x gic=0x%x->0x%x stepA=%u stepB=%u pmu_cyc=%u)\n",
	            i9100_smp_diag.sysram_pa_used, i9100_smp_diag.sysram_readback, tramp_pa,
	            i9100_smp_diag.gic_dist_ctrl_before, i9100_smp_diag.gic_dist_ctrl_after,
	            step_a_polls, step_b_polls, i9100_smp_diag.pmu_power_cycled);
}

#endif /* BOARD_CONFIG_EXYNOS4210_I9100 */
