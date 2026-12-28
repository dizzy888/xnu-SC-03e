/*
 * Samsung Galaxy S2 (GT-I9100 / Exynos 4210) Dual-Core Cortex-A9 SMP
 * Stage S1 (i9100smp=1): SCU + ACTLR.SMP|FW + S=1 + IS broadcast (real_ncpus=1)
 * Stage S2 (i9100smp=2): CPU1 wake heartbeat probe + safe WFI park (no scheduler)
 * Stage S3-a (i9100smp=3): CPU1 MMU+ACTLR=0x41+virt C+banked GIC+SGI1 IPI (real_ncpus=1)
 * Stage S3-b (i9100smp=4): real_ncpus=2 Mach dual-core scheduler + MCT L1 + SGI1/SGI2 IPI
 *
 * Zero-regression guarantee: default i9100smp=0 (OFF), 0 behavior change.
 */
#ifndef _ARM_I9100_SMP_H_
#define _ARM_I9100_SMP_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Exynos 4210 SCU (Snoop Control Unit) */
#define I9100_SCU_PA                    0x10500000U
#define I9100_SCU_SIZE                  0x00001000U
#define I9100_SCU_REG_CTRL              0x000U
#define I9100_SCU_REG_CONFIG            0x004U
#define I9100_SCU_REG_CPU_STATUS        0x008U
#define I9100_SCU_REG_INV_ALL           0x00CU
#define I9100_SCU_CTRL_ENABLE           (1U << 0)
#define I9100_SCU_INV_ALL_MASK          0x0000FFFFU
#define I9100_SCU_CONFIG_NCPU_MASK      0x00000003U /* 0=1cpu, 1=2cpus */

/* Cortex-A9 ACTLR (p15, 0, r0, c1, c0, 1) */
#define I9100_ACTLR_FW                  (1U << 0)
#define I9100_ACTLR_SMP                 (1U << 6)
#define I9100_ACTLR_SMP_MASK            (I9100_ACTLR_SMP | I9100_ACTLR_FW)

/* Exynos 4210 PMU Core 1 Power Control */
#define I9100_PMU_CORE1_PA              0x10022000U
#define I9100_PMU_CORE1_SIZE            0x00001000U
#define I9100_PMU_ARM_CORE1_CONFIG      0x080U /* 0x10022080 */
#define I9100_PMU_ARM_CORE1_STATUS      0x084U /* 0x10022084 */
#define I9100_PMU_CORE_LOCAL_PWR_EN     0x00000003U

/* Exynos 4210 Chip ID & Secondary Boot SYSRAM */
#define I9100_CHIPID_PA                 0x10000000U
#define I9100_CHIPID_SIZE               0x00001000U
#define I9100_SYSRAM_REV10_PA           0x02020000U
#define I9100_SYSRAM_REV11_PA           0x02025000U
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
/* Exynos 4412 NS SYSRAM (map-exynos4.h): 0x0204F000, CPU1 vector = +0x20 (0x1C + 4*cpu). */
#define I9100_SYSRAM_NS_PA              0x0204F000U
#define I9100_SYSRAM_NS_BOOT_OFF        0x00000020U
#else
#define I9100_SYSRAM_NS_PA              0x0203F000U
#define I9100_SYSRAM_NS_BOOT_OFF        0x0000001CU /* 0x0203F01C (Exynos 4210 TZ CPU1 boot addr) */
#endif
#define I9100_SYSRAM_SIZE               0x00001000U

/* Exynos 4210 Samsung TrustZone SMC_CMD_CPU1BOOT (-4) */
#define I9100_SMC_CMD_CPU1BOOT          0xFFFFFFFCU
/* Diagnostic smc_ret when MVBAR+0x08 is unmapped in XNU MMU (e.g. Secure SVC SBL MVBAR=0x74066b40) */
#define I9100_SMC_RET_UNMAPPED_MVBAR    0xDEAD0005U
/* ARMv7 XNU kernel VA lower bound for cache maintenance VA validation */
#define I9100_SMP_VA_MIN_KERNEL         0x80000000U

