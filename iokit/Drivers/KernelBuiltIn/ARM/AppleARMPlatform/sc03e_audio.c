/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Exynos 4412 (SC-03E / midas) Wolfson WM1811 Audio Codec (I2C4 @ 0x1A)
 * and Exynos I2S0 (0x03830000) hardware driver.
 *
 * Clocks:
 *   - MAX77686 LDO3 (1.8V DBVDD1) & REG_PMIC_32KHZ (0x07) enabled by IOS7I9100Power
 *   - GPJ0[4] = 1 (CODEC_LDO_EN / LDO1ENA)
 *   - PMU_DEBUG (0x10020A00) = 0x0900 (CLKOUT = 24 MHz XUSBXTI -> WM1811 MCLK1)
 *   - EPLL = 49.152 MHz (M=49, P=3, S=3, K=9961) -> SCLK_AUDIO0 /1 -> AUDSS /4 = 12.288 MHz
 *   - WM1811 FLL1 locks 24 MHz / 2 -> 98.304 MHz / 8 = 12.288 MHz, AIF1 Master 48 kHz 16-bit I2S
 *   - Exynos I2S0 runs as Slave on GPZ[0..4] (func 2)
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include "sc03e_audio.h"
#include <stdint.h>
#include <libkern/libkern.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void IODelay(unsigned microseconds);

#define SC03E_PMU_PA        0x10020000U
#define SC03E_CMU_TOP_PA    0x1003C000U
#define SC03E_GPIO_R_PA     0x11000000U
#define SC03E_GPIO_L_PA     0x11400000U
#define SC03E_I2C4_PA       0x138A0000U
#define SC03E_AUDSS_PA      0x03810000U
#define SC03E_I2S0_PA       0x03830000U
#define SC03E_GPZ_PA        0x03860000U

/* S3C2440 I2C4 registers */
#define IICCON              0x00U
#define IICSTAT             0x04U
#define IICADD              0x08U
#define IICDS               0x0CU
#define IICLC               0x10U
#define I2CCON_ACKGEN       (1U << 7)
#define I2CCON_IRPND        (1U << 4)
#define I2CSTAT_NACK        (1U << 0)
#define I2CSTAT_BSY         (1U << 5)
#define I2C_TXRX_ENA        (1U << 4)
#define I2C_START_STOP      (1U << 5)
#define I2C_MODE_MR         (2U << 6)
#define I2C_MODE_MT         (3U << 6)

volatile struct sc03e_audio_diag_state sc03e_audio_diag_info;

static uintptr_t a_pmu_va, a_cmu_va, a_gpio_l_va, a_gpio_r_va;
static uintptr_t a_i2c4_va, a_audss_va, a_i2s0_va, a_gpz_va;
static int a_wm_use_bb;
static volatile uint32_t a_i2c_lock;

static inline uint32_t ard(uintptr_t a)
{
    uint32_t v = *(volatile uint32_t *)a;
    __asm__ volatile("dsb sy" ::: "memory");
    return v;
}

static inline void awr(uintptr_t a, uint32_t v)
{
    *(volatile uint32_t *)a = v;
    __asm__ volatile("dsb sy" ::: "memory");
}

static void a_lock(void)
{
    while (__sync_lock_test_and_set(&a_i2c_lock, 1U))
        __asm__ volatile("yield" ::: "memory");
}

static void a_unlock(void)
{
    __sync_lock_release(&a_i2c_lock);
}

static void a_gpio_out(uintptr_t bank, uint8_t pin, int val)
{
    uint32_t dat = ard(bank + 4U);
    if (val) dat |= (1U << pin);
    else     dat &= ~(1U << pin);
    awr(bank + 4U, dat);
    uint32_t con = ard(bank);
    con = (con & ~(0xFU << (pin * 4U))) | (1U << (pin * 4U));
    awr(bank, con);
}

static void a_gpio_in(uintptr_t bank, uint8_t pin)
{
    uint32_t con = ard(bank);
    con &= ~(0xFU << (pin * 4U));
    awr(bank, con);
}

static int a_gpio_get(uintptr_t bank, uint8_t pin)
{
    return (int)((ard(bank + 4U) >> pin) & 1U);
}

