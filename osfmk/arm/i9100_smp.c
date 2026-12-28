/*
 * Samsung Galaxy S2 (GT-I9100 / Exynos 4210) Dual-Core Cortex-A9 SMP
 * Stage S1 (i9100smp=1): SCU + ACTLR.SMP|FW + S=1 + IS broadcast (real_ncpus=1)
 * Stage S2 (i9100smp=2): CPU1 wake heartbeat probe + safe WFI park (no scheduler)
 * Stage S3-a (i9100smp=3): CPU1 MMU+ACTLR=0x41+virt C+banked GIC+SGI1 IPI (real_ncpus=1)
 * Stage S3-b (i9100smp=4): real_ncpus=2 Mach dual-core scheduler + MCT L1 + SGI1/SGI2 IPI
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
extern uint32_t i9100_smp_mock_smc(uint32_t cmd, uint32_t arg1, uint32_t arg2, uint32_t arg3);
extern uint32_t i9100_smp_mock_read_mvbar(void);
extern int i9100_smp_mock_va_is_mapped(uintptr_t va);
extern uint32_t i9100_smp_mock_read_sctlr(void);
extern uint32_t i9100_smp_mock_read_vbar(void);
extern int i9100_smp_mock_get_kernel_l1(uint32_t **l1_virt_out, uint32_t *l1_phys_out);
extern void i9100_smp_mock_init_secondary_gic(void);
extern uint32_t i9100_smp_mock_read_cpu1_gic_ctrl(void);
extern void i9100_smp_mock_enable_irq(void);
extern void i9100_smp_mock_on_s3a_wait(uint32_t phase, uint32_t iter);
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
extern void i9100_smp_cpu1_s3a_phys_entry(void);
extern void i9100_smp_cpu1_virt_entry(void);
extern char i9100_smp_cpu1_svcstack_top[];
extern char i9100_smp_cpu1_irqstack_top[];
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern char i9100_smp_cpu2_svcstack_top[];
extern char i9100_smp_cpu2_irqstack_top[];
extern char i9100_smp_cpu3_svcstack_top[];
extern char i9100_smp_cpu3_irqstack_top[];
volatile uint32_t sc03e_smp_gic_ready[4] = { 1U, 0U, 0U, 0U };
volatile uint32_t sc03e_smp_s3b_go[4] = { 1U, 0U, 0U, 0U };
volatile uint32_t sc03e_smp_s3b_active[4] = { 1U, 0U, 0U, 0U };
volatile uint32_t sc03e_smp_mach_online[4] = { 1U, 0U, 0U, 0U };
volatile uint32_t sc03e_smp_timer_irqs[4] = { 0U, 0U, 0U, 0U };
#endif
extern char ExceptionVectorsBase[];
extern void I9100_interrupt_init_secondary(void);
extern volatile uint32_t i9100_cpu1_gic_ctrl_readback;
extern void init_vfp(void);
extern void slave_main(void *machine_param);
extern int cpu_signal_handler(void *regs);
#define smp_kprintf kprintf
#endif

/* Default OFF (0) for 100% zero-regression on single-core baseline. */
volatile uint32_t i9100_smp_enabled = 0U;
volatile uint32_t i9100_smp_shareable = 0U;
volatile uint32_t i9100_smp_s3b_active = 0U;
volatile uint32_t i9100_smp_s3b_go = 0U;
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
	0U, 0U,
	0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U,
	0U, 0U, 0U, 0U,
	0U,
	0U, 0U, 0U, 0U,
	0U, 0U
};

static uint32_t i9100_smp_boot_arg_parsed = 0U;
static uintptr_t i9100_smp_gic_dist_va = 0U;

/* 32 KiB backing buffer so we always obtain a 16 KiB-aligned Stage S3-a L1 TTB
 * even when Mach-O __DATA is only 4 KiB-aligned (e.g. vmaddr=0x804e2000). */
static uint32_t i9100_smp_cpu1_ttb_raw[8192] __attribute__((aligned(4096)));

static inline uint32_t *smp_cpu1_ttb_ptr(void)
{
	return (uint32_t *)(((uintptr_t)i9100_smp_cpu1_ttb_raw + 0x3FFFU) & ~(uintptr_t)0x3FFFU);
}

#if defined(I9100_SMP_HOST_TEST)
uint32_t *i9100_smp_test_get_boot_ttb(void) { return smp_cpu1_ttb_ptr(); }
#endif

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

/*
 * Stage S3-a position-independent ARMv7 trampoline: writes MPIDR/ACTLR/magic/heartbeat
 * like Stage S2, then jumps to mailbox->s3a_phys_entry (+0x2C) with r0 = mbox_pa
 * to enable MMU + ACTLR=0x41 + enter virtual kernel C.
 */