/* Exynos 4210 PMU INFORM6/7 persistent stage markers (survive warm reset into _i9100_previous_boot) */
#define I9100_SMP_PMU_INFORM_PA         0x10020000U
#define I9100_SMP_PMU_INFORM_SIZE       0x00001000U
#define I9100_SMP_PMU_INFORM5_OFF       0x814U
#define I9100_SMP_PMU_INFORM6_OFF       0x818U
#define I9100_SMP_PMU_INFORM7_OFF       0x81CU
#define I9100_SMP_TRACE_PREFIX          0x77660000U
#define I9100_SMP_TRACE_STAGE_NS_SYSRAM 0x00C1U
#define I9100_SMP_TRACE_STAGE_SMC_ENTER 0x00C2U
#define I9100_SMP_TRACE_STAGE_SMC_EXIT  0x00C3U
#define I9100_SMP_TRACE_STAGE_SMC_SKIP  0x00C4U

/* Exynos 4210/4412 GIC Distributor SGI0 -> CPU1 */
#define I9100_SMP_GIC_DIST_PA           0x10490000U
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
/* Map all 4 per-CPU GIC Distributor banks (+0x4000 * cpu) on Exynos 4412. */
#define I9100_SMP_GIC_DIST_SIZE         0x00010000U
#else
#define I9100_SMP_GIC_DIST_SIZE         0x00001000U
#endif
#define I9100_SMP_GIC_DIST_CTRL         0x000U
#define I9100_SMP_GIC_DIST_CTRL_ENABLE  (1U << 0)
#define I9100_SMP_GIC_DIST_SOFTINT      0xF00U
#define I9100_SMP_GIC_SGI0_CPU1         0x00020000U /* Filter=00, Target=CPU1, SGI=0 */
#define I9100_SMP_SGI_WAKE              0U
#define I9100_SMP_SGI_AST               1U /* S3-a test IPI / S3-b cause_ast_check */
#define I9100_SMP_SGI_TEST_IPI          I9100_SMP_SGI_AST
#define I9100_SMP_SGI_IDLE              2U /* S3-b machine_signal_idle */
#define I9100_SMP_MAX_STAGE             4U
#define I9100_SMP_S3A_IPI_TARGET        3U
#define I9100_SMP_S3A_POLL_MAX          500000U
#define I9100_SMP_S3B_ONLINE_POLL_MAX   4000000U
/* ARMv7 1 MiB Section: S=1(b16), TEX=001(b12), AP=PRW(b10), C=1(b3), B=1(b2), Section(b1) */
#define I9100_SMP_S3A_L1_SECTION_ATTR   0x0001140EU
/* Required SCTLR bits in Stage S3-a: M(0) | C(2) | Z(11) | I(12) */
#define I9100_SMP_S3A_SCTLR_MASK        0x00001805U

/* Exynos 4210 MCT Global Counter (24 MHz -> 50 ms = 1,200,000 ticks) */
#define I9100_SMP_MCT_PA                0x10050000U
#define I9100_SMP_MCT_SIZE              0x00001000U
#define I9100_SMP_MCT_G_CNT_L           0x100U
#define I9100_SMP_WAKE_TIMEOUT_TICKS    1200000U    /* 50 ms @ 24 MHz */
#define I9100_SMP_WAKE_POLL_MAX         2000000U    /* Hard loop cap (never hang) */
#define I9100_SMP_STEP_C_SHORT_POLL_MAX 200000U     /* Short poll after 0x0203F01C before SMC */
#define I9100_SMP_PMU_POLL_MAX          100000U

/* Little-endian ASCII "SMP1" and CPU1 mailbox magic "SMP2" */
#define I9100_SMP_DIAG_MAGIC            0x31504D53U /* "SMP1" */
#define I9100_SMP_DIAG_VERSION          1U
#define I9100_SMP_CPU1_MAGIC            0x32504D53U /* "SMP2" */

/* Error codes */
#define I9100_SMP_ERR_NONE                  0U
#define I9100_SMP_ERR_SCU_MAP               1U
#define I9100_SMP_ERR_SCU_NOT_DUALCORE      2U
#define I9100_SMP_ERR_SCU_TZ_BLOCKED        3U
#define I9100_SMP_ERR_ACTLR_TZ_BLOCKED      4U
#define I9100_SMP_ERR_STAGE1_INACTIVE       5U
#define I9100_SMP_ERR_PMU_MAP               6U
#define I9100_SMP_ERR_SYSRAM_MAP            7U
#define I9100_SMP_ERR_SYSRAM_TZ_BLOCKED     8U
#define I9100_SMP_ERR_PMU_POWERON_TIMEOUT   9U
#define I9100_SMP_ERR_TRAMPOLINE_PA_FAIL    10U
#define I9100_SMP_ERR_CPU1_WAKE_TIMEOUT     11U
#define I9100_SMP_ERR_CPU1_BAD_MAGIC        12U
#define I9100_SMP_ERR_S3A_TTB_PA_FAIL       13U
#define I9100_SMP_ERR_S3A_KERNEL_PMAP_NULL  14U
#define I9100_SMP_ERR_S3A_VIRT_TIMEOUT      15U
#define I9100_SMP_ERR_S3A_GIC_TIMEOUT       16U
#define I9100_SMP_ERR_S3A_IPI_TIMEOUT       17U
#define I9100_SMP_ERR_S3B_S3A_NOT_READY     18U
#define I9100_SMP_ERR_S3B_PROC_ALLOC_FAIL   19U
#define I9100_SMP_ERR_S3B_ONLINE_TIMEOUT    20U
#define I9100_SMP_ERR_S3B_MCT_L1_STUCK      21U