static void a_gpio_pud(uintptr_t bank, uint8_t pin, uint32_t pud)
{
    uint32_t r = ard(bank + 8U);
    r = (r & ~(3U << (pin * 2U))) | ((pud & 3U) << (pin * 2U));
    awr(bank + 8U, r);
}

/* --- Open-drain bit-bang I2C fallback on GPB[0:1] -------------------------- */
struct a_bb_i2c { uintptr_t bank; uint8_t sda; uint8_t scl; };

static void bb_sda(const struct a_bb_i2c *b, int hi)
{
    if (hi) a_gpio_in(b->bank, b->sda);
    else    a_gpio_out(b->bank, b->sda, 0);
}

static void bb_scl(const struct a_bb_i2c *b, int hi)
{
    if (hi) {
        a_gpio_in(b->bank, b->scl);
        for (uint32_t i = 0; i < 200U && !a_gpio_get(b->bank, b->scl); i++)
            IODelay(2);
    } else {
        a_gpio_out(b->bank, b->scl, 0);
    }
}

static void bb_init(const struct a_bb_i2c *b)
{
    a_gpio_pud(b->bank, b->sda, 0U);
    a_gpio_pud(b->bank, b->scl, 0U);
    bb_sda(b, 1);
    bb_scl(b, 1);
    IODelay(5);
}

static void bb_start(const struct a_bb_i2c *b)
{
    bb_sda(b, 1); bb_scl(b, 1); IODelay(4);
    bb_sda(b, 0); IODelay(4);
    bb_scl(b, 0); IODelay(3);
}

static void bb_stop(const struct a_bb_i2c *b)
{
    bb_sda(b, 0); IODelay(3);
    bb_scl(b, 1); IODelay(4);
    bb_sda(b, 1); IODelay(4);
}

static int bb_tx_byte(const struct a_bb_i2c *b, uint8_t v)
{
    for (int i = 7; i >= 0; i--) {
        bb_sda(b, (v >> i) & 1);
        IODelay(2);
        bb_scl(b, 1);
        IODelay(4);
        bb_scl(b, 0);
        IODelay(2);
    }
    bb_sda(b, 1);
    IODelay(2);
    bb_scl(b, 1);
    IODelay(4);
    int nack = a_gpio_get(b->bank, b->sda);
    bb_scl(b, 0);
    IODelay(2);
    return nack ? -1 : 0;
}

static uint8_t bb_rx_byte(const struct a_bb_i2c *b, int ack)
{
    uint8_t v = 0;
    bb_sda(b, 1);
    for (int i = 7; i >= 0; i--) {
        IODelay(2);
        bb_scl(b, 1);
        IODelay(3);
        if (a_gpio_get(b->bank, b->sda))
            v |= (uint8_t)(1U << i);
        IODelay(1);
        bb_scl(b, 0);
        IODelay(2);
    }
    bb_sda(b, ack ? 0 : 1);
    IODelay(2);
    bb_scl(b, 1);
    IODelay(4);
    bb_scl(b, 0);
    bb_sda(b, 1);
    IODelay(2);
    return v;
}

static int bb_write(const struct a_bb_i2c *b, uint8_t addr7, const uint8_t *buf, uint32_t len)
{
    bb_start(b);
    if (bb_tx_byte(b, (uint8_t)(addr7 << 1)) != 0) {
        bb_stop(b);
        return -1;
    }
    for (uint32_t i = 0; i < len; i++) {
        if (bb_tx_byte(b, buf[i]) != 0) {
            bb_stop(b);
            return -1;
        }
    }
    bb_stop(b);
    return 0;
}

/* --- Hardware S3C2440 I2C4 engine ------------------------------------------ */
static void hw_i2c_init(uintptr_t base)
{
    awr(base + IICCON, 0xE1U); /* /512, div=1 -> ~97 kHz, ACKGEN+INTEN */
    awr(base + IICSTAT, 0U);
    awr(base + IICADD, 0x10U);
    awr(base + IICLC, 0x05U);
    awr(base + IICSTAT, I2C_MODE_MT | I2C_TXRX_ENA);
}

static int hw_i2c_wait(uintptr_t base)
{
    for (uint32_t i = 0; i < 2000U; i++) {
        if (ard(base + IICCON) & I2CCON_IRPND)
            return (ard(base + IICSTAT) & I2CSTAT_NACK) ? -2 : 0;
        IODelay(5);
    }
    return -1;
}