static const uint32_t i9100_smp_cpu1_s3a_trampoline[18] = {
	0xF10C01C0U, /* 0x00: cpsid aif */
	0xE28F00F4U, /* 0x04: add   r0, pc, #0xF4  ; r0 = page_pa + 0x100 (mailbox) */
	0xEE101FB0U, /* 0x08: mrc   p15, 0, r1, c0, c0, 5 ; MPIDR */
	0xEE112F30U, /* 0x0C: mrc   p15, 0, r2, c1, c0, 1 ; ACTLR */
	0xE5801008U, /* 0x10: str   r1, [r0, #8]   ; mailbox->mpidr */
	0xE580200CU, /* 0x14: str   r2, [r0, #12]  ; mailbox->actlr */
	0xE59F3024U, /* 0x18: ldr   r3, [pc, #36]  ; literal @ 0x44 ("SMP2") */
	0xE5803000U, /* 0x1C: str   r3, [r0, #0]   ; mailbox->magic */
	0xF57FF04FU, /* 0x20: dsb   sy */
	0xE5903004U, /* 0x24: ldr   r3, [r0, #4]   ; mailbox->heartbeat */
	0xE2833001U, /* 0x28: add   r3, r3, #1 */
	0xE5803004U, /* 0x2C: str   r3, [r0, #4]   ; publish heartbeat */
	0xF57FF04FU, /* 0x30: dsb   sy */
	0xE320F004U, /* 0x34: sev */
	0xE590F02CU, /* 0x38: ldr   pc, [r0, #0x2C] ; jump to s3a_phys_entry (r0=mbox_pa) */
	0xE320F003U, /* 0x3C: wfi (unreachable fallback) */
	0xEAFFFFFDU, /* 0x40: b     0x3C */
	I9100_SMP_CPU1_MAGIC /* 0x44: .word 0x32504D53 ("SMP2") */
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

static inline uint32_t smp_read_mvbar(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_mvbar();
#elif defined(__arm__)
	uint32_t val;
	__asm__ __volatile__("mrc p15, 0, %0, c12, c0, 1" : "=r"(val));
	return val;
#else
	return 0U;
#endif
}

static inline uint32_t smp_read_sctlr(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_sctlr();
#elif defined(__arm__)
	uint32_t val;
	__asm__ __volatile__("mrc p15, 0, %0, c1, c0, 0" : "=r"(val));
	return val;
#else
	return 0U;
#endif
}

static inline uint32_t smp_read_vbar(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_vbar();
#elif defined(__arm__)
	uint32_t val;
	__asm__ __volatile__("mrc p15, 0, %0, c12, c0, 0" : "=r"(val));
	return val;
#else
	return 0U;
#endif
}

static inline void smp_init_secondary_gic(void)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_init_secondary_gic();
#else
	I9100_interrupt_init_secondary();
#endif
}

static inline uint32_t smp_read_cpu1_gic_ctrl_readback(void)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_read_cpu1_gic_ctrl();
#else
	return i9100_cpu1_gic_ctrl_readback;
#endif
}

static inline void smp_enable_irq(void)
{
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_enable_irq();
#elif defined(__arm__)
	__asm__ __volatile__("cpsie i\n\tisb sy" ::: "memory");
#endif
}

static int smp_get_kernel_l1(uint32_t **l1_virt_out, uint32_t *l1_phys_out)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_get_kernel_l1(l1_virt_out, l1_phys_out);
#else
	if (!kernel_pmap || !kernel_pmap->pm_l1_virt || !kernel_pmap->pm_l1_phys)
		return 0;
	*l1_virt_out = (uint32_t *)(uintptr_t)kernel_pmap->pm_l1_virt;
	*l1_phys_out = (uint32_t)kernel_pmap->pm_l1_phys;
	return 1;
#endif
}

static int smp_va_is_mapped(uintptr_t va)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_va_is_mapped(va);
#elif defined(__arm__)
	uint32_t cpsr, par;
	if (va < (uintptr_t)I9100_SMP_VA_MIN_KERNEL)
		return 0;
	__asm__ __volatile__(
		"mrs %0, cpsr\n\t"
		"cpsid if\n\t"
		"mcr p15, 0, %2, c7, c8, 0\n\t"
		"isb sy\n\t"
		"mrc p15, 0, %1, c7, c4, 0\n\t"
		"msr cpsr_c, %0"
		: "=&r"(cpsr), "=&r"(par)
		: "r"((uint32_t)va)
		: "memory");
	return ((par & 1U) == 0U) ? 1 : 0;
#else
	return (va != 0U) ? 1 : 0;
#endif
}

static inline void smp_clean_range(uintptr_t va, uint32_t pa, uint32_t len)
{
	if (len == 0U || !smp_va_is_mapped(va))
		return;
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_clean_range(va, pa, len);
#else
	arm_dcache_wbinv_range((vm_offset_t)va, (vm_size_t)len);
	i9100_pl310_clean_inv_range(pa, len);
#endif
}

static inline void smp_inv_range(uintptr_t va, uint32_t pa, uint32_t len)
{
	if (len == 0U || !smp_va_is_mapped(va))
		return;
#if defined(I9100_SMP_HOST_TEST)
	i9100_smp_mock_inv_range(va, pa, len);
#else
	/* L2 invalidate BEFORE L1 invalidate per ARMv7 outer-cache rule. */
	i9100_pl310_inv_range(pa, len);
	arm_dcache_inv_range((vm_offset_t)va, (vm_size_t)len);
#endif
}

static uint32_t smp_exynos_smc(uint32_t cmd, uint32_t arg1, uint32_t arg2, uint32_t arg3)
{
#if defined(I9100_SMP_HOST_TEST)
	return i9100_smp_mock_smc(cmd, arg1, arg2, arg3);
#elif defined(__arm__)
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
#else
	(void)cmd;
	(void)arg1;
	(void)arg2;
	(void)arg3;
	return 0U;
#endif
}