/* CPU1 trampoline mailbox layout (at page_base + 0x100) */
#define I9100_SMP_CPU1_MAILBOX_OFF          0x100U

struct i9100_smp_cpu1_mailbox {
	uint32_t magic;      /* +0x00: CPU1 writes I9100_SMP_CPU1_MAGIC ("SMP2") */
	uint32_t heartbeat;  /* +0x04: CPU1 increments (>= 1) */
	uint32_t mpidr;      /* +0x08: CPU1 MPIDR */
	uint32_t actlr;      /* +0x0C: CPU1 ACTLR */
	/* Wave 46B Stage S3-a (tail-appended, zero breakage for Stage S2) */
	uint32_t s3a_enable;     /* +0x10: 0=S2 WFI park, 1=S3-a MMU+virt */
	uint32_t boot_ttb_pa;    /* +0x14: 16 KiB-aligned CPU1 boot TTB PA */
	uint32_t kernel_ttb_pa;  /* +0x18: kernel_pmap->pm_l1_phys */
	uint32_t virt_entry;     /* +0x1C: VA of i9100_smp_cpu1_virt_entry */
	uint32_t svc_stack_top;  /* +0x20: VA of CPU1 8 KiB SVC stack top */
	uint32_t irq_stack_top;  /* +0x24: VA of CPU1 8 KiB IRQ stack top */
	uint32_t vbar;           /* +0x28: VA of &ExceptionVectorsBase */
	uint32_t s3a_phys_entry; /* +0x2C: PA of i9100_smp_cpu1_s3a_phys_entry */
};