static void hw_i2c_stop(uintptr_t base, uint32_t mode)
{
    awr(base + IICSTAT, mode | I2C_TXRX_ENA);
    awr(base + IICCON, ard(base + IICCON) & ~I2CCON_IRPND);
    IODelay(40);
}

static int hw_i2c_wait_idle(uintptr_t base)
{
    for (uint32_t i = 0; i < 2000U; i++) {
        if (!(ard(base + IICSTAT) & I2CSTAT_BSY))
            return 0;
        IODelay(5);
    }
    hw_i2c_init(base);
    return -1;
}

static int hw_i2c_write(uintptr_t base, uint8_t addr7, const uint8_t *buf, uint32_t len)
{
    if (hw_i2c_wait_idle(base) < 0) return -1;
    awr(base + IICCON, ard(base + IICCON) | I2CCON_ACKGEN);
    awr(base + IICDS, (uint32_t)addr7 << 1);
    awr(base + IICSTAT, I2C_MODE_MT | I2C_TXRX_ENA | I2C_START_STOP);
    int r = hw_i2c_wait(base);
    for (uint32_t i = 0; i < len && r == 0; i++) {
        awr(base + IICDS, buf[i]);
        awr(base + IICCON, ard(base + IICCON) & ~I2CCON_IRPND);
        r = hw_i2c_wait(base);
    }
    hw_i2c_stop(base, I2C_MODE_MT);
    return r;
}

static int hw_i2c_read16(uintptr_t base, uint8_t addr7, uint16_t reg16, uint8_t *out, uint32_t len)
{
    if (!len || hw_i2c_wait_idle(base) < 0) return -1;
    awr(base + IICCON, ard(base + IICCON) | I2CCON_ACKGEN);
    awr(base + IICDS, (uint32_t)addr7 << 1);
    awr(base + IICSTAT, I2C_MODE_MT | I2C_TXRX_ENA | I2C_START_STOP);
    int r = hw_i2c_wait(base);
    if (r != 0) { hw_i2c_stop(base, I2C_MODE_MT); return r; }
    awr(base + IICDS, (uint8_t)(reg16 >> 8));
    awr(base + IICCON, ard(base + IICCON) & ~I2CCON_IRPND);
    r = hw_i2c_wait(base);
    if (r != 0) { hw_i2c_stop(base, I2C_MODE_MT); return r; }
    awr(base + IICDS, (uint8_t)(reg16 & 0xFFU));
    awr(base + IICCON, ard(base + IICCON) & ~I2CCON_IRPND);
    r = hw_i2c_wait(base);
    if (r != 0) { hw_i2c_stop(base, I2C_MODE_MT); return r; }
    awr(base + IICDS, ((uint32_t)addr7 << 1) | 1U);
    awr(base + IICSTAT, I2C_MODE_MR | I2C_TXRX_ENA | I2C_START_STOP);
    awr(base + IICCON, ard(base + IICCON) & ~I2CCON_IRPND);
    r = hw_i2c_wait(base);
    if (r != 0) { hw_i2c_stop(base, I2C_MODE_MR); return r; }
    for (uint32_t i = 0; i < len; i++) {
        uint32_t con = ard(base + IICCON) & ~I2CCON_IRPND;
        if (i + 1U == len) con &= ~I2CCON_ACKGEN;
        awr(base + IICCON, con);
        uint32_t w;
        for (w = 0; w < 2000U; w++) {
            if (ard(base + IICCON) & I2CCON_IRPND) break;
            IODelay(5);
        }
        if (w >= 2000U) { hw_i2c_stop(base, I2C_MODE_MR); return -1; }
        out[i] = (uint8_t)ard(base + IICDS);
    }
    hw_i2c_stop(base, I2C_MODE_MR);
    return 0;
}

