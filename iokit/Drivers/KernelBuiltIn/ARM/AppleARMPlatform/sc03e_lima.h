/* SPDX-License-Identifier: GPL-2.0 */
/*
 * SC-03E (Exynos 4412, Mali-400 MP4) Lima/m0xnu-compatible hardware interface.
 * Derived from m0xnu gpu/mali400/mali400.h & gpu/ios-gl/mali_abi.h.
 * Uses a dedicated 224 MiB DRAM carve-out (0x71000000..0x7F000000) above XNU RAM
 * (0x40000000..0x71000000) and MAX77686 BUCK4 for G3D power.
 */
#ifndef SC03E_LIMA_H
#define SC03E_LIMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Physical memory carve-out (in SC-03E upper 1 GiB LPDDR2, outside XNU RAM) */
#define SC03E_MALI_CARVE_BASE    0x90000000u
#define SC03E_MALI_CARVE_END     0x9E000000u
#define SC03E_MALI_WORK_PA       0x90000000u /* 1.5 MiB: DTE + 144 PTs + clear + pool */
#define SC03E_MALI_STATUS_PA     0x90200000u /* 4 KiB uncached shared done_seq page */
#define SC03E_MALI_POOL_BASE_PA  0x90400000u /* 216 MiB per-client GPU pool */
#define SC03E_MALI_POOL_END_PA   0x9DC00000u
#define SC03E_MALI_FB_PA         0x5EC00000u /* 720x1280x4 live FIMD0 scanout */

/* Per-client pool slices (all 4 MiB DTE-aligned, sum = 216 MiB inside 216 MiB) */
#define SC03E_MALI_BB_POOL_SIZE  0x06800000u /* slot 0 (backboardd): 104 MiB */
#define SC03E_MALI_SB_POOL_SIZE  0x02000000u /* slot 1 (SpringBoard): 32 MiB */
#define SC03E_MALI_APP_POOL_SIZE 0x01400000u /* slots 2..5 (apps): 4x 20 MiB */
#define SC03E_MALI_MAX_CLIENTS   6u

/* Non-colliding IOUserClient selectors (v1/v2 use 0..5) */
#define SC03E_MALI_CMD_INFO         100u /* out: [0]=0x400, [1]=4, [2]=work_pa, [3]=mem_size */
#define SC03E_MALI_CMD_CLEAR        101u /* in:  [0]=fb_pa, [1]=w, [2]=h, [3]=stride, [4]=rgba */
#define SC03E_MALI_CMD_MAP_VA       102u /* in:  [0]=va, [1]=pa, [2]=size */
#define SC03E_MALI_CMD_SUBMIT_GP    103u /* struct_in: uint32_t gp[6] */
#define SC03E_MALI_CMD_SUBMIT_PP    104u /* struct_in: struct sc03e_mali_pp_submit */
#define SC03E_MALI_CMD_BIND_SCANOUT 107u /* in:  [0]=surface_id, [1]=direct_pa, [2]=stride */
#define SC03E_MALI_CMD_SUBMIT_GP_PP 108u /* struct_in: struct sc03e_mali_gp_pp_submit */
#define SC03E_MALI_CMD_WAIT_IDLE    109u /* scalar: drain async worker & wait PP */
#define SC03E_MALI_CMD_MAP_IOSURF   110u /* in: [0]=uva,[1]=sz,[2]=create -> out:[0]=gva */
#define SC03E_MALI_CMD_WAIT_SEQ     120u /* scalar_in[0]=target_seq */

#define MALI_PP_FRAME_REGS       23
#define MALI_PP_WB_REGS          12

#define MALI_W_PT_NUM            144
#define MALI_W_POOL              0xa0000
#define MALI_MEM_SIZE            0x180000

struct sc03e_mali_pp_submit {
	uint32_t num_pp;
	uint32_t plbu[4];
	uint32_t stack[4];
	uint32_t frame[MALI_PP_FRAME_REGS];
	uint32_t wb[3 * MALI_PP_WB_REGS];
};

struct sc03e_mali_gp_pp_submit {
	uint32_t gp[6];
	struct sc03e_mali_pp_submit pp;
};

struct mali_env {
	uintptr_t gpu;		/* 0x13000000 mapped */
	uintptr_t cmu;		/* 0x10030000 mapped */
	uintptr_t pmu;		/* 0x10020000 mapped */
	uint8_t *mem;		/* work area, >= MALI_MEM_SIZE, 4 KiB aligned */
	uint32_t mem_pa;	/* SC03E_MALI_WORK_PA */
	void *pmic_cookie;
	int (*pmic_read)(void *cookie, unsigned reg, uint8_t *val);
	int (*pmic_write)(void *cookie, unsigned reg, uint8_t val);
	void (*udelay)(unsigned us);
	void (*flush)(void *p, uint32_t len);
};

struct mali_fb {
	uint32_t pa;
	uint32_t width, height, stride;
};

enum {
	MALI_OK = 0,
	MALI_ERR_POWER = -1,
	MALI_ERR_ID = -2,
	MALI_ERR_L2 = -3,
	MALI_ERR_MMU = -4,
	MALI_ERR_RESET = -5,
	MALI_ERR_MAP = -6,
	MALI_ERR_TIMEOUT = -7,
	MALI_ERR_JOB = -8,
};