void i9100_smp_early_parse_boot_arg(void)
{
	uint32_t stage = 0U;

	i9100_smp_enabled = 0U;
	i9100_smp_shareable = 0U;
	i9100_smp_s3b_active = 0U;
	i9100_smp_s3b_go = 0U;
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
	i9100_smp_diag.ns_sysram_readback = 0U;
	i9100_smp_diag.smc_attempted = 0U;
	i9100_smp_diag.smc_ret = 0U;
	i9100_smp_diag.step_c_polls = 0U;
	i9100_smp_diag.cpu1_sctlr = 0U;
	i9100_smp_diag.cpu1_vbar = 0U;
	i9100_smp_diag.cpu1_virt_entered = 0U;
	i9100_smp_diag.cpu1_gic_ready = 0U;
	i9100_smp_diag.ipi_tx_count = 0U;
	i9100_smp_diag.ipi_rx_count = 0U;
	i9100_smp_diag.s3a_error = I9100_SMP_ERR_NONE;
	i9100_smp_diag.inform5_fast_polls = 0U;
	i9100_smp_diag.cpu1_gic_ctrl_readback = 0U;
	i9100_smp_diag.s3b_cpu1_mach_online = 0U;
	i9100_smp_diag.s3b_cpu1_timer_irqs = 0U;
	i9100_smp_diag.s3b_cpu1_cswitch_count = 0U;
	i9100_smp_diag.s3b_sgi1_ast_count = 0U;
	i9100_smp_diag.s3b_sgi2_idle_count = 0U;
	i9100_smp_diag.s3b_error = I9100_SMP_ERR_NONE;

#if defined(I9100_SMP_HOST_TEST)
	if (!i9100_smp_mock_parse_boot_arg("i9100smp", &stage) || stage == 0U)
		return;
#else
	if (!PE_parse_boot_argn("i9100smp", &stage, sizeof(stage)) || stage == 0U)
		return;
#endif
	if (stage > I9100_SMP_MAX_STAGE)
		stage = I9100_SMP_MAX_STAGE;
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
	uint32_t off = 0U;
	uint32_t rb;
	if (!va)
		return -1;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	/* Exynos 4412 Samsung TrustZone uses Non-Secure SYSRAM 0x0204F000 + 0x1C + 4*cpu
	 * (CPU1 = 0x0204F020); 0x02020000 is Secure-only and triggers Synchronous External Abort. */
	if (sysram_pa == I9100_SYSRAM_NS_PA)
		off = I9100_SYSRAM_NS_BOOT_OFF;
#endif
	smp_w32(va, off, tramp_pa);
	smp_dsb();
	rb = smp_r32(va, off);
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

void i9100_smp_send_sgi(uint32_t target_cpu, uint32_t sgi_id)
{
	uint32_t val;
	uintptr_t dist;
	if (!i9100_smp_gic_dist_va)
		i9100_smp_gic_dist_va = smp_io_map(I9100_SMP_GIC_DIST_PA, I9100_SMP_GIC_DIST_SIZE);
	if (!i9100_smp_gic_dist_va)
		return;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	dist = i9100_smp_gic_dist_va + ((uintptr_t)(smp_read_mpidr() & 3U) * 0x4000U);
#else
	dist = i9100_smp_gic_dist_va;
#endif
	val = (1U << (16U + (target_cpu & 7U))) | (sgi_id & 0xFU);
	smp_dsb();
	smp_w32(dist, I9100_SMP_GIC_DIST_SOFTINT, val);
	smp_dsb();
}

void i9100_smp_handle_sgi(uint32_t sgi_id)
{
	if (sgi_id == I9100_SMP_SGI_AST) {
		i9100_smp_diag.ipi_rx_count = i9100_smp_diag.ipi_rx_count + 1U;
		if (i9100_smp_s3b_active != 0U) {
			i9100_smp_diag.s3b_sgi1_ast_count = i9100_smp_diag.s3b_sgi1_ast_count + 1U;
			smp_dsb();
#if !defined(I9100_SMP_HOST_TEST)
			(void)cpu_signal_handler((void *)0);
#endif
			return;
		}
		smp_dsb();
		return;
	}
	if (sgi_id == I9100_SMP_SGI_IDLE && i9100_smp_s3b_active != 0U) {
		i9100_smp_diag.s3b_sgi2_idle_count = i9100_smp_diag.s3b_sgi2_idle_count + 1U;
		smp_dsb();
		return;
	}
}

void i9100_smp_note_cpu1_timer_irq(void)
{
	i9100_smp_diag.s3b_cpu1_timer_irqs = i9100_smp_diag.s3b_cpu1_timer_irqs + 1U;
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
void i9100_smp_note_cpu_timer_irq(uint32_t cpu)
{
	if (cpu < 4U)
		sc03e_smp_timer_irqs[cpu] = sc03e_smp_timer_irqs[cpu] + 1U;
	if (cpu == 1U)
		i9100_smp_diag.s3b_cpu1_timer_irqs = i9100_smp_diag.s3b_cpu1_timer_irqs + 1U;
}
#endif

void i9100_smp_cpu1_s3a_main(void)
{
	uint32_t cpu = smp_read_mpidr() & 3U;
	if (cpu == 1U) {
		i9100_smp_diag.cpu1_sctlr = smp_read_sctlr();
		i9100_smp_diag.cpu1_vbar = smp_read_vbar();
		i9100_smp_diag.cpu1_mpidr = smp_read_mpidr();
		i9100_smp_diag.cpu1_actlr = smp_read_actlr();
		smp_dsb();
		i9100_smp_diag.cpu1_virt_entered = 1U;
		smp_dsb();
		smp_sev();
	}

	smp_init_secondary_gic();
	if (cpu == 1U)
		i9100_smp_diag.cpu1_gic_ctrl_readback = smp_read_cpu1_gic_ctrl_readback();
	smp_enable_irq();
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	if (cpu < 4U)
		sc03e_smp_gic_ready[cpu] = 1U;
#endif
	if (cpu == 1U)
		i9100_smp_diag.cpu1_gic_ready = 1U;
	smp_dsb();
	smp_sev();

#if !defined(I9100_SMP_HOST_TEST) && defined(__arm__)
	for (;;) {
		uint32_t go = (cpu == 1U) ? i9100_smp_s3b_go : 0U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
		if (cpu < 4U && sc03e_smp_s3b_go[cpu] != 0U)
			go = 1U;
#endif
		if (go != 0U) {
			__asm__ __volatile__("cpsid if" ::: "memory");
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
			if (cpu < 4U)
				sc03e_smp_s3b_active[cpu] = 1U;
#endif
			i9100_smp_s3b_active = 1U;
			smp_dsb();
			init_vfp();
			smp_isb();
			slave_main((void *)0);
		}
		__asm__ __volatile__("wfi" ::: "memory");
	}
#endif
}

void i9100_smp_kick_cpu1_s3b(void)
{
	i9100_smp_s3b_go = 1U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	sc03e_smp_s3b_go[1] = 1U;
#endif
	smp_dsb();
	i9100_smp_send_sgi(1U, I9100_SMP_SGI_WAKE);
	smp_sev();
}

int i9100_smp_wait_cpu1_online(void)
{
	uint32_t iter;
	for (iter = 1U; iter <= I9100_SMP_S3B_ONLINE_POLL_MAX; iter++) {
#if defined(I9100_SMP_HOST_TEST)
		i9100_smp_mock_on_s3a_wait(3U, iter);
#endif
		smp_dsb();
		if (i9100_smp_diag.s3b_cpu1_mach_online != 0U)
			return 1;
	}
	return 0;
}

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
void i9100_smp_kick_cpu_s3b(uint32_t cpu)
{
	if (cpu == 0U || cpu >= 4U)
		return;
	if (cpu == 1U)
		i9100_smp_s3b_go = 1U;
	sc03e_smp_s3b_go[cpu] = 1U;
	smp_dsb();
	i9100_smp_send_sgi(cpu, I9100_SMP_SGI_WAKE);
	smp_sev();
}

int i9100_smp_wait_cpu_online(uint32_t cpu)
{
	uint32_t iter;
	if (cpu == 0U || cpu >= 4U)
		return 0;
	for (iter = 1U; iter <= I9100_SMP_S3B_ONLINE_POLL_MAX; iter++) {
		smp_dsb();
		if (sc03e_smp_mach_online[cpu] != 0U)
			return 1;
	}
	return 0;
}
#endif

static int smp_poll_cpu1_mailbox_limit(volatile struct i9100_smp_cpu1_mailbox *mbox,
                                       uint32_t mbox_pa,
                                       uintptr_t mct_base,
                                       uint32_t max_polls,
                                       uint32_t *polls_out)
{
	uint32_t start_tick = mct_base ? smp_r32(mct_base, I9100_SMP_MCT_G_CNT_L) : 0U;
	uint32_t iter;

	for (iter = 1U; iter <= max_polls; iter++) {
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
		*polls_out = (iter > max_polls) ? max_polls : iter;
	return 0;
}

static int smp_poll_cpu1_mailbox(volatile struct i9100_smp_cpu1_mailbox *mbox,
                                 uint32_t mbox_pa,
                                 uintptr_t mct_base,
                                 uint32_t *polls_out)
{
	return smp_poll_cpu1_mailbox_limit(mbox, mbox_pa, mct_base,
	                                   I9100_SMP_WAKE_POLL_MAX, polls_out);
}

static void smp_write_trace_stage(uintptr_t inform_base, uint32_t stage, uint32_t reason)
{
	if (!inform_base)
		return;
	smp_w32(inform_base, I9100_SMP_PMU_INFORM6_OFF, I9100_SMP_TRACE_PREFIX | stage);
	smp_w32(inform_base, I9100_SMP_PMU_INFORM7_OFF, reason);
	smp_dsb();
}

static int smp_wait_flag_u32(volatile uint32_t *flag_ptr,
                             uint32_t target_val,
                             uintptr_t mct_base,
                             uint32_t phase)
{
	uint32_t start_tick = mct_base ? smp_r32(mct_base, I9100_SMP_MCT_G_CNT_L) : 0U;
	uint32_t iter;

	for (iter = 1U; iter <= I9100_SMP_S3A_POLL_MAX; iter++) {
#if defined(I9100_SMP_HOST_TEST)
		i9100_smp_mock_on_s3a_wait(phase, iter);
#else
		(void)phase;
#endif
		smp_dsb();
		if (*flag_ptr >= target_val)
			return 1;
		if (mct_base) {
			uint32_t now = smp_r32(mct_base, I9100_SMP_MCT_G_CNT_L);
			if ((uint32_t)(now - start_tick) >= I9100_SMP_WAKE_TIMEOUT_TICKS)
				break;
		}
	}
	return 0;
}

static int smp_prepare_s3a_boot_ttb(uint32_t tramp_pa,
                                    uint32_t s3a_phys_entry,
                                    uint32_t *boot_ttb_pa_out,
                                    uint32_t *kernel_ttb_pa_out)
{
	uint32_t *kernel_l1 = 0;
	uint32_t kernel_l1_phys = 0U;
	uint32_t boot_ttb_pa;
	uint32_t i, sec_idx;

	if (!smp_get_kernel_l1(&kernel_l1, &kernel_l1_phys) || !kernel_l1 || kernel_l1_phys == 0U)
		return I9100_SMP_ERR_S3A_KERNEL_PMAP_NULL;

	uint32_t *boot_ttb = smp_cpu1_ttb_ptr();
	boot_ttb_pa = smp_kvtophys((uintptr_t)boot_ttb);
	if (boot_ttb_pa == 0U || (boot_ttb_pa & 0x3FFFU) != 0U)
		return I9100_SMP_ERR_S3A_TTB_PA_FAIL;

	for (i = 0U; i < 4096U; i++)
		boot_ttb[i] = kernel_l1[i];

	/* Install temporary 1 MiB identity sections covering trampoline_pa and s3a_phys_entry. */
	sec_idx = tramp_pa >> 20;
	boot_ttb[sec_idx] = (tramp_pa & 0xFFF00000U) | I9100_SMP_S3A_L1_SECTION_ATTR;
	if (s3a_phys_entry != 0U) {
		uint32_t phys_idx = s3a_phys_entry >> 20;
		boot_ttb[phys_idx] = (s3a_phys_entry & 0xFFF00000U) | I9100_SMP_S3A_L1_SECTION_ATTR;
	}

	smp_clean_range((uintptr_t)boot_ttb, boot_ttb_pa, 4096U * sizeof(uint32_t));
	smp_dsb();

	*boot_ttb_pa_out = boot_ttb_pa;
	*kernel_ttb_pa_out = kernel_l1_phys;
	return I9100_SMP_ERR_NONE;
}

void i9100_smp_stage2_wake_cpu1(void)
{
	uintptr_t pmu_base, gic_base, mct_base, chipid_base, inform_base = 0U;
	uint32_t tramp_pa, mbox_pa, pro_id, primary_sysram;
	uint32_t pmu_before, pmu_after, rb = 0U;
	uint32_t gic_ctrl_before = 0U, gic_ctrl_modified = 0U;
	uint32_t step_a_polls = 0U, step_b_polls = 0U, step_c_polls = 0U;
	int sr_rc, awake = 0;
	volatile struct i9100_smp_cpu1_mailbox *mbox;
	uint32_t s3a_req = (i9100_smp_diag.requested_stage >= 3U) ? 1U : 0U;
	uint32_t i;

	if (i9100_smp_diag.requested_stage < 2U)
		return;

	if (i9100_smp_diag.active_stage < 1U || !i9100_smp_enabled) {
		if (i9100_smp_diag.error == I9100_SMP_ERR_NONE)
			i9100_smp_diag.error = I9100_SMP_ERR_STAGE1_INACTIVE;
		return;
	}

	i9100_smp_diag.cpu1_wake_attempted = 1U;

	mbox = (volatile struct i9100_smp_cpu1_mailbox *)((uintptr_t)i9100_smp_cpu1_page + I9100_SMP_CPU1_MAILBOX_OFF);
	mbox->magic = 0U;
	mbox->heartbeat = 0U;
	mbox->mpidr = 0U;
	mbox->actlr = 0U;
	mbox->s3a_enable = 0U;
	mbox->boot_ttb_pa = 0U;
	mbox->kernel_ttb_pa = 0U;
	mbox->virt_entry = 0U;
	mbox->svc_stack_top = 0U;
	mbox->irq_stack_top = 0U;
	mbox->vbar = 0U;
	mbox->s3a_phys_entry = 0U;

	/* Prepare position-independent ARM trampoline (Stage S2 or Stage S3-a). */
	if (s3a_req) {
		for (i = 0U; i < 18U; i++)
			i9100_smp_cpu1_page[i] = i9100_smp_cpu1_s3a_trampoline[i];
	} else {
		for (i = 0U; i < 17U; i++)
			i9100_smp_cpu1_page[i] = i9100_smp_cpu1_trampoline[i];
	}

	tramp_pa = smp_kvtophys((uintptr_t)i9100_smp_cpu1_page);
	if (tramp_pa == 0U || (tramp_pa & 0xFFFU) != 0U) {
		i9100_smp_diag.error = I9100_SMP_ERR_TRAMPOLINE_PA_FAIL;
		return;
	}
	mbox_pa = tramp_pa + I9100_SMP_CPU1_MAILBOX_OFF;
	i9100_smp_diag.trampoline_pa = tramp_pa;

	if (s3a_req) {
		uint32_t boot_ttb_pa = 0U, kernel_ttb_pa = 0U;
		uint32_t s3a_phys_entry = 0U;
		int prep_err;
#if defined(I9100_SMP_HOST_TEST)
		s3a_phys_entry = 0x40100000U;
#else
		s3a_phys_entry = smp_kvtophys((uintptr_t)&i9100_smp_cpu1_s3a_phys_entry);
#endif
		prep_err = smp_prepare_s3a_boot_ttb(tramp_pa, s3a_phys_entry,
		                                    &boot_ttb_pa, &kernel_ttb_pa);
		if (prep_err != I9100_SMP_ERR_NONE) {
			i9100_smp_diag.s3a_error = (uint32_t)prep_err;
			i9100_smp_diag.error = (uint32_t)prep_err;
			return;
		}
		mbox->s3a_enable = 1U;
		mbox->boot_ttb_pa = boot_ttb_pa;
		mbox->kernel_ttb_pa = kernel_ttb_pa;
		mbox->s3a_phys_entry = s3a_phys_entry;
#if defined(I9100_SMP_HOST_TEST)
		mbox->virt_entry = 0x80100000U;
		mbox->svc_stack_top = 0x80202000U;
		mbox->irq_stack_top = 0x80204000U;
		mbox->vbar = 0x80001000U;
#else
		mbox->virt_entry = (uint32_t)(uintptr_t)&i9100_smp_cpu1_virt_entry;
		mbox->svc_stack_top = (uint32_t)(uintptr_t)i9100_smp_cpu1_svcstack_top;
		mbox->irq_stack_top = (uint32_t)(uintptr_t)i9100_smp_cpu1_irqstack_top;
		mbox->vbar = (uint32_t)(uintptr_t)ExceptionVectorsBase;
#endif
	}

	/* Clean trampoline + mailbox from L1+L2 to DRAM so MMU-off CPU1 sees it. */
	smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa, I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
	smp_dsb();

	/* Determine primary SYSRAM vector:
	 * Exynos 4412 TZ (SC-03E): NS SYSRAM 0x0204F000 + 0x20 (NEVER touch Secure 0x02020000).
	 * Exynos 4210 Rev 1.1: 0x02025000 (Rev 1.0: 0x02020000). */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
	primary_sysram = I9100_SYSRAM_NS_PA;
	(void)chipid_base; (void)pro_id;
#else
	primary_sysram = I9100_SYSRAM_REV11_PA;
	chipid_base = smp_io_map(I9100_CHIPID_PA, I9100_CHIPID_SIZE);
	if (chipid_base) {
		pro_id = smp_r32(chipid_base, 0U);
		if ((pro_id & 0xFFU) == 0x10U)
			primary_sysram = I9100_SYSRAM_REV10_PA;
	}
#endif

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
		i9100_smp_gic_dist_va = gic_base;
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

	/*
	 * Fast-path promotion (Wave 46B): prime PMU INFORM5 (0x10020814) before Step A
	 * so Exynos 4210 SBL/iROM holding pen wakes CPU1 in ~3 polls instead of
	 * exhausting Step A/B 4M polls; Step A/B/C fallbacks remain intact.
	 */
	inform_base = smp_io_map(I9100_SMP_PMU_INFORM_PA, I9100_SMP_PMU_INFORM_SIZE);
	if (inform_base) {
		smp_w32(inform_base, I9100_SMP_PMU_INFORM5_OFF, tramp_pa);
		smp_dsb();
	}

	/* Step A (Warm wake / TZ SMC_CMD_CPU1BOOT fast path on Exynos 4412): */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && !defined(I9100_SMP_HOST_TEST)
	/* Samsung Exynos 4412 platsmp.c: write 0x0204F020, call SMC_CMD_CPU1BOOT(1), raise SGI0. */
	i9100_smp_diag.ns_sysram_readback = i9100_smp_diag.sysram_readback;
	smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_ENTER, I9100_SMC_CMD_CPU1BOOT);
	i9100_smp_diag.smc_attempted = 1U;
	i9100_smp_diag.smc_ret = smp_exynos_smc(I9100_SMC_CMD_CPU1BOOT, 1U, 0U, 0U);
	smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_EXIT, i9100_smp_diag.smc_ret);
#endif
	smp_signal_cpu1(gic_base);
	awake = smp_poll_cpu1_mailbox(mbox, mbox_pa, mct_base, &step_a_polls);
	i9100_smp_diag.step_a_polls = step_a_polls;
	if (awake)
		i9100_smp_diag.inform5_fast_polls = step_a_polls;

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
		if (inform_base) {
			smp_w32(inform_base, I9100_SMP_PMU_INFORM5_OFF, tramp_pa);
			smp_dsb();
		}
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

	/*
	 * Step C (Wave 43A: NS SYSRAM 0x0203F01C + Samsung TZ SMC_CMD_CPU1BOOT -4):
	 * Triggered ONLY when Step A & Step B timed out and i9100smp >= 2.
	 * Records persistent PMU INFORM6/7 stage markers so any TZ abort/reset is
	 * directly pinpointed in _i9100_previous_boot on the next boot.
	 */
	if (!awake) {
		uintptr_t ns_va;
		uint32_t ns_before = 0U, ns_rb = 0U;
		uint32_t c_short_polls = 0U, c_smc_polls = 0U;

		if (!inform_base)
			inform_base = smp_io_map(I9100_SMP_PMU_INFORM_PA, I9100_SMP_PMU_INFORM_SIZE);
		smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_NS_SYSRAM, 0U);

		ns_va = smp_io_map(I9100_SYSRAM_NS_PA, I9100_SYSRAM_SIZE);
		if (ns_va) {
			ns_before = smp_r32(ns_va, I9100_SYSRAM_NS_BOOT_OFF);
#if !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
			smp_w32(ns_va, 0U, tramp_pa);
#endif
			smp_w32(ns_va, I9100_SYSRAM_NS_BOOT_OFF, tramp_pa);
			smp_dsb();
			ns_rb = smp_r32(ns_va, I9100_SYSRAM_NS_BOOT_OFF);
			i9100_smp_diag.ns_sysram_readback = ns_rb;
			(void)ns_before;
		}

		smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa,
		                I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
		smp_dsb();

		/* Sub-step C1: Try SEV + SGI0 short poll after writing 0x0203F01C (no SMC yet). */
		smp_signal_cpu1(gic_base);
		awake = smp_poll_cpu1_mailbox_limit(mbox, mbox_pa, mct_base,
		                                    I9100_SMP_STEP_C_SHORT_POLL_MAX,
		                                    &c_short_polls);
		step_c_polls += c_short_polls;

		/* Sub-step C2: If still asleep, ensure Core 1 is powered on and invoke SMC_CMD_CPU1BOOT (-4). */
		if (!awake) {
			uint32_t cur_pmu = smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS);
			uint32_t mvbar;
			uint32_t smc_ret;
			if ((cur_pmu & I9100_PMU_CORE_LOCAL_PWR_EN) != I9100_PMU_CORE_LOCAL_PWR_EN) {
				uint32_t p;
				smp_w32(pmu_base, I9100_PMU_ARM_CORE1_CONFIG, I9100_PMU_CORE_LOCAL_PWR_EN);
				smp_dsb();
				for (p = 0U; p < I9100_SMP_PMU_POLL_MAX; p++) {
					if ((smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS) &
					     I9100_PMU_CORE_LOCAL_PWR_EN) == I9100_PMU_CORE_LOCAL_PWR_EN)
						break;
				}
				i9100_smp_diag.pmu_core1_status_after = smp_r32(pmu_base, I9100_PMU_ARM_CORE1_STATUS);
			}
			if (ns_va) {
#if !defined(BOARD_CONFIG_EXYNOS4412_SC03E)
				smp_w32(ns_va, 0U, tramp_pa);
#endif
				smp_w32(ns_va, I9100_SYSRAM_NS_BOOT_OFF, tramp_pa);
				smp_dsb();
				i9100_smp_diag.ns_sysram_readback = smp_r32(ns_va, I9100_SYSRAM_NS_BOOT_OFF);
			}
			if (inform_base) {
				smp_w32(inform_base, I9100_SMP_PMU_INFORM5_OFF, tramp_pa);
				smp_dsb();
			}
			smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa,
			                I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
			smp_dsb();

#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && !defined(I9100_SMP_HOST_TEST)
			/* Exynos 4412 runs in Non-Secure SVC under Samsung TrustZone:
			 * reading MVBAR traps as UNDEF in NS mode. Invoke SMC_CMD_CPU1BOOT directly. */
			(void)mvbar;
			smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_ENTER, I9100_SMC_CMD_CPU1BOOT);
			i9100_smp_diag.smc_attempted = 1U;
			smc_ret = smp_exynos_smc(I9100_SMC_CMD_CPU1BOOT, 1U, 0U, 0U);
			i9100_smp_diag.smc_ret = smc_ret;
			smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_EXIT, smc_ret);