static int wm1811_read(uint16_t reg, uint16_t *out)
{
    uint8_t b[2] = { 0, 0 };
    int rc = -1;
    a_lock();
    if (a_wm_use_bb) {
        uint8_t sda = (a_wm_use_bb == 2) ? 1U : 0U;
        uint8_t scl = (a_wm_use_bb == 2) ? 0U : 1U;
        struct a_bb_i2c bus = { a_gpio_l_va + 0x040U, sda, scl };
        bb_start(&bus);
        if (bb_tx_byte(&bus, 0x1AU << 1) == 0 &&
            bb_tx_byte(&bus, (uint8_t)(reg >> 8)) == 0 &&
            bb_tx_byte(&bus, (uint8_t)reg) == 0) {
            bb_start(&bus);
            if (bb_tx_byte(&bus, (0x1AU << 1) | 1U) == 0) {
                b[0] = bb_rx_byte(&bus, 1);
                b[1] = bb_rx_byte(&bus, 0);
                *out = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
                rc = 0;
            }
        }
        bb_stop(&bus);
    } else if (a_i2c4_va && hw_i2c_read16(a_i2c4_va, 0x1AU, reg, b, 2U) == 0) {
        *out = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
        rc = 0;
    }
    a_unlock();
    return rc;
}

static int wm1811_write(uint16_t reg, uint16_t val)
{
    uint8_t b[4] = { (uint8_t)(reg >> 8), (uint8_t)reg, (uint8_t)(val >> 8), (uint8_t)val };
    int rc = -1;
    a_lock();
    if (a_wm_use_bb) {
        uint8_t sda = (a_wm_use_bb == 2) ? 1U : 0U;
        uint8_t scl = (a_wm_use_bb == 2) ? 0U : 1U;
        struct a_bb_i2c bus = { a_gpio_l_va + 0x040U, sda, scl };
        rc = bb_write(&bus, 0x1AU, b, 4U);
    } else if (a_i2c4_va) {
        rc = hw_i2c_write(a_i2c4_va, 0x1AU, b, 4U);
    }
    a_unlock();
    return rc;
}