struct mali_job_range { uint32_t va, size; };
struct mali_job_blob { uint32_t va, n; const uint32_t *w; };
struct mali_job {
	const struct mali_job_range *ranges;
	const struct mali_job_blob *blobs;
	unsigned nranges, nblobs, num_pp;
	uint32_t gp[6];
	uint32_t pp[MALI_PP_FRAME_REGS];
	uint32_t wb[3 * MALI_PP_WB_REGS];
	uint32_t plbu_array[4];
};

/* Exynos 4412 Mali-400 register offsets */
#define M_L2                0x1000u
#define M_PMU               0x2000u
#define M_MMU(i)            (0x3000u + 0x1000u * (i))
#define M_PP(i)             (0x8000u + 0x2000u * (i))

#define L2_STATUS           0x08u
#define L2_COMMAND          0x10u
#define MMU_DTE_ADDR        0x00u
#define MMU_STATUS          0x04u
#define MMU_COMMAND         0x08u
#define MMU_INT_MASK        0x1cu
#define MMU_CMD_ENABLE_PAGING 0x00u
#define MMU_CMD_ZAP_CACHE   0x04u
#define MMU_CMD_HARD_RESET  0x06u
#define MMU_STATUS_PAGING   (1u << 0)

#define PP_FRAME            0x0000u
#define PP_WB(i)            (0x0100u * ((i) + 1u))
#define PP_STATUS           0x1008u
#define PP_CTRL             0x100cu
#define PP_INT_RAWSTAT      0x1020u
#define PP_INT_CLEAR        0x1024u
#define PP_INT_MASK         0x1028u
#define PP_PERF_CNT_0_LIMIT 0x1088u
#define PP_CTRL_STOP_BUS    (1u << 0)
#define PP_CTRL_FORCE_RESET (1u << 5)
#define PP_CTRL_START       (1u << 6)
#define PP_CTRL_SOFT_RESET  (1u << 7)
#define PP_IRQ_END_OF_FRAME (1u << 0)
#define PP_IRQ_ERROR        0x0f18u
#define PP_IRQ_RESET_DONE   (1u << 12)
#define PP_IRQ_ALL          0x1fffu

#define GP_FRAME            0x00u
#define GP_CMD              0x20u
#define GP_INT_RAWSTAT      0x24u
#define GP_INT_CLEAR        0x28u
#define GP_INT_MASK         0x2cu
#define GP_CMD_START_VS     (1u << 0)
#define GP_CMD_START_PLBU   (1u << 1)
#define GP_CMD_UPDATE_ALLOC (1u << 4)
#define GP_CMD_SOFT_RESET   (1u << 10)
#define GP_IRQ_VS_END       (1u << 0)
#define GP_IRQ_PLBU_END     (1u << 1)
#define GP_IRQ_RESET_DONE   (1u << 19)
#define GP_IRQ_ERROR        0x706e44u
#define GP_IRQ_ALL          0x7fffffu

extern uint32_t sc03e_mali_last_status;
extern uint32_t sc03e_mali_clock_mhz;
extern uint32_t sc03e_mali_gp_ver;
extern uint32_t sc03e_mali_pp_ver;
extern volatile uint32_t sc03e_mali_perf[8];

int sc03e_mali_init(const struct mali_env *env);
int sc03e_mali_pp_clear(const struct mali_env *env, const struct mali_fb *fb, uint32_t rgba);
int sc03e_mali_run_job(const struct mali_env *env, const struct mali_job *job, const struct mali_fb *fb);
int sc03e_mali_run_tri_test(const struct mali_env *env, uint32_t scratch_pa, uint8_t *scratch_va,
                            uint32_t *out_bad_px, uint32_t *out_tri_px, int *out_clear_err, int *out_tri_err);
void sc03e_mali_pt_reset(const struct mali_env *env);
int sc03e_mali_map_va(const struct mali_env *env, uint32_t va, uint32_t pa, uint32_t len);
void sc03e_mali_unmap_va(const struct mali_env *env, uint32_t va, uint32_t len);
int sc03e_mali_l2_flush(const struct mali_env *env);
int sc03e_mali_mmu_init(const struct mali_env *env, uintptr_t mmu);
void sc03e_mali_pp_start(uintptr_t pp, const uint32_t *f, const uint32_t *wb);
int sc03e_mali_pp_hard_reset(const struct mali_env *env, uintptr_t pp);

/* Called by I9CTL1 usbcdc verb "lima-test" */
unsigned sc03e_lima_run_diag(char *out, unsigned cap);

/* Zero-copy direct FIMD0 scanout bridge (IOS7I9100Mali <-> IOS7LeoDisplay) */
int sc03e_direct_scanout_lookup(uint32_t surface_id, uint32_t *out_pa,
                                uint32_t *out_stride, uint32_t *out_seq);
void sc03e_direct_scanout_invalidate(uint32_t surface_id);
void sc03e_lima_wait_seq_global(uint32_t target_seq);

#ifdef __cplusplus
}
#endif
#endif
