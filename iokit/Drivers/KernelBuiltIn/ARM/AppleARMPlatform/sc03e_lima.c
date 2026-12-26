/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Mali-400 MP4 bring-up for Samsung Galaxy S3 alpha (SC-03E, Exynos 4412).
 * Derived from m0xnu gpu/mali400/mali400.c.
 *
 * Safety choices for SC-03E:
 * - G3D voltage uses MAX77686 BUCK4 (0x26 OPMODE=0x30, 0x28 DVS1=0x20 = 1.000V).
 *   Never touches MAX8997 or MAX77693 registers.
 * - G3D clock derives from MPLL (SRC_G3D=0, DIV_G3D=2 -> 267 MHz on 800 MHz MPLL)
 *   so VPLL / FIMD0 LCD clocks are never disturbed.
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include "sc03e_lima.h"
#include "sc03e_mali_tri_job.h"

/* Exynos 4412 PMU & CMU offsets */
#define EXY_PMU_G3D_CONF    0x3c60u
#define EXY_PMU_G3D_STAT    0x3c64u
#define CMU_SRC_G3D         0xc22cu
#define CMU_DIV_G3D         0xc52cu
#define CMU_DIV_STAT_G3D    0xc62cu
#define CMU_GATE_IP_G3D     0xc92cu
#define CMU_GATE_BLOCK      0xc970u
#define CMU_MPLL_CON0       0x10108u
#define CMU_SRC_DMC         0x10200u

#define PMU_POWER_UP        0x00u
#define PMU_STATUS          0x08u
#define PMU_INT_MASK        0x0cu
#define PMU_INT_RAWSTAT     0x10u
#define PMU_INT_CLEAR       0x18u
#define PMU_SW_DELAY        0x1cu

#define L2_MAX_READS        0x18u
#define L2_ENABLE           0x1cu
#define PP_VERSION          0x1000u
#define GP_VERSION          0x006cu

#define VM_PRESENT          0x1u
#define VM_CACHED           0x18fu /* read-cacheable only (avoids tile WB glitches) */

#define W_DTE               0x00000u
#define W_PT                0x01000u
#define W_RSW               0x91000u
#define W_CLEAR_PROG        0x91040u
#define W_STREAM            0x92000u
#define W_POOL              MALI_W_POOL

uint32_t sc03e_mali_last_status;
uint32_t sc03e_mali_clock_mhz;
uint32_t sc03e_mali_gp_ver;
uint32_t sc03e_mali_pp_ver;

static uint32_t sc03e_pt_used[(MALI_W_PT_NUM + 31) / 32];