int sc03e_audio_hw_init(void)
{
    if (sc03e_audio_diag_info.initialized)
        return sc03e_audio_diag_info.wm1811_ok ? 0 : -1;

    a_pmu_va    = (uintptr_t)ml_io_map(SC03E_PMU_PA, 0x1000U);
    a_cmu_va    = (uintptr_t)ml_io_map(SC03E_CMU_TOP_PA, 0x1000U);
    a_gpio_l_va = (uintptr_t)ml_io_map(SC03E_GPIO_L_PA, 0x1000U);
    a_gpio_r_va = (uintptr_t)ml_io_map(SC03E_GPIO_R_PA, 0x1000U);
    a_i2c4_va   = (uintptr_t)ml_io_map(SC03E_I2C4_PA, 0x1000U);
    a_audss_va  = (uintptr_t)ml_io_map(SC03E_AUDSS_PA, 0x1000U);
    a_i2s0_va   = (uintptr_t)ml_io_map(SC03E_I2S0_PA, 0x1000U);
    a_gpz_va    = (uintptr_t)ml_io_map(SC03E_GPZ_PA, 0x1000U);

    if (!a_gpio_l_va || !a_i2c4_va || !a_i2s0_va)
        return -1;

    /* 1. Enable WM1811 LDO1ENA (GPJ0[4]=1) and 24 MHz MCLK1 via PMU_DEBUG */
    a_gpio_out(a_gpio_l_va + 0x240U, 4, 1);
    if (a_pmu_va)
        awr(a_pmu_va + 0x0A00U, 0x0900U);

    /* 2. Ungate I2C4 and lock EPLL = 49.152 MHz -> SCLK_AUDIO0 /1 */
    if (a_cmu_va) {
        awr(a_cmu_va + 0x950U, ard(a_cmu_va + 0x950U) | (1U << 10)); /* gate_ip_peril: I2C4 */
        awr(a_cmu_va + 0x210U, ard(a_cmu_va + 0x210U) & ~(1U << 4)); /* MUX_EPLL_SEL -> FINPLL */
        IODelay(20);
        awr(a_cmu_va + 0x010U, 3000U);          /* EPLL_LOCK */
        awr(a_cmu_va + 0x118U, 0x00000080U);    /* EPLL_CON2 */
        awr(a_cmu_va + 0x114U, 9961U);          /* EPLL_CON1 (K) */
        awr(a_cmu_va + 0x110U, (1U << 31) | (49U << 16) | (3U << 8) | 3U);
        for (uint32_t i = 0; i < 10000U && !(ard(a_cmu_va + 0x110U) & (1U << 29)); i++)
            IODelay(1);
        awr(a_cmu_va + 0x210U, ard(a_cmu_va + 0x210U) | (1U << 4));  /* MUX_EPLL_SEL -> EPLL */
        awr(a_cmu_va + 0x23CU, (ard(a_cmu_va + 0x23CU) & ~0xFU) | 6U); /* SRC_MAUDIO = EPLL */
        awr(a_cmu_va + 0x33CU, ard(a_cmu_va + 0x33CU) | 1U);           /* SRC_MASK_MAUDIO */
        awr(a_cmu_va + 0x53CU, ard(a_cmu_va + 0x53CU) & ~0xFU);        /* DIV_MAUDIO = /1 */
    }
    IODelay(25000);

    /* 3. Pinmux GPB[0]=SDA4, GPB[1]=SCL4 (func 3, pull-up) and probe WM1811 @ 0x1A */
    awr(a_gpio_l_va + 0x040U, (ard(a_gpio_l_va + 0x040U) & ~0x000000FFU) | 0x00000033U);
    awr(a_gpio_l_va + 0x048U, (ard(a_gpio_l_va + 0x048U) & ~0x0000000FU) | 0x0000000FU);
    hw_i2c_init(a_i2c4_va);

    uint16_t id = 0;
    a_wm_use_bb = 0;
    if (wm1811_read(0x0000U, &id) != 0 || (id != 0x8994U && id != 0x1811U && id != 0x8958U)) {
        struct a_bb_i2c bus = { a_gpio_l_va + 0x040U, 0, 1 };
        bb_init(&bus);
        a_wm_use_bb = 1;
        id = 0;
        (void)wm1811_read(0x0000U, &id);
    }
    if (id != 0x8994U && id != 0x1811U && id != 0x8958U) {
        struct a_bb_i2c bus = { a_gpio_l_va + 0x040U, 1, 0 };
        bb_init(&bus);
        a_wm_use_bb = 2;
        id = 0;
        (void)wm1811_read(0x0000U, &id);
    }

    sc03e_audio_diag_info.wm1811_id = id;
    sc03e_audio_diag_info.i2c_mode = (uint32_t)a_wm_use_bb;

    if (id == 0x8994U || id == 0x1811U || id == 0x8958U) {
        sc03e_audio_diag_info.wm1811_ok = 1U;
        /* Soft reset -> LDO1/2 -> VMID/BIAS -> FLL1 (12.288 MHz) -> AIF1 Master -> DAC1 -> SPKOUT + HPOUT */
        wm1811_write(0x0000U, 0x0000U);
        IODelay(5000);
        wm1811_write(0x003BU, 0x000DU); /* LDO_1 AVDD1 3.0V */
        wm1811_write(0x003CU, 0x0005U); /* LDO_2 DCVDD 1.05V */
        IODelay(10000);
        wm1811_write(0x0039U, 0x01E4U); /* ANTIPOP2 */
        wm1811_write(0x0001U, 0x0003U); /* PWR_MGMT_1: VMID+BIAS only first */
        IODelay(50000);
        wm1811_write(0x0039U, 0x0040U); /* ANTIPOP2: normal bias + VMID_BUF */
        /* FLL1: 24 MHz / 2 = 12 MHz -> Fvco = 98.304 MHz (N=8, K=0x3126) -> /8 = 12.288 MHz */
        wm1811_write(0x0221U, 0x0700U); /* FLL1_CTRL_2 */
        wm1811_write(0x0222U, 0x3126U); /* FLL1_CTRL_3 */
        wm1811_write(0x0223U, 0x0100U); /* FLL1_CTRL_4 */
        wm1811_write(0x0224U, 0x0008U); /* FLL1_CTRL_5 */
        wm1811_write(0x0220U, 0x0005U); /* FLL1_CTRL_1: FRAC|ENA */
        IODelay(10000);
        wm1811_write(0x0200U, 0x0011U); /* AIF1_CLK_1: SRC=FLL1, ENA */
        wm1811_write(0x0208U, 0x001AU); /* CLOCKING_1 */
        wm1811_write(0x0210U, 0x0083U); /* AIF1_RATE: 48 kHz, 256fs */
        wm1811_write(0x0300U, 0x4010U); /* AIF1_CTRL_1: 16-bit I2S */
        wm1811_write(0x0302U, 0x4000U); /* AIF1_MSTR_SLV: Master */
        wm1811_write(0x0303U, 0x0070U); /* AIF1_BCLK: /8 -> 1.536 MHz */
        wm1811_write(0x0304U, 0x0020U); /* AIF1ADC_LRCLK: 32 BCLKs */
        wm1811_write(0x0305U, 0x0020U); /* AIF1DAC_LRCLK: 32 BCLKs */
        wm1811_write(0x0005U, 0x0303U); /* PWR_MGMT_5: AIF1DAC1L/R + DAC1L/R */
        wm1811_write(0x0003U, 0x0330U); /* PWR_MGMT_3: SPKLVOL/RVOL + MIXOUTL/R */
        wm1811_write(0x0402U, 0x01C0U); /* AIF1_DAC1_L_VOL: 0 dB + VU */
        wm1811_write(0x0403U, 0x01C0U); /* AIF1_DAC1_R_VOL: 0 dB + VU */
        wm1811_write(0x0420U, 0x0000U); /* AIF1_DAC1_FILT: unmute */
        wm1811_write(0x0601U, 0x0001U); /* DAC1_LEFT_MIX */
        wm1811_write(0x0602U, 0x0001U); /* DAC1_RIGHT_MIX */
        wm1811_write(0x0610U, 0x01C0U); /* DAC1_LEFT_VOL */
        wm1811_write(0x0611U, 0x01C0U); /* DAC1_RIGHT_VOL */
        wm1811_write(0x0620U, 0x0002U); /* OVERSAMPLING */
        /* Class-D Speaker path: mix both SPKMIXL and SPKMIXR into SPKOUTL & SPKOUTR
         * (0x0010|0x0008|0x0002|0x0001 = 0x001B) so SC-03E's mono speaker plays full L+R. */
        wm1811_write(0x0036U, 0x0003U); /* SPEAKER_MIXER: DAC1L/R -> SPKMIXL/R */
        wm1811_write(0x0022U, 0x0000U); /* SPKMIXL_ATTEN: 0 dB */
        wm1811_write(0x0023U, 0x0000U); /* SPKMIXR_ATTEN: 0 dB */
        wm1811_write(0x0024U, 0x001BU); /* SPKOUT_MIXERS: L+R -> SPKOUTL & SPKOUTR */
        wm1811_write(0x0025U, 0x0366U); /* CLASSD: SPKOUTL_ENA|SPKOUTR_ENA + +9dB boost L+R */
        /* Headphone path */
        wm1811_write(0x002DU, 0x0001U); /* OUTPUT_MIX1 */
        wm1811_write(0x002EU, 0x0001U); /* OUTPUT_MIX2 */
        wm1811_write(0x004CU, 0x9F25U); /* CHARGE_PUMP_1 */
        wm1811_write(0x0054U, 0x0033U); /* DC_SERVO_1 */
        /* Enable SPKOUTL/R + HPOUT1L/R after clocks/VMID are stable */
        wm1811_write(0x0001U, 0x3303U);
        IODelay(15000);
        wm1811_write(0x0060U, 0x00EEU); /* ANALOGUE_HP_1 */
    }

    /* 4. Headphone jack detect GPX3[0] (active-low) */
    if (a_gpio_r_va) {
        a_gpio_in(a_gpio_r_va + 0xC60U, 0);
        a_gpio_pud(a_gpio_r_va + 0xC60U, 0, 3U);
        sc03e_audio_diag_info.hp_jack = (uint32_t)(!a_gpio_get(a_gpio_r_va + 0xC60U, 0));
    }

    if (sc03e_audio_diag_info.wm1811_ok)
        (void)sc03e_audio_set_volume(80U);

    /* 5. AUDSS + GPZ[0..4] + Exynos I2S0 (Slave to WM1811 AIF1 Master) */
    if (a_audss_va) {
        awr(a_audss_va + 0x00U, 0x00000001U);             /* MOUT_AUDSS = EPLL */
        awr(a_audss_va + 0x04U, (3U << 8) | (3U << 4));   /* BUS=/4, I2S=/4 -> 12.288 MHz */
        awr(a_audss_va + 0x08U, ard(a_audss_va + 0x08U) | 0x3FU);
    }
    if (a_gpz_va) {
        awr(a_gpz_va + 0x00U, (ard(a_gpz_va + 0x00U) & ~0x000FFFFFU) | 0x00022222U);
    }
    if (a_i2s0_va) {
        awr(a_i2s0_va + 0x00U, (1U << 31) | (1U << 4));   /* CON_RESET=1, TXCH_PAUSE */
        awr(a_i2s0_va + 0x04U, (3U << 30) | (1U << 12) | (1U << 11)); /* SLAVE, CDCLK_IN, 16-bit I2S */
        awr(a_i2s0_va + 0x14U, 0U);                       /* I2SPSR */
        awr(a_i2s0_va + 0x08U, (1U << 15));               /* FIC_TXFLUSH */
        awr(a_i2s0_va + 0x08U, 0U);
        sc03e_audio_diag_info.i2s0_ok = 1U;
    }

    sc03e_audio_diag_info.initialized = 1U;
    return sc03e_audio_diag_info.wm1811_ok ? 0 : -1;
}