struct i9100_smp_diag {
	uint32_t magic;                   /* 0x00: "SMP1" (0x31504D53) */
	uint32_t version;                 /* 0x04: 1 */
	uint32_t requested_stage;         /* 0x08: boot-arg i9100smp (0/1/2/3/4) */
	uint32_t active_stage;            /* 0x0C: 0=OFF, 1=S1, 2=S1+S2, 3=S3-a, 4=S3-b */
	uint32_t scu_config;              /* 0x10: SCU_CONFIG (0x10500004) */
	uint32_t scu_ctrl_before;         /* 0x14: SCU_CTRL before */
	uint32_t scu_ctrl_after;          /* 0x18: SCU_CTRL after */
	uint32_t actlr_before;            /* 0x1C: CPU0 ACTLR before */
	uint32_t actlr_after;             /* 0x20: CPU0 ACTLR after */
	uint32_t mpidr_cpu0;              /* 0x24: CPU0 MPIDR */
	uint32_t pmu_core1_status_before; /* 0x28: PMU ARM_CORE1_STATUS before */
	uint32_t pmu_core1_status_after;  /* 0x2C: PMU ARM_CORE1_STATUS after */
	uint32_t cpu1_wake_attempted;     /* 0x30: 1 if Stage S2 wake attempted */
	uint32_t cpu1_heartbeat;          /* 0x34: CPU1 heartbeat count */
	uint32_t cpu1_mpidr;              /* 0x38: CPU1 MPIDR */
	uint32_t cpu1_actlr;              /* 0x3C: CPU1 ACTLR */
	uint32_t error;                   /* 0x40: I9100_SMP_ERR_* */
	uint32_t sysram_pa_used;          /* 0x44: 0x02025000 / 0x0203F000 / 0x02020000 */
	uint32_t trampoline_pa;           /* 0x48: physical addr of CPU1 trampoline */
	uint32_t cpu1_magic;              /* 0x4C: mailbox magic written by CPU1 */
	uint32_t cpu1_poll_loops;         /* 0x50: poll count until wake/timeout */
	uint32_t gic_dist_ctrl_before;    /* 0x54: GIC_DIST_CTRL before S2 */
	uint32_t gic_dist_ctrl_after;     /* 0x58: GIC_DIST_CTRL during S2 (after enable) */
	uint32_t pmu_power_cycled;        /* 0x5C: 1 if Step B PMU Core1 0->3 ran */
	uint32_t step_a_polls;            /* 0x60: Step A warm wake poll iterations */
	uint32_t step_b_polls;            /* 0x64: Step B cold PMU wake poll iterations */
	uint32_t sysram_readback;         /* 0x68: SYSRAM vector readback value */
	/* Wave 43A: Step C NS SYSRAM (0x0203F01C) + Samsung TZ SMC_CMD_CPU1BOOT (-4) */
	uint32_t ns_sysram_readback;      /* 0x6C: NS SYSRAM 0x0203F01C readback */
	uint32_t smc_attempted;           /* 0x70: 1 if SMC_CMD_CPU1BOOT was invoked */
	uint32_t smc_ret;                 /* 0x74: r0 return value from exynos_smc */
	uint32_t step_c_polls;            /* 0x78: Step C poll iterations */
	/* Wave 46B Stage S3-a diagnostics (tail-appended) */
	uint32_t cpu1_sctlr;              /* 0x7C: CPU1 SCTLR in virtual C */
	uint32_t cpu1_vbar;               /* 0x80: CPU1 VBAR in virtual C */
	uint32_t cpu1_virt_entered;       /* 0x84: 1 once CPU1 entered virtual C */
	uint32_t cpu1_gic_ready;          /* 0x88: 1 once CPU1 banked GIC + IRQ enabled */
	uint32_t ipi_tx_count;            /* 0x8C: SGI1 IPIs sent by CPU0 */
	uint32_t ipi_rx_count;            /* 0x90: SGI1 IPIs received & EOI'd by CPU1 */
	uint32_t s3a_error;               /* 0x94: Stage S3-a specific error (0=OK) */
	uint32_t inform5_fast_polls;      /* 0x98: INFORM5 fast-path wake poll count */
	uint32_t cpu1_gic_ctrl_readback;  /* 0x9C: CPU1 GIC_CPU_CTRL (+0x8000) readback */
	/* Wave 50B Stage S3-b diagnostics (tail-appended, offsets 0xA0..0xB4) */
	uint32_t s3b_cpu1_mach_online;    /* 0xA0: 1 once CPU1 completed slave_machine_init */
	uint32_t s3b_cpu1_timer_irqs;     /* 0xA4: CPU1 MCT L1 (SPI 48 / INTID 80) tick count */
	uint32_t s3b_cpu1_cswitch_count;  /* 0xA8: CPU1 machine_switch_context count */
	uint32_t s3b_sgi1_ast_count;      /* 0xAC: SGI1 (cause_ast_check) delivered count */
	uint32_t s3b_sgi2_idle_count;     /* 0xB0: SGI2 (machine_signal_idle) delivered count */
	uint32_t s3b_error;               /* 0xB4: Stage S3-b specific error (0=OK) */
};

extern volatile uint32_t i9100_smp_enabled;
extern volatile uint32_t i9100_smp_shareable;
extern volatile uint32_t i9100_smp_s3b_active;
extern volatile uint32_t i9100_smp_s3b_go;
extern volatile struct i9100_smp_diag i9100_smp_diag;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
extern volatile uint32_t sc03e_smp_gic_ready[4];
extern volatile uint32_t sc03e_smp_s3b_go[4];
extern volatile uint32_t sc03e_smp_s3b_active[4];
extern volatile uint32_t sc03e_smp_mach_online[4];
extern volatile uint32_t sc03e_smp_timer_irqs[4];
void i9100_smp_kick_cpu_s3b(uint32_t cpu);
int i9100_smp_wait_cpu_online(uint32_t cpu);
void i9100_smp_note_cpu_timer_irq(uint32_t cpu);
#endif

void i9100_smp_early_parse_boot_arg(void);
void i9100_smp_stage1_init(void);
void i9100_smp_stage2_wake_cpu1(void);
void i9100_smp_send_sgi(uint32_t target_cpu, uint32_t sgi_id);
void i9100_smp_cpu1_s3a_main(void);
void i9100_smp_handle_sgi(uint32_t sgi_id);
void i9100_smp_kick_cpu1_s3b(void);
int i9100_smp_wait_cpu1_online(void);

#ifdef __cplusplus
}
#endif

#endif /* _ARM_I9100_SMP_H_ */