static inline uint32_t rd(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

static int poll_reg(const struct mali_env *e, uintptr_t a, uint32_t mask, uint32_t want, unsigned us)
{
	for (;;) {
		uint32_t v = rd(a);
		if ((v & mask) == want)
			return 0;
		if (!us--) {
			sc03e_mali_last_status = v;
			return -1;
		}
		e->udelay(1);
	}
}

static int sc03e_g3d_clock_on(const struct mali_env *e)
{
	uint32_t pll = rd(e->cmu + CMU_MPLL_CON0);
	uint32_t parent = 24000000u;
	if (rd(e->cmu + CMU_SRC_DMC) & (1u << 12)) {
		unsigned m = (pll >> 16) & 1023u;
		unsigned p = (pll >> 8) & 63u;
		unsigned s = pll & 7u;
		if ((pll & 0xa0000000u) == 0xa0000000u && m && p) {
			uint64_t hz = (24000000ull * m) / ((uint64_t)p << s);
			if (hz >= 100000000ull && hz <= 1600000000ull)
				parent = (uint32_t)hz;
		}
	}
	/* Target <= 300 MHz from MPLL (e.g., 880/3 = 293 MHz at stock 1.000V BUCK4) */
	unsigned div = (parent + 299999999u) / 300000000u;
	if (!div || div > 16u)
		div = 4u;

	wr(e->cmu + CMU_GATE_BLOCK, rd(e->cmu + CMU_GATE_BLOCK) | (1u << 3));
	wr(e->cmu + CMU_GATE_IP_G3D, rd(e->cmu + CMU_GATE_IP_G3D) & ~1u);
	wr(e->cmu + CMU_DIV_G3D, (rd(e->cmu + CMU_DIV_G3D) & ~0xfu) | (div - 1u));
	if (poll_reg(e, e->cmu + CMU_DIV_STAT_G3D, 1u, 0u, 1000u))
		return MALI_ERR_POWER;
	/* SRC_G3D bits [8]=0 (MUX_G3D=MOUT_G3D0), [0]=0 (MUX_G3D0=SCLK_MPLL) */
	wr(e->cmu + CMU_SRC_G3D, rd(e->cmu + CMU_SRC_G3D) & ~0x101u);
	e->udelay(10);
	wr(e->cmu + CMU_GATE_IP_G3D, rd(e->cmu + CMU_GATE_IP_G3D) | 1u);
	sc03e_mali_clock_mhz = (parent / div + 500000u) / 1000000u;
	return MALI_OK;
}

void sc03e_mali_pt_reset(const struct mali_env *e)
{
	uint32_t *w = (uint32_t *)e->mem;
	for (unsigned i = 0; i < (MALI_W_PT_NUM + 31) / 32; i++)
		sc03e_pt_used[i] = 0;
	for (unsigned i = 0; i < W_STREAM / 4; i++)
		w[i] = 0;
}

int sc03e_mali_map_va(const struct mali_env *e, uint32_t va, uint32_t pa, uint32_t len)
{
	uint32_t *dte = (uint32_t *)(e->mem + W_DTE);
	uint32_t last_dte = ~0u;
	uint32_t *pt = 0;

	if (!len)
		return MALI_ERR_MAP;
	uint32_t end = va + (len - 1u);
	if (end < va)
		return MALI_ERR_MAP;
	uint32_t a0 = va & ~0xfffu;
	uint32_t p0 = pa & ~0xfffu;
	if (p0 + ((end & ~0xfffu) - a0) < p0)
		return MALI_ERR_MAP;

	pa = p0;
	for (uint32_t a = a0; a <= end; a += 0x1000u, pa += 0x1000u) {
		uint32_t dte_idx = a >> 22;
		if (dte_idx != last_dte) {
			uint32_t d = dte[dte_idx];
			if (!(d & VM_PRESENT)) {
				unsigned i = MALI_W_PT_NUM;
				for (unsigned w = 0; w < (MALI_W_PT_NUM + 31) / 32; w++) {
					uint32_t free_bits = ~sc03e_pt_used[w];
					if (free_bits) {
						unsigned bit = (unsigned)__builtin_ctz(free_bits);
						unsigned cand = (w << 5) + bit;
						if (cand < MALI_W_PT_NUM) {
							sc03e_pt_used[w] |= 1u << bit;
							i = cand;
							break;
						}
					}
				}
				if (i == MALI_W_PT_NUM)
					return MALI_ERR_MAP;
				d = (e->mem_pa + W_PT + 0x1000u * i) | VM_PRESENT;
				dte[dte_idx] = d;
			}
			pt = (uint32_t *)(e->mem + (d & ~0xfffu) - e->mem_pa);
			last_dte = dte_idx;
		}
		pt[(a >> 12) & 0x3ffu] = pa | VM_CACHED;
		if (a == 0xfffff000u)
			break;
	}
	return MALI_OK;
}

void sc03e_mali_unmap_va(const struct mali_env *e, uint32_t va, uint32_t len)
{
	uint32_t *dte = (uint32_t *)(e->mem + W_DTE);
	uint32_t last_dte = ~0u;
	uint32_t *pt = 0;

	if (!len)
		return;
	uint32_t end = va + (len - 1u);
	if (end < va)
		return;
	for (uint32_t a = va & ~0xfffu; a <= end; a += 0x1000u) {
		uint32_t dte_idx = a >> 22;
		if (dte_idx != last_dte) {
			uint32_t d = dte[dte_idx];
			pt = (d & VM_PRESENT) ? (uint32_t *)(e->mem + (d & ~0xfffu) - e->mem_pa) : 0;
			last_dte = dte_idx;
		}
		if (pt)
			pt[(a >> 12) & 0x3ffu] = 0u;
		if (a == 0xfffff000u)
			break;
	}
}

int sc03e_mali_mmu_init(const struct mali_env *e, uintptr_t mmu)
{
	wr(mmu + MMU_COMMAND, MMU_CMD_HARD_RESET);
	if (poll_reg(e, mmu + MMU_DTE_ADDR, ~0u, 0u, 100u))
		return MALI_ERR_MMU;
	wr(mmu + MMU_INT_MASK, 3u);
	wr(mmu + MMU_DTE_ADDR, e->mem_pa + W_DTE);
	wr(mmu + MMU_COMMAND, MMU_CMD_ENABLE_PAGING);
	if (poll_reg(e, mmu + MMU_STATUS, MMU_STATUS_PAGING, MMU_STATUS_PAGING, 100u))
		return MALI_ERR_MMU;
	return MALI_OK;
}

int sc03e_mali_l2_flush(const struct mali_env *e)
{
	wr(e->gpu + M_L2 + L2_COMMAND, 1u);
	return poll_reg(e, e->gpu + M_L2 + L2_STATUS, 1u, 0u, 1000u) ? MALI_ERR_L2 : MALI_OK;
}

int sc03e_mali_pp_hard_reset(const struct mali_env *e, uintptr_t pp)
{
	wr(pp + PP_PERF_CNT_0_LIMIT, 0xc0ffe000u);
	wr(pp + PP_INT_MASK, 0u);
	wr(pp + PP_CTRL, PP_CTRL_STOP_BUS);
	if (poll_reg(e, pp + PP_STATUS, 1u << 4, 1u << 4, 1000u))
		return MALI_ERR_RESET;
	wr(pp + PP_CTRL, PP_CTRL_FORCE_RESET);
	for (unsigned us = 0;; us++) {
		wr(pp + PP_PERF_CNT_0_LIMIT, 0xc01a0000u);
		if (rd(pp + PP_PERF_CNT_0_LIMIT) == 0xc01a0000u)
			break;
		if (us == 1000u)
			return MALI_ERR_RESET;
		e->udelay(1);
	}
	wr(pp + PP_PERF_CNT_0_LIMIT, 0u);
	wr(pp + PP_INT_CLEAR, PP_IRQ_ALL);
	return MALI_OK;
}

int sc03e_mali_init(const struct mali_env *e)
{
	uintptr_t g = e->gpu;
	int err;

	/* Power up MAX77686 BUCK4 (vdd_g3d) to 1.000V (0x20) if callbacks supplied */
	if (e->pmic_read && e->pmic_write) {
		uint8_t ctrl = 0, volt = 0;
		if (!e->pmic_read(e->pmic_cookie, 0x26u, &ctrl) ||
		    !e->pmic_read(e->pmic_cookie, 0x28u, &volt))
			return MALI_ERR_POWER;
		if (volt < 0x20u || volt > 0x30u) {
			if (!e->pmic_write(e->pmic_cookie, 0x28u, 0x20u))
				return MALI_ERR_POWER;
		}
		if ((ctrl & 0x30u) != 0x30u) {
			if (!e->pmic_write(e->pmic_cookie, 0x26u, (uint8_t)((ctrl & ~0x30u) | 0x30u)))
				return MALI_ERR_POWER;
		}
		e->udelay(1000u);
	}

	if ((err = sc03e_g3d_clock_on(e)))
		return err;

	wr(e->pmu + EXY_PMU_G3D_CONF, 7u);
	if (poll_reg(e, e->pmu + EXY_PMU_G3D_STAT, 7u, 7u, 10000u))
		return MALI_ERR_POWER;

	sc03e_mali_gp_ver = rd(g + GP_VERSION);
	sc03e_mali_pp_ver = rd(g + M_PP(0) + PP_VERSION);
	sc03e_mali_last_status = sc03e_mali_pp_ver;
	if ((sc03e_mali_pp_ver >> 16) != 0xcd07u)
		return MALI_ERR_ID;

	wr(g + M_PMU + PMU_INT_MASK, 0u);
	wr(g + M_PMU + PMU_SW_DELAY, 0xffffu);
	if (rd(g + M_PMU + PMU_STATUS)) {
		wr(g + M_PMU + PMU_POWER_UP, rd(g + M_PMU + PMU_STATUS));
		if (poll_reg(e, g + M_PMU + PMU_INT_RAWSTAT, 1u, 1u, 100000u))
			return MALI_ERR_POWER;
		wr(g + M_PMU + PMU_INT_CLEAR, 1u);
	}

	if ((err = sc03e_mali_l2_flush(e)))
		return err;
	wr(g + M_L2 + L2_ENABLE, 3u);
	wr(g + M_L2 + L2_MAX_READS, 0x1cu);

	sc03e_mali_pt_reset(e);
	if ((err = sc03e_mali_map_va(e, e->mem_pa, e->mem_pa, MALI_MEM_SIZE)))
		return err;
	e->flush(e->mem, W_STREAM);
	for (unsigned i = 0; i < 5u; i++)
		if ((err = sc03e_mali_mmu_init(e, g + M_MMU(i))))
			return err;
	for (unsigned i = 0; i < 4u; i++)
		if ((err = sc03e_mali_pp_hard_reset(e, g + M_PP(i))))
			return err;
	return MALI_OK;
}

static uint32_t pp_clear_stream(uint32_t *s, uint32_t width, uint32_t height)
{
	uint32_t n = 0;
	for (uint32_t y = 0; y < (height + 15u) / 16u; y++)
		for (uint32_t x = 0; x < (width + 15u) / 16u; x++) {
			s[n++] = 0u;
			s[n++] = 0xb8000000u | x | (y << 8);
		}
	s[n++] = 0u;
	s[n++] = 0xbc000000u;
	return n * 4u;
}

static void pp_clear_frame(uint32_t f[MALI_PP_FRAME_REGS], uint32_t wb[3 * MALI_PP_WB_REGS],
                           const struct mali_fb *fb, uint32_t stream_pa, uint32_t rsw_pa, uint32_t rgba)
{
	for (unsigned i = 0; i < MALI_PP_FRAME_REGS; i++) f[i] = 0;
	for (unsigned i = 0; i < 3 * MALI_PP_WB_REGS; i++) wb[i] = 0;
	f[0] = stream_pa;
	f[1] = rsw_pa;
	f[3] = 1u << 1;
	f[4] = 0xffffffu;
	f[6] = f[7] = f[8] = f[9] = rgba;
	f[10] = fb->width - 1u;
	f[11] = fb->height - 1u;
	f[16] = 1u;
	f[17] = fb->height * 2u - 1u;
	f[18] = 0x77u;
	f[19] = 1u;
	f[21] = (1u << 2) | (1u << 3) | (1u << 9) | (1u << 10) | (1u << 11);
	f[22] = 0x8888u;
	wb[0] = 2u;
	wb[1] = fb->pa;
	wb[2] = 0x03u; /* B8G8R8A8 */
	wb[4] = 0u;
	wb[5] = fb->stride / 8u;
}

void sc03e_mali_pp_start(uintptr_t pp, const uint32_t *f, const uint32_t *wb)
{
	for (unsigned i = 0; i < MALI_PP_FRAME_REGS; i++)
		wr(pp + PP_FRAME + 4u * i, f[i]);
	for (unsigned i = 0; i < 3u; i++) {
		const uint32_t *w = &wb[i * MALI_PP_WB_REGS];
		wr(pp + PP_WB(i), w[0]);
		if (w[0]) {
			for (unsigned j = 1; j < MALI_PP_WB_REGS; j++)
				wr(pp + PP_WB(i) + 4u * j, w[j]);
		}
	}
	wr(pp + PP_INT_CLEAR, PP_IRQ_ALL);
	wr(pp + PP_CTRL, PP_CTRL_START);
}

static int pp_wait_one(const struct mali_env *e, uintptr_t pp)
{
	for (unsigned i = 0; i < 1000000u; i++) {
		uint32_t s = rd(pp + PP_INT_RAWSTAT);
		sc03e_mali_last_status = s;
		if (s & PP_IRQ_ERROR)
			return MALI_ERR_JOB;
		if (s & PP_IRQ_END_OF_FRAME) {
			wr(pp + PP_INT_CLEAR, PP_IRQ_ALL);
			return MALI_OK;
		}
		e->udelay(1);
	}
	sc03e_mali_pp_hard_reset(e, pp);
	return MALI_ERR_TIMEOUT;
}

int sc03e_mali_pp_clear(const struct mali_env *e, const struct mali_fb *fb, uint32_t rgba)
{
	static const uint32_t clear_prog[8] = {
		0x00020425u, 0x0000000cu, 0x01e007cfu, 0xb0000000u,
		0x000005f5u, 0x00000000u, 0x00000000u, 0x00000000u,
	};
	uintptr_t pp = e->gpu + M_PP(0);
	uint32_t *rsw = (uint32_t *)(e->mem + W_RSW);
	uint32_t f[MALI_PP_FRAME_REGS], wb[3 * MALI_PP_WB_REGS];
	int err;

	if (!fb->width || !fb->height || fb->width > 4096u || fb->height > 4096u ||
	    fb->stride < fb->width * 4u || (fb->stride & 7u) || fb->stride > 16384u ||
	    ((fb->width + 15u) / 16u) * ((fb->height + 15u) / 16u) * 8u + 8u > W_POOL - W_STREAM)
		return MALI_ERR_MAP;
	if ((err = sc03e_mali_map_va(e, fb->pa, fb->pa, fb->stride * fb->height)))
		return err;

	for (unsigned i = 0; i < 16u; i++) rsw[i] = 0;
	rsw[8] = 0x0000f008u;
	rsw[9] = e->mem_pa + W_CLEAR_PROG;
	rsw[13] = 0x00000100u;
	for (unsigned i = 0; i < 8u; i++)
		((uint32_t *)(e->mem + W_CLEAR_PROG))[i] = clear_prog[i];
	uint32_t len = pp_clear_stream((uint32_t *)(e->mem + W_STREAM), fb->width, fb->height);
	e->flush(e->mem, W_STREAM + len);

	for (unsigned i = 1; i < 5u; i++)
		wr(e->gpu + M_MMU(i) + MMU_COMMAND, MMU_CMD_ZAP_CACHE);
	if ((err = sc03e_mali_l2_flush(e)))
		return err;

	pp_clear_frame(f, wb, fb, e->mem_pa + W_STREAM, e->mem_pa + W_RSW, rgba);
	sc03e_mali_pp_start(pp, f, wb);
	return pp_wait_one(e, pp);
}

int sc03e_mali_run_job(const struct mali_env *e, const struct mali_job *job, const struct mali_fb *fb)
{
	uintptr_t gp = e->gpu;
	uint32_t pa = e->mem_pa + W_POOL;
	uint32_t f[MALI_PP_FRAME_REGS], wb[3 * MALI_PP_WB_REGS];
	int err;

	if ((err = sc03e_mali_map_va(e, fb->pa, fb->pa, fb->stride * fb->height)))
		return err;
	for (unsigned i = 0; i < job->nranges; i++) {
		const struct mali_job_range *r = &job->ranges[i];
		uint32_t *p = (uint32_t *)(e->mem + (pa - e->mem_pa));
		if (pa - e->mem_pa + r->size > MALI_MEM_SIZE)
			return MALI_ERR_MAP;
		for (unsigned j = 0; j < r->size / 4u; j++)
			p[j] = 0;
		for (unsigned j = 0; j < job->nblobs; j++) {
			const struct mali_job_blob *b = &job->blobs[j];
			if (b->va - r->va < r->size)
				for (unsigned k = 0; k < b->n; k++)
					p[(b->va - r->va) / 4u + k] = b->w[k];
		}
		if ((err = sc03e_mali_map_va(e, r->va, pa, r->size)))
			return err;
		pa += r->size;
	}
	e->flush(e->mem, pa - e->mem_pa);
	for (unsigned i = 0; i < 5u; i++)
		wr(e->gpu + M_MMU(i) + MMU_COMMAND, MMU_CMD_ZAP_CACHE);
	if ((err = sc03e_mali_l2_flush(e)))
		return err;

	wr(gp + GP_INT_MASK, 0u);
	wr(gp + GP_INT_CLEAR, GP_IRQ_RESET_DONE);
	wr(gp + GP_CMD, GP_CMD_SOFT_RESET);
	if (poll_reg(e, gp + GP_INT_RAWSTAT, GP_IRQ_RESET_DONE, GP_IRQ_RESET_DONE, 1000u))
		return MALI_ERR_RESET;
	wr(gp + GP_INT_CLEAR, GP_IRQ_ALL);
	for (unsigned i = 0; i < 6u; i++)
		wr(gp + GP_FRAME + 4u * i, job->gp[i]);
	wr(gp + GP_CMD, GP_CMD_UPDATE_ALLOC);
	wr(gp + GP_CMD, GP_CMD_START_VS | GP_CMD_START_PLBU);
	for (unsigned i = 0;; i++) {
		uint32_t s = rd(gp + GP_INT_RAWSTAT);
		sc03e_mali_last_status = s;
		if (s & GP_IRQ_ERROR)
			return MALI_ERR_JOB;
		if ((s & (GP_IRQ_VS_END | GP_IRQ_PLBU_END)) == (GP_IRQ_VS_END | GP_IRQ_PLBU_END))
			break;
		if (i == 1000000u)
			return MALI_ERR_TIMEOUT;
		e->udelay(1);
	}
	wr(gp + GP_INT_CLEAR, GP_IRQ_ALL);

	for (unsigned i = 0; i < MALI_PP_FRAME_REGS; i++) f[i] = job->pp[i];
	for (unsigned i = 0; i < 3 * MALI_PP_WB_REGS; i++) wb[i] = job->wb[i];
	wb[1] = fb->pa;
	wb[2] = 0x03u;
	wb[4] = 0u;
	wb[5] = fb->stride / 8u;
	wb[6] = 0u;
	for (unsigned i = 0; i < job->num_pp; i++) {
		f[0] = job->plbu_array[i];
		sc03e_mali_pp_start(e->gpu + M_PP(i), f, wb);
	}
	for (unsigned i = 0; i < job->num_pp; i++)
		if ((err = pp_wait_one(e, e->gpu + M_PP(i))))
			return err;
	return MALI_OK;
}

int sc03e_mali_run_tri_test(const struct mali_env *e, uint32_t scratch_pa, uint8_t *scratch_va,
                            uint32_t *out_bad_px, uint32_t *out_tri_px, int *out_clear_err, int *out_tri_err)
{
	/* Offscreen 720x1280 BGRA scratch (3.52 MiB) inside SC03E_MALI_POOL_BASE_PA */
	const struct mali_fb fb = { scratch_pa, 720u, 1280u, 2880u };
	uint32_t *px = (uint32_t *)scratch_va;
	const uint32_t clear_rgba = 0xff336699u; /* R=0x99,G=0x66,B=0x33,A=0xff -> BGRA 0xff996633 */
	const uint32_t expect_bgra = 0xff996633u;

	for (uint32_t i = 0; i < 720u * 1280u; i++)
		px[i] = 0xdeadbeefu;
	e->flush(scratch_va, 720u * 1280u * 4u);

	int cerr = sc03e_mali_pp_clear(e, &fb, clear_rgba);
	if (out_clear_err) *out_clear_err = cerr;
	uint32_t bad = 0;
	if (cerr == MALI_OK) {
		for (uint32_t i = 0; i < 720u * 1280u; i++)
			if (px[i] != expect_bgra) bad++;
	}
	if (out_bad_px) *out_bad_px = bad;

	int terr = sc03e_mali_run_job(e, &tri_job, &fb);
	if (out_tri_err) *out_tri_err = terr;
	uint32_t tri_px = 0;
	if (terr == MALI_OK) {
		/* Count non-background pixels rendered by Mali-400 GP+PLBU+4xPP */
		uint32_t bg = px[0];
		for (uint32_t y = 0; y < 1280u; y += 8u)
			for (uint32_t x = 0; x < 720u; x += 8u)
				if (px[y * 720u + x] != bg && px[y * 720u + x] != 0xdeadbeefu)
					tri_px++;
	}
	if (out_tri_px) *out_tri_px = tri_px;
	return (cerr == MALI_OK && bad == 0u && terr == MALI_OK && tri_px > 100u) ? MALI_OK : -1;
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