int sc03e_audio_set_volume(uint8_t vol_0_100)
{
    if (!sc03e_audio_diag_info.wm1811_ok)
        return -1;
    if (vol_0_100 > 100U) vol_0_100 = 100U;
    sc03e_audio_diag_info.volume = vol_0_100;
    int hp = a_gpio_r_va ? !a_gpio_get(a_gpio_r_va + 0xC60U, 0) : 0;
    sc03e_audio_diag_info.hp_jack = (uint32_t)hp;
    uint16_t gain = (vol_0_100 == 0U) ? 0U : (uint16_t)(((uint32_t)vol_0_100 * 63U + 50U) / 100U);
    if (gain > 63U) gain = 63U;
    uint16_t spk_v = (vol_0_100 && !hp) ? (uint16_t)(0x0100U | 0x0040U | gain) : 0x0100U;
    uint16_t hp_v  = (vol_0_100 && hp)  ? (uint16_t)(0x0100U | 0x0040U | gain) : 0x0100U;
    wm1811_write(0x0026U, spk_v); /* SPEAKER_VOLUME_LEFT */
    wm1811_write(0x0027U, spk_v); /* SPEAKER_VOLUME_RIGHT */
    wm1811_write(0x001CU, hp_v);  /* LEFT_OUTPUT_VOLUME */
    wm1811_write(0x001DU, hp_v);  /* RIGHT_OUTPUT_VOLUME */
    return 0;
}

