/* ARMv7 short descriptors, SCTLR.TRE=0. Cortex-A9 cannot cache WT pages. */
#ifndef I9100_CACHE_POLICY_H
#define I9100_CACHE_POLICY_H
#include <stdint.h>

#define I9100_L2_SHAREABLE       0x400U /* Bit 10: S=1 */
#define I9100_L2_CACHE_MASK      0x5ccU /* TEX[2:0] | C | B | S */
#define I9100_L2_NORMAL_WBWA     0x04cU /* TEX=001, C=1, B=1, S=0 (default UP) */
#define I9100_L2_NORMAL_NC       0x040U /* TEX=001, C=0, B=0, S=0 (default UP) */
#define I9100_L2_NORMAL_WBWA_SMP 0x44cU /* TEX=001, C=1, B=1, S=1 (i9100smp>=1) */
#define I9100_L2_NORMAL_NC_SMP   0x440U /* TEX=001, C=0, B=0, S=1 (i9100smp>=1) */
#define I9100_L1_NORMAL_NC       0x1000U
#define I9100_L1_NORMAL_NC_SMP   0x11000U

extern uint32_t i9100_ram_start, i9100_ram_bytes;
extern uint32_t i9100_scanout_start, i9100_scanout_end;
extern volatile uint32_t i9100_smp_shareable;

static inline unsigned i9100_ram_cache_policy_smp(uint32_t pa, uint32_t ram_start,
    uint32_t ram_bytes, uint32_t scanout_start, uint32_t scanout_end,
    int inhibit, int smp_shareable)
{
    unsigned s_bit = smp_shareable ? I9100_L2_SHAREABLE : 0U;
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)
    /* SC-03E live FIMD0 scanout carveout (0x5EC00000..0x5EFFFFFF) sits above
     * XNU's 491 MiB managed RAM window; map it Normal Non-Cacheable (WC) so
     * 720x1280 framebuffer blits burst to LPDDR2 instead of stalling Strongly-Ordered. */
    if (pa >= 0x5EC00000U && pa < 0x5F000000U)
        return I9100_L2_NORMAL_NC | s_bit;
#endif
    /* Subtraction avoids an overflowing RAM end address. MMIO stays ordered. */
    if (pa < ram_start || pa - ram_start >= ram_bytes) return 0;
    if (inhibit || (pa >= scanout_start && pa < scanout_end))
        return I9100_L2_NORMAL_NC | s_bit;
    return I9100_L2_NORMAL_WBWA | s_bit;
}

static inline unsigned i9100_ram_cache_policy(uint32_t pa, uint32_t ram_start,
    uint32_t ram_bytes, uint32_t scanout_start, uint32_t scanout_end, int inhibit)
{
    return i9100_ram_cache_policy_smp(pa, ram_start, ram_bytes,
        scanout_start, scanout_end, inhibit, 0);
}

static inline unsigned i9100_cache_policy(uint32_t pa, int inhibit)
{
    return i9100_ram_cache_policy_smp(pa, i9100_ram_start, i9100_ram_bytes,
        i9100_scanout_start, i9100_scanout_end, inhibit, (i9100_smp_shareable != 0U));
}
#endif