#else
			mvbar = smp_read_mvbar();
			if (smp_va_is_mapped((uintptr_t)(mvbar + 0x08U))) {
				smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_ENTER, I9100_SMC_CMD_CPU1BOOT);
				i9100_smp_diag.smc_attempted = 1U;
				smc_ret = smp_exynos_smc(I9100_SMC_CMD_CPU1BOOT, 1U, 0U, 0U);
				i9100_smp_diag.smc_ret = smc_ret;
				smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_EXIT, smc_ret);
			} else {
				i9100_smp_diag.smc_attempted = 0U;
				i9100_smp_diag.smc_ret = I9100_SMC_RET_UNMAPPED_MVBAR;
				smp_write_trace_stage(inform_base, I9100_SMP_TRACE_STAGE_SMC_SKIP, mvbar);
			}
#endif

			smp_signal_cpu1(gic_base);
			awake = smp_poll_cpu1_mailbox(mbox, mbox_pa, mct_base, &c_smc_polls);
			step_c_polls += c_smc_polls;
		}
		i9100_smp_diag.step_c_polls = step_c_polls;
	}

	i9100_smp_diag.cpu1_poll_loops = step_a_polls + step_b_polls + step_c_polls;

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
			if (s3a_req) {
				if (!smp_wait_flag_u32(&i9100_smp_diag.cpu1_gic_ready, 1U, mct_base, 1U)) {
					uint32_t err = (i9100_smp_diag.cpu1_virt_entered == 0U)
					                   ? I9100_SMP_ERR_S3A_VIRT_TIMEOUT
					                   : I9100_SMP_ERR_S3A_GIC_TIMEOUT;
					i9100_smp_diag.s3a_error = err;
					i9100_smp_diag.error = err;
					smp_kprintf("i9100 SMP S3-a: CPU1 virt/GIC timeout (virt=%u gic=%u err=%u); staying S2\n",
					            i9100_smp_diag.cpu1_virt_entered,
					            i9100_smp_diag.cpu1_gic_ready, err);
				} else {
					uint32_t n;
					int ipi_ok = 1;
					for (n = 1U; n <= I9100_SMP_S3A_IPI_TARGET; n++) {
						i9100_smp_diag.ipi_tx_count = n;
						smp_dsb();
						i9100_smp_send_sgi(1U, I9100_SMP_SGI_TEST_IPI);
						if (!smp_wait_flag_u32(&i9100_smp_diag.ipi_rx_count, n, mct_base, 2U)) {
							ipi_ok = 0;
							break;
						}
					}
					if (ipi_ok && i9100_smp_diag.ipi_rx_count >= I9100_SMP_S3A_IPI_TARGET) {
						i9100_smp_diag.active_stage = 3U;
						i9100_smp_diag.s3a_error = I9100_SMP_ERR_NONE;
						i9100_smp_diag.error = I9100_SMP_ERR_NONE;
						smp_kprintf("i9100 SMP S3-a: CPU1 virt+GIC+SGI1 OK! sctlr=0x%08x vbar=0x%08x actlr=0x%08x gic_ctrl=0x%x ipi=%u/%u fast=%u\n",
						            i9100_smp_diag.cpu1_sctlr,
						            i9100_smp_diag.cpu1_vbar,
						            i9100_smp_diag.cpu1_actlr,
						            i9100_smp_diag.cpu1_gic_ctrl_readback,
						            i9100_smp_diag.ipi_rx_count,
						            i9100_smp_diag.ipi_tx_count,
						            i9100_smp_diag.inform5_fast_polls);
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E) && !defined(I9100_SMP_HOST_TEST)
						/* Exynos 4412 Quad: sequentially wake CPU2 and CPU3 into the
						 * same Stage S3-a virtual+GIC pen (per-CPU NS SYSRAM +0x1C+4*cpu,
						 * PMU +0x80*cpu, SMC_CMD_CPU1BOOT(cpu), SGI0). */
						if (i9100_smp_diag.requested_stage >= 4U) {
							uintptr_t ns_va_q = smp_io_map(I9100_SYSRAM_NS_PA, I9100_SYSRAM_SIZE);
							for (uint32_t qcpu = 2U; qcpu <= 3U; qcpu++) {
								uint32_t pmu_cfg_off = qcpu * 0x80U;
								uint32_t pmu_st_off = pmu_cfg_off + 4U;
								uint32_t p;
								mbox->magic = 0U;
								mbox->heartbeat = 0U;
								mbox->mpidr = 0U;
								mbox->actlr = 0U;
								mbox->svc_stack_top = (qcpu == 2U)
								    ? (uint32_t)(uintptr_t)i9100_smp_cpu2_svcstack_top
								    : (uint32_t)(uintptr_t)i9100_smp_cpu3_svcstack_top;
								mbox->irq_stack_top = (qcpu == 2U)
								    ? (uint32_t)(uintptr_t)i9100_smp_cpu2_irqstack_top
								    : (uint32_t)(uintptr_t)i9100_smp_cpu3_irqstack_top;
								smp_clean_range((uintptr_t)i9100_smp_cpu1_page, tramp_pa,
								                I9100_SMP_CPU1_MAILBOX_OFF + sizeof(*mbox));
								smp_dsb();
								if ((smp_r32(pmu_base, pmu_st_off) & I9100_PMU_CORE_LOCAL_PWR_EN) != I9100_PMU_CORE_LOCAL_PWR_EN) {
									smp_w32(pmu_base, pmu_cfg_off, I9100_PMU_CORE_LOCAL_PWR_EN);
									smp_dsb();
									for (p = 0U; p < I9100_SMP_PMU_POLL_MAX; p++) {
										if ((smp_r32(pmu_base, pmu_st_off) & I9100_PMU_CORE_LOCAL_PWR_EN) == I9100_PMU_CORE_LOCAL_PWR_EN)
											break;
									}
								}
								if (ns_va_q) {
									smp_w32(ns_va_q, 0x1CU + 4U * qcpu, tramp_pa);
									smp_dsb();
								}
								(void)smp_exynos_smc(I9100_SMC_CMD_CPU1BOOT, qcpu, 0U, 0U);
								smp_dsb();
								smp_sev();
								if (gic_base) {
									smp_w32(gic_base, I9100_SMP_GIC_DIST_SOFTINT, (1U << (16U + qcpu)));
									smp_dsb();
								}
								smp_sev();
								if (smp_wait_flag_u32(&sc03e_smp_gic_ready[qcpu], 1U, mct_base, 1U)) {
									smp_kprintf("sc03e SMP S3-a: CPU%u virt+GIC OK!\n", qcpu);
								} else {
									smp_kprintf("sc03e SMP S3-a: CPU%u wake timeout; skipping\n", qcpu);
								}
							}
						}
#endif
					} else {
						i9100_smp_diag.s3a_error = I9100_SMP_ERR_S3A_IPI_TIMEOUT;
						i9100_smp_diag.error = I9100_SMP_ERR_S3A_IPI_TIMEOUT;
						smp_kprintf("i9100 SMP S3-a: SGI1 IPI timeout (tx=%u rx=%u); staying S2\n",
						            i9100_smp_diag.ipi_tx_count,
						            i9100_smp_diag.ipi_rx_count);
					}
				}
			} else {
				smp_kprintf("i9100 SMP S2: CPU1 awake! hb=%u mpidr=0x%08x actlr=0x%08x stepA=%u stepB=%u stepC=%u pmu_cyc=%u smc=%u(0x%x)\n",
				            hb, mpidr, actlr, step_a_polls, step_b_polls,
				            step_c_polls, i9100_smp_diag.pmu_power_cycled,
				            i9100_smp_diag.smc_attempted,
				            i9100_smp_diag.smc_ret);
			}
		} else {
			i9100_smp_diag.error = I9100_SMP_ERR_CPU1_BAD_MAGIC;
			smp_kprintf("i9100 SMP S2: CPU1 bad magic=0x%08x hb=%u\n", magic, hb);
		}
		if (gic_base && gic_ctrl_modified) {
			smp_w32(gic_base, I9100_SMP_GIC_DIST_CTRL, gic_ctrl_before);
			smp_dsb();
		}
		return;
	}

	/* Always restore GIC_DIST_CTRL if we temporarily enabled it. */
	if (gic_base && gic_ctrl_modified) {
		smp_w32(gic_base, I9100_SMP_GIC_DIST_CTRL, gic_ctrl_before);
		smp_dsb();
	}

	/* Final cache-invalidated snapshot on timeout to catch partial writes. */
	smp_inv_range((uintptr_t)mbox, mbox_pa, sizeof(*mbox));
	smp_dsb();
	i9100_smp_diag.cpu1_magic = mbox->magic;
	i9100_smp_diag.cpu1_heartbeat = mbox->heartbeat;
	i9100_smp_diag.error = I9100_SMP_ERR_CPU1_WAKE_TIMEOUT;
	smp_kprintf("i9100 SMP S2: CPU1 wake timeout (sysram=0x%08x rb=0x%08x ns_rb=0x%08x tramp=0x%08x gic=0x%x->0x%x stepA=%u stepB=%u stepC=%u smc=%u(0x%x))\n",
	            i9100_smp_diag.sysram_pa_used, i9100_smp_diag.sysram_readback, tramp_pa,
	            i9100_smp_diag.ns_sysram_readback,
	            i9100_smp_diag.gic_dist_ctrl_before, i9100_smp_diag.gic_dist_ctrl_after,
	            step_a_polls, step_b_polls, step_c_polls,
	            i9100_smp_diag.smc_attempted, i9100_smp_diag.smc_ret);
}

#endif /* BOARD_CONFIG_EXYNOS4210_I9100 */