void sc03e_i2s0_set_active(int active)
{
    if (!sc03e_audio_diag_info.i2s0_ok || !a_i2s0_va)
        return;
    if (active) {
        awr(a_i2s0_va + 0x08U, (1U << 15));
        awr(a_i2s0_va + 0x08U, 0U);
        awr(a_i2s0_va + 0x00U, (1U << 31) | 1U); /* CON_RESET=1 | CON_ACTIVE */
    } else {
        awr(a_i2s0_va + 0x00U, (1U << 31) | (1U << 4)); /* CON_RESET=1 | TXCH_PAUSE */
    }
}

uint32_t sc03e_i2s0_push_frames(const uint32_t *frames, uint32_t count)
{
    if (!sc03e_audio_diag_info.i2s0_ok || !a_i2s0_va || !frames)
        return 0U;
    if ((ard(a_i2s0_va + 0x00U) & ((1U << 31) | 1U)) != ((1U << 31) | 1U))
        awr(a_i2s0_va + 0x00U, (1U << 31) | 1U);
    uint32_t pushed = 0U;
    while (pushed < count && !(ard(a_i2s0_va + 0x00U) & (1U << 8))) {
        awr(a_i2s0_va + 0x10U, frames[pushed++]);
    }
    if (pushed)
        sc03e_audio_diag_info.frames_tx += pushed;
    return pushed;
}

uint32_t sc03e_i2s0_tx_count(void)
{
    if (!sc03e_audio_diag_info.i2s0_ok || !a_i2s0_va)
        return 0U;
    uint32_t c = ard(a_i2s0_va + 0x08U) & 0x7FU;
    return (c > 64U) ? 64U : c;
}

/* Short diagnostic sine-wave chime (safe bounded loop, <= 300 ms) */
int sc03e_audio_beep(uint16_t hz, uint16_t ms)
{
    static const int16_t sin32[32] = {
           0,  1951,  3827,  5556,  7071,  8315,  9239,  9808,
       10000,  9808,  9239,  8315,  7071,  5556,  3827,  1951,
           0, -1951, -3827, -5556, -7071, -8315, -9239, -9808,
      -10000, -9808, -9239, -8315, -7071, -5556, -3827, -1951
    };
    if (!sc03e_audio_diag_info.wm1811_ok || !sc03e_audio_diag_info.i2s0_ok)
        return -1;
    if (hz < 100U) hz = 440U;
    if (ms > 300U) ms = 300U;
    uint32_t total = ((uint32_t)ms * 48U);
    uint32_t phase = 0U;
    uint32_t step = ((uint32_t)hz << 16) / 48000U;
    (void)sc03e_audio_set_volume(sc03e_audio_diag_info.volume ? (uint8_t)sc03e_audio_diag_info.volume : 75U);
    sc03e_i2s0_set_active(1);
    uint32_t sent = 0U, spins = 0U;
    while (sent < total && spins < 200000U) {
        if (!(ard(a_i2s0_va + 0x00U) & (1U << 8))) {
            int16_t s = sin32[(phase >> 11) & 31U];
            uint32_t w = ((uint32_t)(uint16_t)s) | (((uint32_t)(uint16_t)s) << 16);
            awr(a_i2s0_va + 0x10U, w);
            phase += step;
            sent++;
        } else {
            IODelay(5);
            spins++;
        }
    }
    sc03e_i2s0_diag_pause:
    if (!sc03e_audio_diag_info.running)
        sc03e_i2s0_set_active(0);
    (void)&&sc03e_i2s0_diag_pause;
    sc03e_audio_diag_info.frames_tx += sent;
    return (sent >= total / 2U) ? 0 : -2;
}

unsigned sc03e_audio_format_diag(char *out, unsigned cap)
{
    if (!out || !cap) return 0U;
    uint16_t spk_rb = 0U;
    if (sc03e_audio_diag_info.wm1811_ok)
        (void)wm1811_read(0x0026U, &spk_rb);
    int n = snprintf(out, cap,
        "SC03E AUDIO init=%u wm1811=%u id=0x%04x i2c=%u i2s0=%u vol=%u spk=0x%04x hp=%u run=%u cli=%u starts=%u ctrls=%u multi=%u last=%u/%u sel=%u tx=%u fifo=%u h=%u/%u,%u/%u,%u/%u,%u/%u\n",
        (unsigned)sc03e_audio_diag_info.initialized,
        (unsigned)sc03e_audio_diag_info.wm1811_ok,
        (unsigned)sc03e_audio_diag_info.wm1811_id,
        (unsigned)sc03e_audio_diag_info.i2c_mode,
        (unsigned)sc03e_audio_diag_info.i2s0_ok,
        (unsigned)sc03e_audio_diag_info.volume,
        (unsigned)spk_rb,
        (unsigned)sc03e_audio_diag_info.hp_jack,
        (unsigned)sc03e_audio_diag_info.running,
        (unsigned)sc03e_audio_diag_info.clients,
        (unsigned)sc03e_audio_diag_info.start_cnt,
        (unsigned)sc03e_audio_diag_info.ctrl_sets,
        (unsigned)sc03e_audio_diag_info.multi_sets,
        (unsigned)sc03e_audio_diag_info.last_cid,
        (unsigned)sc03e_audio_diag_info.last_val,
        (unsigned)sc03e_audio_diag_info.last_sel,
        (unsigned)sc03e_audio_diag_info.frames_tx,
        (unsigned)sc03e_i2s0_tx_count(),
        (unsigned)(sc03e_audio_diag_info.hist[0] >> 16), (unsigned)(sc03e_audio_diag_info.hist[0] & 0xFFFFU),
        (unsigned)(sc03e_audio_diag_info.hist[1] >> 16), (unsigned)(sc03e_audio_diag_info.hist[1] & 0xFFFFU),
        (unsigned)(sc03e_audio_diag_info.hist[2] >> 16), (unsigned)(sc03e_audio_diag_info.hist[2] & 0xFFFFU),
        (unsigned)(sc03e_audio_diag_info.hist[3] >> 16), (unsigned)(sc03e_audio_diag_info.hist[3] & 0xFFFFU));
    if (n < 0) return 0U;
    return ((unsigned)n >= cap) ? (cap - 1U) : (unsigned)n;
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
