/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Broadcom BCM4334 Bluetooth UART0 H4 driver for Samsung Galaxy S III alpha
 * (SC-03E, Exynos 4412 UART0 @ 0x13800000, BT_EN=GPL0[6], BT_WAKE=GPX3[1]).
 *
 * Downloads Murata BCM4334 patchram (/usr/share/firmware/sc03e/bcm4334_murata.hcd)
 * from rootfs and exposes /dev/uart.bluetooth, /dev/cu.bluetooth, /dev/btwake,
 * /dev/btreset, and /dev/btpoweroff for iOS 7.1.2 BTServer / BlueTool.
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include "sc03e_bt.h"
#include "sc03e_wifi.h"

#include <stdint.h>
#include <string.h>
#include <libkern/libkern.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <sys/param.h>
#include <sys/errno.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/uio.h>
#include <sys/conf.h>
#include <sys/termios.h>
#include <sys/ioctl.h>
#include <sys/filio.h>
#include <sys/ttycom.h>
#include <sys/select.h>
#include <sys/proc.h>
#include <sys/kern_control.h>
#include <sys/kpi_mbuf.h>
#include <miscfs/devfs/devfs.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void IODelay(unsigned microseconds);
extern void IOSleep(unsigned milliseconds);
extern kern_return_t kernel_thread_start(thread_continue_t continuation,
    void *parameter, thread_t *new_thread);
extern void kprintf(const char *fmt, ...);
extern int tsleep(void *chan, int pri, const char *wmesg, int timo);
extern void wakeup(void *chan);

#define SC03E_PMU_PA        0x10020000U
#define SC03E_CMU_TOP_PA    0x1003C000U
#define SC03E_CMU_DMC_PA    0x10040000U
#define SC03E_GPIO_R_PA     0x11000000U
#define SC03E_GPIO_L_PA     0x11400000U
#define SC03E_UART0_PA      0x13800000U

#define ULCON               0x00U
#define UCON                0x04U
#define UFCON               0x08U
#define UMCON               0x0CU
#define UTRSTAT             0x10U
#define UFSTAT              0x18U
#define UMSTAT              0x1CU
#define UTXH                0x20U
#define URXH                0x24U
#define UBRDIV              0x28U
#define UFRACVAL            0x2CU
#define UINTP               0x30U
#define UINTM               0x38U

#define BT_HCD_PATH         "/usr/share/firmware/sc03e/bcm4334_murata.hcd"
#define BT_IOSSIOSPEED      0x80045402UL /* _IOW('T', 2, speed_t) */

volatile struct sc03e_bt_status sc03e_bt_st;
volatile uint8_t sc03e_pmic_clk32_rb;
volatile uint8_t sc03e_pmic_diag[8];
volatile uint8_t sc03e_pmic_ldos[26];
volatile uint32_t sc03e_bt_first_probe_done;

static uintptr_t b_pmu, b_cmu, b_cmu_dmc, b_gpio_l, b_gpio_r, b_uart0;
static uint32_t  b_uart_clk_hz = 220000000U;
static int       b_started;
static volatile uint32_t b_reprobe_req;
static int       b_dev_major = -1;
static struct termios b_termios;
static struct selinfo b_selinfo;
static volatile uint32_t b_open_users;
static volatile uint32_t b_ring_lock;
static kern_ctl_ref b_ctl_ref;
static volatile uint32_t b_ctl_connected;
static volatile uint32_t b_ctl_unit;
static volatile uint32_t b_ctl_tx_bytes, b_ctl_rx_bytes, b_ctl_enq_err;
static volatile uint32_t b_dev_tx_bytes, b_dev_rx_bytes;
static volatile uint32_t b_last_ctl_opt, b_last_ctl_baud;
static volatile uint8_t  b_ctl_first_tx[4];
static volatile uint32_t b_ctl_first_n;
static volatile int32_t  b_ctl_reg_err;
static volatile uint32_t b_scan_req;
static volatile uint32_t b_scan_state; /* 0=idle 1=running 2=done 3=busy 4=err */
static volatile uint32_t b_scan_cnt;
static volatile int32_t  b_scan_err;
static volatile uint32_t b_scan_evts;
struct bt_scan_dev {
    uint8_t bdaddr[6];
    int8_t  rssi;
    uint8_t got_name;
    char    name[32];
};
static struct bt_scan_dev b_scan_devs[8];

#define BT_RX_RING_SZ 8192U
#define BT_RX_RING_MASK (BT_RX_RING_SZ - 1U)
static uint8_t  b_rx_ring[BT_RX_RING_SZ];
static volatile uint32_t b_rx_head, b_rx_tail;
static uint8_t  b_hcd_buf[4096];

static inline uint32_t brd(uintptr_t a)
{
    uint32_t v = *(volatile uint32_t *)a;
    __asm__ volatile("dsb sy" ::: "memory");
    return v;
}

static inline void bwr(uintptr_t a, uint32_t v)
{
    *(volatile uint32_t *)a = v;
    __asm__ volatile("dsb sy" ::: "memory");
}

static void b_lock(void)
{
    while (__sync_lock_test_and_set(&b_ring_lock, 1U))
        __asm__ volatile("yield" ::: "memory");
}

static void b_unlock(void) { __sync_lock_release(&b_ring_lock); }

static void b_gpio_out(uintptr_t bank, uint8_t pin, int val)
{
    uint32_t dat = brd(bank + 4U);
    if (val) dat |= (1U << pin);
    else     dat &= ~(1U << pin);
    bwr(bank + 4U, dat);
    uint32_t con = brd(bank);
    con = (con & ~(0xFU << (pin * 4U))) | (1U << (pin * 4U));
    bwr(bank, con);
}

static void bt_uart_set_baud(uint32_t baud)
{
    if (!b_uart0 || !baud) return;
    uint32_t div16 = (b_uart_clk_hz + (baud / 2U)) / baud;
    if (div16 < 16U) div16 = 16U;
    uint32_t ubr = (div16 / 16U) - 1U;
    uint32_t ufr = div16 & 0x0FU;
    bwr(b_uart0 + UBRDIV, ubr);
    bwr(b_uart0 + UFRACVAL, ufr);
    sc03e_bt_st.baud = baud;
}

static uint32_t bt_read_mpll_hz(void)
{
    uint32_t hz = 800000000U;
    if (b_cmu_dmc) {
        uint32_t pll = brd(b_cmu_dmc + 0x108U); /* MPLL_CON0 */
        unsigned m = (pll >> 16) & 1023U;
        unsigned p = (pll >> 8) & 63U;
        unsigned s = pll & 7U;
        if ((pll & 0xA0000000U) == 0xA0000000U && m && p) {
            uint64_t calc = (24000000ULL * (uint64_t)m) / ((uint64_t)p << s);
            if (calc >= 200000000ULL && calc <= 1600000000ULL)
                hz = (uint32_t)calc;
        }
    }
    sc03e_bt_st.mpll_mhz = (hz + 500000U) / 1000000U;
    return hz;
}

static void bt_uart_select_clock(int use_mpll)
{
    if (!b_cmu) return;
    /* Snapshot initial S-Boot CMU/PMU gates before ungating */
    sc03e_bt_st.m310      = brd(b_cmu + 0x310U);
    sc03e_bt_st.g850      = brd(b_cmu + 0x850U);
    sc03e_bt_st.g970      = brd(b_cmu + 0x970U);
    sc03e_bt_st.src_dmc   = b_cmu_dmc ? brd(b_cmu_dmc + 0x200U) : 0U;
    sc03e_bt_st.pret_uart = b_pmu ? brd(b_pmu + 0x3120U) : 0U;

    /* Match exact live SC-03E Stock Android CMU_TOP / PMU gate registers:
     *   MASK_TOP (0x310)        |= 1
     *   GATE_SCLK_PERIL (0x850) |= 0x1F  (Android = 0xFFFFFFFF)
     *   GATE_BLOCK (0x970)      |= 0x1FF (Android = 0xFFFFFFFF)
     *   PAD_RET_UART (0x3120)    = 1     (release UART pad retention if latched) */
    if ((sc03e_bt_st.m310 & 1U) == 0U)
        bwr(b_cmu + 0x310U, sc03e_bt_st.m310 | 1U);
    if ((sc03e_bt_st.g850 & 0x0000001FU) != 0x0000001FU)
        bwr(b_cmu + 0x850U, sc03e_bt_st.g850 | 0x0000001FU);
    if ((sc03e_bt_st.g970 & 0x000001FFU) != 0x000001FFU)
        bwr(b_cmu + 0x970U, sc03e_bt_st.g970 | 0x000001FFU);
    if (b_pmu && (brd(b_pmu + 0x3120U) & 1U) == 0U) {
        bwr(b_pmu + 0x3128U, 0x10000000U); /* PAD_RET_UART_OPTION: initiate release */
        bwr(b_pmu + 0x3120U, 1U);
    }

    if (use_mpll) {
        /* Exact live SC-03E Android CMU values:
         *   SRC_TOP1    = |= 0x00011000 (MPLL_USER_T + ACLK_200_SUB)
         *   SRC_PERIL0  = UART0_SEL=6 (SCLK_MPLL_USER_T)
         *   MASK_PERIL0 = |= 1 (UART0 unmasked)
         *   DIV_PERIL0  = UART0_RATIO=3 (/4 -> 880 MHz / 4 = 220.000 MHz!)
         *   GATE_PERIL  = |= 1 (UART0 PCLK pass) */
        uint32_t mpll_hz = bt_read_mpll_hz();
        bwr(b_cmu + 0x214U, brd(b_cmu + 0x214U) | 0x00011000U);
        bwr(b_cmu + 0x250U, (brd(b_cmu + 0x250U) & ~0xFU) | 6U);
        bwr(b_cmu + 0x350U, brd(b_cmu + 0x350U) | 1U);
        bwr(b_cmu + 0x550U, (brd(b_cmu + 0x550U) & ~0xFU) | 3U);
        b_uart_clk_hz = mpll_hz / 4U;
        sc03e_bt_st.clk_mode = 1U;
    } else {
        /* SCLK_UART0 = XUSBXTI (24.000 MHz) */
        bwr(b_cmu + 0x250U, (brd(b_cmu + 0x250U) & ~0xFU) | 1U);
        bwr(b_cmu + 0x350U, brd(b_cmu + 0x350U) | 1U);
        bwr(b_cmu + 0x550U, (brd(b_cmu + 0x550U) & ~0xFU) | 0U);
        b_uart_clk_hz = 24000000U;
        sc03e_bt_st.clk_mode = 0U;
    }
    bwr(b_cmu + 0x950U, brd(b_cmu + 0x950U) | 1U);
    IODelay(200);
    sc03e_bt_st.cmu_src  = brd(b_cmu + 0x250U);
    sc03e_bt_st.cmu_div  = brd(b_cmu + 0x550U);
    sc03e_bt_st.cmu_gate = brd(b_cmu + 0x950U);
}

static void bt_uart_init_115200(uint32_t ucon_val)
{
    if (!b_uart0) return;
    /* Never touch UART2 (0x13820000) which is clock-gated off under stock S-Boot.
     * Exact live SC-03E Android UART0 registers: ULCON=0x3, UCON=0x3C5, UFCON=0x111, UMCON=0x10 */
    bwr(b_uart0 + UINTM, 0x0FU); /* mask all UART0 IRQs */
    bwr(b_uart0 + ULCON, 0x03U); /* 8N1 */
    bwr(b_uart0 + UCON,  ucon_val); /* Stock Android UCON=0x03C5 */
    bwr(b_uart0 + UFCON, 0x117U); /* FIFO enable + TX/RX FIFO reset */
    IODelay(100);
    bwr(b_uart0 + UFCON, 0x111U); /* Stock Android UFCON=0x111 */
    bwr(b_uart0 + UMCON, 0x10U);  /* Stock Android UMCON=0x10 (AFC enabled, RTS active low) */
    bt_uart_set_baud(115200U);
    bwr(b_uart0 + UINTP, 0x0FU); /* clear pending */
    IODelay(1000);
}

static inline int bt_uart_rx_avail(void)
{
    return ((brd(b_uart0 + UFSTAT) & 0x1FFU) != 0U) ||
           ((brd(b_uart0 + UTRSTAT) & 1U) != 0U);
}

static void bt_uart_drain_rx(void)
{
    for (uint32_t d = 0; d < 256U && bt_uart_rx_avail(); d++)
        (void)(*(volatile uint8_t *)(b_uart0 + URXH));
}

static int bt_uart_tx_byte(uint8_t c)
{
    for (uint32_t w = 0; w < 4000U; w++) {
        if (!(brd(b_uart0 + UFSTAT) & (1U << 24))) {
            *(volatile uint8_t *)(b_uart0 + UTXH) = c;
            __asm__ volatile("dsb sy" ::: "memory");
            sc03e_bt_st.tx_bytes++;
            return 0;
        }
        IODelay(5);
    }
    return -1;
}

static int bt_uart_rx_byte(uint8_t *out, uint32_t timeout_ms)
{
    uint32_t loops = timeout_ms * 100U;
    for (uint32_t t = 0; t < loops; t++) {
        if (bt_uart_rx_avail()) {
            *out = *(volatile uint8_t *)(b_uart0 + URXH);
            __asm__ volatile("dsb sy" ::: "memory");
            sc03e_bt_st.rx_bytes++;
            return 0;
        }
        IODelay(10);
    }
    return -1;
}

static int bt_uart_loopback_test(void)
{
    bt_uart_init_115200(0x03E5U); /* UCON=0x3C5 | bit 5 (internal loopback) */
    bwr(b_uart0 + UMCON, 0x01U);  /* Disable AFC in loopback so CTS_N=HIGH never stalls TX! */
    bt_uart_drain_rx();
    uint64_t t0 = mach_absolute_time();
    *(volatile uint8_t *)(b_uart0 + UTXH) = 0xA5U;
    __asm__ volatile("dsb sy" ::: "memory");
    uint8_t got = 0;
    int ok = 0;
    for (uint32_t w = 0; w < 1000U; w++) {
        if (bt_uart_rx_avail()) {
            got = *(volatile uint8_t *)(b_uart0 + URXH);
            __asm__ volatile("dsb sy" ::: "memory");
            ok = (got == 0xA5U) ? 1 : 2;
            break;
        }
        IODelay(5);
    }
    sc03e_bt_st.lb_us   = (uint32_t)((mach_absolute_time() - t0) / 1000ULL);
    sc03e_bt_st.lb_ok   = (uint32_t)ok;
    sc03e_bt_st.lb_rx   = (uint32_t)got;
    sc03e_bt_st.lb_utr  = brd(b_uart0 + UTRSTAT);
    sc03e_bt_st.lb_ufst = brd(b_uart0 + UFSTAT);
    bt_uart_init_115200(0x03C5U); /* restore normal non-loopback mode */
    return ok == 1 ? 0 : -1;
}

/* Send an HCI command (H4 type 0x01 + opcode_lo + opcode_hi + plen + payload) and wait for Command Complete (0x04 0x0E) */
static int bt_hci_cmd(uint16_t opcode, const uint8_t *params, uint8_t plen,
                      uint8_t *evt_out, uint32_t evt_cap, uint32_t *evt_len)
{
    uint64_t t0 = mach_absolute_time();
    if (bt_uart_tx_byte(0x01U) != 0) return -1;
    if (bt_uart_tx_byte((uint8_t)(opcode & 0xFFU)) != 0) return -1;
    if (bt_uart_tx_byte((uint8_t)(opcode >> 8)) != 0) return -1;
    if (bt_uart_tx_byte(plen) != 0) return -1;
    for (uint8_t i = 0; i < plen; i++)
        if (bt_uart_tx_byte(params[i]) != 0) return -1;
    if (opcode == 0x0C03U && sc03e_bt_st.tx_us == 0U) {
        sc03e_bt_st.tx_umcon = brd(b_uart0 + UMCON);
        sc03e_bt_st.tx_utr0  = brd(b_uart0 + UTRSTAT);
        sc03e_bt_st.tx_ufst0 = brd(b_uart0 + UFSTAT);
        sc03e_bt_st.tx_umst0 = brd(b_uart0 + UMSTAT);
        for (uint32_t tw = 0; tw < 2000U && !(brd(b_uart0 + UTRSTAT) & 4U); tw++)
            IODelay(5);
        sc03e_bt_st.tx_utr1  = brd(b_uart0 + UTRSTAT);
        sc03e_bt_st.tx_ufst1 = brd(b_uart0 + UFSTAT);
        sc03e_bt_st.tx_umst1 = brd(b_uart0 + UMSTAT);
        sc03e_bt_st.tx_us = (uint32_t)((mach_absolute_time() - t0) / 1000ULL);
    }

    uint8_t b = 0;
    for (int tries = 0; tries < 8; tries++) {
        if (bt_uart_rx_byte(&b, 120U) != 0) return -2;
        if (b != 0x04U) continue;
        uint8_t ev = 0, elen = 0;
        if (bt_uart_rx_byte(&ev, 50U) != 0) return -3;
        if (bt_uart_rx_byte(&elen, 50U) != 0) return -4;
        uint8_t body[260];
        for (uint32_t i = 0; i < elen; i++) {
            if (bt_uart_rx_byte(&body[i], 50U) != 0) return -5;
        }
        if (ev == 0x0EU && elen >= 4U) {
            uint16_t rop = (uint16_t)body[1] | ((uint16_t)body[2] << 8);
            if (rop == opcode) {
                if (evt_out && evt_cap) {
                    uint32_t cpy = elen < evt_cap ? elen : evt_cap;
                    memcpy(evt_out, body, cpy);
                    if (evt_len) *evt_len = cpy;
                }
                return (body[3] == 0U) ? 0 : -(int)body[3] - 10;
            }
        }
    }
    return -6;
}

static void bt_snapshot_hw(void)
{
    if (!b_uart0 || !b_gpio_l || !b_gpio_r) return;
    sc03e_bt_st.utrstat  = brd(b_uart0 + UTRSTAT);
    sc03e_bt_st.ufstat   = brd(b_uart0 + UFSTAT);
    sc03e_bt_st.umstat   = brd(b_uart0 + UMSTAT);
    sc03e_bt_st.gpa0_con = brd(b_gpio_l + 0x000U);
    sc03e_bt_st.gpl0_con = brd(b_gpio_r + 0x0C0U);
    sc03e_bt_st.gpl0_dat = brd(b_gpio_r + 0x0C4U);
    sc03e_bt_st.gpx3_dat = brd(b_gpio_r + 0xC64U);
    sc03e_bt_st.gpx2_dat = brd(b_gpio_r + 0xC44U);
    sc03e_bt_st.gpa0_pud = brd(b_gpio_l + 0x008U);
    sc03e_bt_st.gpl0_pud = brd(b_gpio_r + 0x0C8U);
    sc03e_bt_st.gpx2_pud = brd(b_gpio_r + 0xC48U);
    sc03e_bt_st.gpx3_pud = brd(b_gpio_r + 0xC68U);
}

static void bt_power_reset(int wake_hi)
{
    if (!b_gpio_l || !b_gpio_r) return;
    /* Match stock SC-03E Android bt_rfkill_set_block + PUDs:
     * GPA0[0..3]=func2, PUD=0 (pins 4..7 pull-down=0x5500);
     * GPL0[6] (BT_EN) PUD=0; GPX2[6] (BT_HOST_WAKE) input;
     * GPX3[1] (BT_WAKE) = wake_hi (0 matches stock Android rfkill power-on!). */
    bwr(b_gpio_l + 0x000U, (brd(b_gpio_l + 0x000U) & ~0x0000FFFFU) | 0x00002222U);
    bwr(b_gpio_l + 0x008U, (brd(b_gpio_l + 0x008U) & ~0x0000FFFFU) | 0x00005500U);
    bwr(b_gpio_r + 0x0C8U, (brd(b_gpio_r + 0x0C8U) & ~(3U << 12)));
    bwr(b_gpio_r + 0xC40U, brd(b_gpio_r + 0xC40U) & ~(0xFU << 24));
    bwr(b_gpio_r + 0xC48U, brd(b_gpio_r + 0xC48U) & ~(3U << 12));
    b_gpio_out(b_gpio_r + 0x0C0U, 6, 0); /* BT_EN = GPL0[6] low */
    b_gpio_out(b_gpio_r + 0xC60U, 1, 0); /* BT_WAKE = GPX3[1] low */
    bt_uart_init_115200(0x03C5U); /* Exact stock Android UCON=0x03C5 @ 220 MHz */
    IOSleep(80);
    sc03e_bt_st.gpa0_off = brd(b_gpio_l + 0x004U);
    if (wake_hi) b_gpio_out(b_gpio_r + 0xC60U, 1, 1);
    b_gpio_out(b_gpio_r + 0x0C0U, 6, 1); /* BT_EN = GPL0[6] high */
    IOSleep(220);
    sc03e_bt_st.gpa0_on  = brd(b_gpio_l + 0x004U);
    sc03e_bt_st.uerstat  = brd(b_uart0 + 0x14U);
    bt_uart_drain_rx();
    bt_snapshot_hw();
}

static int bt_load_hcd_patchram(void);

static int bt_probe_and_init_chip(void)
{
    uint8_t ev[32]; uint32_t el = 0;
    int rc = -1;
    sc03e_bt_st.tx_us = 0U;

    /* Select exact stock Android SCLK_UART0 = MPLL/4 (220 MHz), UCON=0x3C5, UFCON=0x111.
     * Power on with BT_WAKE=0 (matching stock rfkill0=1), snapshot, then assert BT_WAKE=1
     * (matching stock com.android.bluetooth TX) and try AFC (0x10) + manual RTS (0x01). */
    bt_uart_select_clock(1);
    if (bt_uart_loopback_test() != 0) {
        bt_uart_select_clock(0); /* fallback: XUSBXTI 24 MHz */
        (void)bt_uart_loopback_test();
    }
    bt_power_reset(0);
    sc03e_bt_st.w0_umstat = brd(b_uart0 + UMSTAT);
    sc03e_bt_st.w0_gpx2   = brd(b_gpio_r + 0xC44U);

    for (int wake = 1; wake >= 0 && rc != 0; wake--) {
        b_gpio_out(b_gpio_r + 0xC60U, 1, wake);
        IOSleep(40);
        for (int tries = 0; tries < 2 && rc != 0; tries++) {
            bwr(b_uart0 + UMCON, tries ? 0x10U : 0x01U);
            IODelay(200);
            rc = bt_hci_cmd(0x0C03U /* HCI_Reset */, NULL, 0, ev, sizeof(ev), &el);
            if (rc == 0) break;
            IOSleep(80);
            bt_uart_drain_rx();
        }
    }
    /* Second reset attempt: match Stock 0x704c4 — hold GPA0[3] (RTS_N) as GPIO LOW
     * during BT_EN rising edge with BT_WAKE=1, then switch back to func2. */
    if (rc != 0) {
        b_gpio_out(b_gpio_r + 0x0C0U, 6, 0);
        b_gpio_out(b_gpio_l + 0x000U, 3, 0); /* GPA0[3] RTS_N LOW as GPIO */
        b_gpio_out(b_gpio_r + 0xC60U, 1, 1); /* BT_WAKE HIGH */
        IOSleep(100);
        b_gpio_out(b_gpio_r + 0x0C0U, 6, 1); /* BT_EN HIGH */
        IOSleep(250);
        bwr(b_gpio_l + 0x000U, (brd(b_gpio_l + 0x000U) & ~0x0000FFFFU) | 0x00002222U);
        bwr(b_uart0 + UCON, 0x0005U); /* pure polled TX/RX */
        bwr(b_uart0 + UMCON, 0x01U);  /* assert RTS_N LOW, AFC off */
        IOSleep(30);
        bt_uart_drain_rx();
        rc = bt_hci_cmd(0x0C03U, NULL, 0, ev, sizeof(ev), &el);
        bwr(b_uart0 + UCON, 0x03C5U);
    }
    if (rc != 0) {
        b_gpio_out(b_gpio_r + 0xC60U, 1, 0);
        bwr(b_uart0 + UMCON, 0x01U);
    }
    bt_snapshot_hw();

    if (rc == 0) {
        sc03e_bt_st.hci_ok = 1U;
        sc03e_bt_st.last_err = 0;
        sc03e_bt_st.stage = 2U;
        if (bt_hci_cmd(0x1001U /* Read_Local_Version */, NULL, 0, ev, sizeof(ev), &el) == 0 && el >= 12U) {
            sc03e_bt_st.hci_ver      = ev[4];
            sc03e_bt_st.manufacturer = (uint16_t)ev[8] | ((uint16_t)ev[9] << 8);
            sc03e_bt_st.lmp_subver   = (uint16_t)ev[10] | ((uint16_t)ev[11] << 8);
        }
        int hrc = bt_load_hcd_patchram();
        if (hrc == 0) sc03e_bt_st.stage = 3U;
        else sc03e_bt_st.last_err = hrc;
        if (bt_hci_cmd(0x1009U /* Read_BD_ADDR */, NULL, 0, ev, sizeof(ev), &el) == 0 && el >= 10U) {
            for (int i = 0; i < 6; i++) sc03e_bt_st.bdaddr[i] = ev[9 - i];
        }
        bt_snapshot_hw();
    } else {
        sc03e_bt_st.last_err = rc;
    }
    return rc;
}

static int bt_load_hcd_patchram(void)
{
    vfs_context_t ctx = vfs_context_current();
    vnode_t vp = NULL;
    if (vnode_open(BT_HCD_PATH, FREAD, 0, 0, &vp, ctx) != 0 || !vp)
        return -1;

    /* Broadcom Download_Minidriver (0xFC2E) */
    uint8_t ev[32]; uint32_t el = 0;
    if (bt_hci_cmd(0xFC2EU, NULL, 0, ev, sizeof(ev), &el) != 0) {
        (void)vnode_close(vp, FREAD, ctx);
        return -2;
    }
    IOSleep(50);

    off_t foff = 0;
    uint32_t cmds = 0;
    int rc = 0;
    uint32_t avail = 0, pos = 0;
    int eof = 0;

    for (;;) {
        if (avail - pos < 260U && !eof) {
            if (pos && avail > pos)
                memmove(b_hcd_buf, b_hcd_buf + pos, avail - pos);
            avail -= pos;
            pos = 0;
            int want = (int)(sizeof(b_hcd_buf) - avail);
            int resid = 0;
            int rerr = vn_rdwr(UIO_READ, vp, (caddr_t)(b_hcd_buf + avail), want,
                foff, UIO_SYSSPACE, 0, vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
            if (rerr != 0) { rc = -3; break; }
            uint32_t got = (uint32_t)(want - resid);
            avail += got;
            foff += got;
            if (got == 0U) eof = 1;
        }
        if (avail - pos < 3U) break;
        uint16_t op = (uint16_t)b_hcd_buf[pos] | ((uint16_t)b_hcd_buf[pos + 1U] << 8);
        uint8_t plen = b_hcd_buf[pos + 2U];
        if (avail - pos < 3U + (uint32_t)plen) break;
        if (bt_hci_cmd(op, b_hcd_buf + pos + 3U, plen, ev, sizeof(ev), &el) != 0) {
            rc = -4;
            break;
        }
        pos += 3U + (uint32_t)plen;
        cmds++;
    }
    (void)vnode_close(vp, FREAD, ctx);
    sc03e_bt_st.hcd_cmds = cmds;
    if (rc != 0 || cmds < 10U) return rc ? rc : -5;

    IOSleep(200);
    bt_uart_drain_rx();
    if (bt_hci_cmd(0x0C03U /* HCI_Reset */, NULL, 0, ev, sizeof(ev), &el) != 0)
        return -6;
    /* Set SC-03E Bluetooth BD_ADDR derived from EFS Wi-Fi MAC (88:30:8A:E8:B5:61) */
    uint8_t bda[6] = { 0x61U, 0xB5U, 0xE8U, 0x8AU, 0x30U, 0x88U };
    (void)bt_hci_cmd(0xFC01U /* Write_BD_ADDR */, bda, 6, ev, sizeof(ev), &el);
    sc03e_bt_st.hcd_loaded = 1U;
    return 0;
}

/* --- BSD /dev/uart.bluetooth & /dev/cu.bluetooth character device ---------- */

static inline uint32_t bt_rx_count_locked(void) { return b_rx_head - b_rx_tail; }

static int sc03e_bt_open(dev_t dev, int flags, int devtype, struct proc *p)
{
    (void)flags; (void)devtype; (void)p;
    int m = minor(dev);
    kprintf("SC03E BT open minor=%d flags=0x%x\n", m, flags);
    if (m == 0) {
        if (b_open_users == 0U) {
            b_gpio_out(b_gpio_r + 0x0C0U, 6, 1); /* BT_EN high */
            b_gpio_out(b_gpio_r + 0xC60U, 1, 1); /* BT_WAKE high */
            b_lock();
            b_rx_head = b_rx_tail = 0U;
            b_unlock();
            bt_uart_drain_rx();
        }
        b_open_users++;
        sc03e_bt_st.open_cnt++;
    } else if (m == 2) { /* /dev/btreset */
        bt_power_reset(0);
    } else if (m == 3) { /* /dev/btpoweroff */
        b_gpio_out(b_gpio_r + 0xC60U, 1, 0);
        b_gpio_out(b_gpio_r + 0x0C0U, 6, 0);
    }
    return 0;
}

static int sc03e_bt_close(dev_t dev, int flags, int devtype, struct proc *p)
{
    (void)flags; (void)devtype; (void)p;
    if (minor(dev) == 0 && b_open_users > 0U)
        b_open_users--;
    return 0;
}

static int sc03e_bt_read(dev_t dev, struct uio *uio, int ioflag)
{
    if (minor(dev) != 0) return 0;
    while (uio_resid(uio) > 0) {
        uint8_t chunk[256];
        uint32_t got = 0;
        b_lock();
        uint32_t avail = bt_rx_count_locked();
        uint32_t want = (uint32_t)uio_resid(uio);
        if (want > sizeof(chunk)) want = sizeof(chunk);
        if (want > avail) want = avail;
        for (uint32_t i = 0; i < want; i++)
            chunk[i] = b_rx_ring[(b_rx_tail + i) & BT_RX_RING_MASK];
        b_rx_tail += want;
        got = want;
        b_unlock();

        if (got > 0U) {
            b_dev_rx_bytes += got;
            int err = uiomove((caddr_t)chunk, (int)got, uio);
            if (err) return err;
            return 0; /* return promptly with available HCI bytes */
        }
        if (ioflag & IO_NDELAY) return EWOULDBLOCK;
        int err = tsleep((void *)&b_rx_head, PZERO | PCATCH, "sc03ebt", 5);
        if (err == EINTR || err == ERESTART) return err;
    }
    return 0;
}

static int sc03e_bt_write(dev_t dev, struct uio *uio, int ioflag)
{
    (void)ioflag;
    int m = minor(dev);
    uint8_t buf[256];
    while (uio_resid(uio) > 0) {
        int n = (int)uio_resid(uio);
        if (n > (int)sizeof(buf)) n = (int)sizeof(buf);
        int err = uiomove((caddr_t)buf, n, uio);
        if (err) return err;
        if (m == 0) {
            for (int i = 0; i < n; i++) {
                if (bt_uart_tx_byte(buf[i]) != 0) return EIO;
                b_dev_tx_bytes++;
            }
        } else if (m == 1 && n > 0) { /* /dev/btwake */
            int on = (buf[0] != 0 && buf[0] != '0');
            kprintf("SC03E BT write btwake=%d\n", on);
            b_gpio_out(b_gpio_r + 0xC60U, 1, on);
        } else if (m == 2) { /* /dev/btreset */
            kprintf("SC03E BT write btreset\n");
            bt_power_reset(0);
        } else if (m == 3) { /* /dev/btpoweroff */
            kprintf("SC03E BT write btpoweroff\n");
            b_gpio_out(b_gpio_r + 0xC60U, 1, 0);
            b_gpio_out(b_gpio_r + 0x0C0U, 6, 0);
        }
    }
    return 0;
}

static int sc03e_bt_ioctl(dev_t dev, u_long cmd, caddr_t data, int fflag, struct proc *p)
{
    (void)fflag; (void)p;
    if (minor(dev) != 0) return 0;
    switch (cmd) {
    case TIOCGETA:
        if (data) *(struct termios *)data = b_termios;
        return 0;
    case TIOCSETA:
    case TIOCSETAW:
    case TIOCSETAF:
        if (data) {
            b_termios = *(struct termios *)data;
            if (b_termios.c_ospeed >= 9600U && b_termios.c_ospeed <= 4000000U)
                bt_uart_set_baud((uint32_t)b_termios.c_ospeed);
            if (cmd == TIOCSETAF) {
                b_lock(); b_rx_head = b_rx_tail = 0U; b_unlock();
                bt_uart_drain_rx();
            }
        }
        return 0;
    case BT_IOSSIOSPEED:
        if (data) {
            uint32_t spd = *(uint32_t *)data;
            if (spd >= 9600U && spd <= 4000000U) {
                b_termios.c_ispeed = b_termios.c_ospeed = spd;
                bt_uart_set_baud(spd);
            }
        }
        return 0;
    case FIONREAD:
        if (data) {
            b_lock();
            *(int *)data = (int)bt_rx_count_locked();
            b_unlock();
        }
        return 0;
    case FIONBIO:
    case TIOCEXCL:
    case TIOCNXCL:
    case TIOCSDTR:
    case TIOCCDTR:
    case TIOCMSET:
    case TIOCMBIS:
    case TIOCMBIC:
    case TIOCFLUSH:
        if (cmd == TIOCFLUSH) {
            b_lock(); b_rx_head = b_rx_tail = 0U; b_unlock();
            bt_uart_drain_rx();
        }
        return 0;
    case TIOCMGET:
        if (data) *(int *)data = TIOCM_CTS | TIOCM_RTS | TIOCM_DTR | TIOCM_CD;
        return 0;
    default:
        return 0;
    }
}

static int sc03e_bt_select(dev_t dev, int which, void *wql, struct proc *p)
{
    if (minor(dev) != 0) return 1;
    if (which == FWRITE) return 1;
    if (which == FREAD) {
        b_lock();
        uint32_t avail = bt_rx_count_locked();
        b_unlock();
        if (avail > 0U) return 1;
        selrecord(p, &b_selinfo, wql);
    }
    return 0;
}

static struct cdevsw sc03e_bt_cdevsw = {
    sc03e_bt_open,
    sc03e_bt_close,
    sc03e_bt_read,
    sc03e_bt_write,
    sc03e_bt_ioctl,
    eno_stop,
    eno_reset,
    0,
    sc03e_bt_select,
    eno_mmap,
    eno_strat,
    eno_getc,
    eno_putc,
    D_TTY
};

/* --- PF_SYSTEM / SYSPROTO_CONTROL "com.apple.uart.bluetooth" for BlueTool/BTServer --- */

static errno_t bt_ctl_connect(kern_ctl_ref kctlref, struct sockaddr_ctl *sac, void **unitinfo)
{
    (void)kctlref;
    if (unitinfo) *unitinfo = NULL;
    b_gpio_out(b_gpio_r + 0x0C0U, 6, 1); /* BT_EN high */
    b_gpio_out(b_gpio_r + 0xC60U, 1, 1); /* BT_WAKE high */
    bt_uart_drain_rx();
    b_ctl_unit = sac ? sac->sc_unit : 0U;
    b_ctl_connected = 1U;
    sc03e_bt_st.ctl_opens++;
    sc03e_bt_st.open_cnt++;
    kprintf("SC03E BT ctl_connect unit=%u\n", (unsigned)b_ctl_unit);
    return 0;
}

static errno_t bt_ctl_disconnect(kern_ctl_ref kctlref, u_int32_t unit, void *unitinfo)
{
    (void)kctlref; (void)unitinfo;
    if (b_ctl_unit == unit)
        b_ctl_connected = 0U;
    return 0;
}

static errno_t bt_ctl_send(kern_ctl_ref kctlref, u_int32_t unit, void *unitinfo, mbuf_t m, int flags)
{
    (void)kctlref; (void)unit; (void)unitinfo; (void)flags;
    if (!m) return 0;
    size_t len = mbuf_pkthdr_len(m);
    uint8_t buf[256];
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > sizeof(buf)) chunk = sizeof(buf);
        mbuf_copydata(m, off, chunk, buf);
        for (size_t i = 0; i < chunk; i++) {
            if (b_ctl_first_n < 4U)
                b_ctl_first_tx[b_ctl_first_n++] = buf[i];
            if (bt_uart_tx_byte(buf[i]) != 0) {
                mbuf_freem(m);
                return EIO;
            }
            b_ctl_tx_bytes++;
        }
        off += chunk;
    }
    mbuf_freem(m);
    return 0;
}

static errno_t bt_ctl_setopt(kern_ctl_ref kctlref, u_int32_t unit, void *unitinfo,
                             int opt, void *data, size_t len)
{
    (void)kctlref; (void)unit; (void)unitinfo;
    u_long cmd = (u_long)(uint32_t)opt;
    b_last_ctl_opt = (uint32_t)cmd;
    if ((cmd == TIOCSETA || cmd == TIOCSETAW || cmd == TIOCSETAF) && data && len >= sizeof(struct termios)) {
        b_termios = *(const struct termios *)data;
        if (b_termios.c_ospeed >= 9600U && b_termios.c_ospeed <= 4000000U) {
            b_last_ctl_baud = (uint32_t)b_termios.c_ospeed;
            bt_uart_set_baud((uint32_t)b_termios.c_ospeed);
        }
        if (cmd == TIOCSETAF) bt_uart_drain_rx();
    } else if (cmd == BT_IOSSIOSPEED && data && len >= 4U) {
        uint32_t spd = *(const uint32_t *)data;
        if (spd >= 9600U && spd <= 4000000U) {
            b_termios.c_ispeed = b_termios.c_ospeed = spd;
            b_last_ctl_baud = spd;
            bt_uart_set_baud(spd);
        }
    } else if (cmd == TIOCFLUSH) {
        bt_uart_drain_rx();
    }
    return 0;
}

static errno_t bt_ctl_getopt(kern_ctl_ref kctlref, u_int32_t unit, void *unitinfo,
                             int opt, void *data, size_t *len)
{
    (void)kctlref; (void)unit; (void)unitinfo;
    u_long cmd = (u_long)(uint32_t)opt;
    if (cmd == TIOCGETA) {
        if (!len) return EINVAL;
        if (!data) { *len = sizeof(struct termios); return 0; }
        if (*len < sizeof(struct termios)) return EINVAL;
        *(struct termios *)data = b_termios;
        *len = sizeof(struct termios);
        return 0;
    }
    if (cmd == TIOCMGET) {
        if (!len) return EINVAL;
        if (!data) { *len = sizeof(int); return 0; }
        if (*len < sizeof(int)) return EINVAL;
        *(int *)data = TIOCM_CTS | TIOCM_RTS | TIOCM_DTR | TIOCM_CD;
        *len = sizeof(int);
        return 0;
    }
    if (len) *len = 0;
    return 0;
}

static void bt_register_kern_ctl(void)
{
    if (b_ctl_ref) return;
    struct kern_ctl_reg kreg;
    bzero(&kreg, sizeof(kreg));
    strlcpy(kreg.ctl_name, "com.apple.uart.bluetooth", sizeof(kreg.ctl_name));
    kreg.ctl_flags      = CTL_FLAG_REG_SOCK_STREAM;
    kreg.ctl_sendsize   = 32768U;
    kreg.ctl_recvsize   = 32768U;
    kreg.ctl_connect    = bt_ctl_connect;
    kreg.ctl_disconnect = bt_ctl_disconnect;
    kreg.ctl_send       = bt_ctl_send;
    kreg.ctl_setopt     = bt_ctl_setopt;
    kreg.ctl_getopt     = bt_ctl_getopt;
    errno_t err = ctl_register(&kreg, &b_ctl_ref);
    b_ctl_reg_err = (int32_t)err;
    kprintf("SC03E BT ctl_register com.apple.uart.bluetooth err=%d ref=%p\n", (int)err, b_ctl_ref);
}

static int bt_scan_find_or_add(const uint8_t bda[6])
{
    for (uint32_t i = 0; i < b_scan_cnt; i++) {
        if (memcmp(b_scan_devs[i].bdaddr, bda, 6) == 0)
            return (int)i;
    }
    if (b_scan_cnt >= 8U) return -1;
    uint32_t idx = b_scan_cnt++;
    memset(&b_scan_devs[idx], 0, sizeof(b_scan_devs[idx]));
    memcpy(b_scan_devs[idx].bdaddr, bda, 6);
    b_scan_devs[idx].rssi = -127;
    return (int)idx;
}

static void bt_run_inquiry_scan(void)
{
    if (b_open_users || b_ctl_connected) {
        b_scan_state = 3U; /* busy: owned by BTServer/user */
        return;
    }
    if (!b_uart0 || !sc03e_bt_st.hci_ok) {
        b_scan_state = 4U;
        b_scan_err = -1;
        return;
    }
    b_scan_state = 1U;
    b_scan_cnt = 0U;
    b_scan_err = 0;
    b_scan_evts = 0U;
    b_gpio_out(b_gpio_r + 0x0C0U, 6, 1);
    b_gpio_out(b_gpio_r + 0xC60U, 1, 1);
    IODelay(5000);
    bt_uart_drain_rx();

    /* Enable Extended Inquiry Result (mode=2); ignore failure on older modes */
    uint8_t mode = 2U;
    uint8_t ev[32]; uint32_t el = 0;
    (void)bt_hci_cmd(0x0C45U /* Write_Inquiry_Mode */, &mode, 1, ev, sizeof(ev), &el);

    /* HCI Inquiry: GIAC LAP 0x9E8B33, len=4 (~5.12s), max_resp=16 */
    uint8_t inq[5] = { 0x33U, 0x8BU, 0x9EU, 4U, 16U };
    if (bt_uart_tx_byte(0x01U) != 0 ||
        bt_uart_tx_byte(0x01U) != 0 ||
        bt_uart_tx_byte(0x04U) != 0 ||
        bt_uart_tx_byte(5U) != 0) {
        b_scan_state = 4U; b_scan_err = -2; return;
    }
    for (int i = 0; i < 5; i++) {
        if (bt_uart_tx_byte(inq[i]) != 0) {
            b_scan_state = 4U; b_scan_err = -3; return;
        }
    }

    uint64_t deadline = mach_absolute_time() + 7500000000ULL;
    while (mach_absolute_time() < deadline) {
        uint8_t b = 0;
        if (bt_uart_rx_byte(&b, 100U) != 0) continue;
        if (b != 0x04U) continue;
        uint8_t code = 0, len = 0;
        if (bt_uart_rx_byte(&code, 50U) != 0) break;
        if (bt_uart_rx_byte(&len, 50U) != 0) break;
        uint8_t body[260];
        uint32_t ok = 1U;
        for (uint32_t i = 0; i < len; i++) {
            if (bt_uart_rx_byte(&body[i], 50U) != 0) { ok = 0U; break; }
        }
        if (!ok) break;
        b_scan_evts++;
        if (code == 0x01U /* Inquiry Complete */) {
            if (len >= 1U) b_scan_err = -(int32_t)body[0];
            break;
        } else if (code == 0x02U && len >= 15U /* Inquiry Result */) {
            uint8_t nresp = body[0];
            for (uint8_t r = 0; r < nresp && (1U + (uint32_t)r * 14U + 6U) <= len; r++) {
                (void)bt_scan_find_or_add(&body[1U + (uint32_t)r * 6U]);
            }
        } else if (code == 0x22U && len >= 15U /* Inquiry Result w/ RSSI */) {
            uint8_t nresp = body[0];
            for (uint8_t r = 0; r < nresp && (1U + (uint32_t)r * 6U + 6U) <= len; r++) {
                int idx = bt_scan_find_or_add(&body[1U + (uint32_t)r * 6U]);
                uint32_t roff = 1U + (uint32_t)nresp * 13U + r;
                if (idx >= 0 && roff < len)
                    b_scan_devs[idx].rssi = (int8_t)body[roff];
            }
        } else if (code == 0x2FU && len >= 15U /* Extended Inquiry Result */) {
            int idx = bt_scan_find_or_add(&body[1]);
            if (idx >= 0) {
                b_scan_devs[idx].rssi = (int8_t)body[14];
                uint32_t p = 15U;
                while (p < len) {
                    uint8_t alen = body[p++];
                    if (!alen || p + alen > len) break;
                    uint8_t atype = body[p];
                    if ((atype == 0x08U || atype == 0x09U) && alen > 1U) {
                        uint32_t nlen = (uint32_t)alen - 1U;
                        if (nlen > 31U) nlen = 31U;
                        memcpy(b_scan_devs[idx].name, &body[p + 1U], nlen);
                        b_scan_devs[idx].name[nlen] = '\0';
                        b_scan_devs[idx].got_name = 1U;
                    }
                    p += alen;
                }
            }
        }
    }
    b_scan_state = 2U;
}

static void bt_worker_thread(void *param, wait_result_t wr)
{
    (void)param; (void)wr;
    b_pmu     = (uintptr_t)ml_io_map(SC03E_PMU_PA, 0x4000U);
    b_cmu     = (uintptr_t)ml_io_map(SC03E_CMU_TOP_PA, 0x1000U);
    b_cmu_dmc = (uintptr_t)ml_io_map(SC03E_CMU_DMC_PA, 0x1000U);
    b_gpio_l  = (uintptr_t)ml_io_map(SC03E_GPIO_L_PA, 0x1000U);
    b_gpio_r  = (uintptr_t)ml_io_map(SC03E_GPIO_R_PA, 0x1000U);
    b_uart0   = (uintptr_t)ml_io_map(SC03E_UART0_PA, 0x1000U);
    if (!b_cmu || !b_gpio_l || !b_gpio_r || !b_uart0) {
        sc03e_bt_st.last_err = -1;
        return;
    }

    bt_uart_select_clock(1); /* exact MPLL/8 */
    sc03e_bt_st.stage = 1U;

    /* Wait for MAX77686 PMIC (32.768 kHz LPO) AND rootfs HCD file, then probe BT
     * BEFORE sc03e_wifi.c powers on WLAN_EN (matching Stock Android rfkill bringup). */
    for (int w = 0; w < 40; w++) {
        vnode_t vp = NULL;
        vfs_context_t ctx = vfs_context_current();
        if (sc03e_pmic_clk32_rb != 0U &&
            vnode_open(BT_HCD_PATH, FREAD, 0, 0, &vp, ctx) == 0 && vp) {
            (void)vnode_close(vp, FREAD, ctx);
            break;
        }
        IOSleep(250);
    }

    /* Ensure WLAN_EN (GPJ0[0]) is LOW during initial clean BT probe */
    b_gpio_out(b_gpio_l + 0x240U, 0, 0);
    IOSleep(30);
    (void)bt_probe_and_init_chip();
    sc03e_bt_first_probe_done = 1U;

    /* Register BSD character device nodes after rootfs/devfs are ready (exact v61 order). */
    bzero(&b_termios, sizeof(b_termios));
    b_termios.c_cflag = CS8 | CREAD | CLOCAL | CRTSCTS;
    b_termios.c_ispeed = b_termios.c_ospeed = 115200U;
    b_dev_major = cdevsw_add(-1, &sc03e_bt_cdevsw);
    if (b_dev_major >= 0) {
        sc03e_bt_st.dev_major = (uint32_t)b_dev_major;
        (void)devfs_make_node(makedev(b_dev_major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "uart.bluetooth");
        (void)devfs_make_node(makedev(b_dev_major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "cu.bluetooth");
        (void)devfs_make_node(makedev(b_dev_major, 1), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "btwake");
        (void)devfs_make_node(makedev(b_dev_major, 2), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "btreset");
        (void)devfs_make_node(makedev(b_dev_major, 3), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, "btpoweroff");
        bt_register_kern_ctl();
        sc03e_bt_st.stage = 4U;
        ios7sc03e_bt_publish_iokit();
    }

    kprintf("SC03E BT ready stage=%u hci=%u hcd=%u cmds=%u mfg=0x%04x sub=0x%04x maj=%d bd=%02x:%02x:%02x:%02x:%02x:%02x\n",
        (unsigned)sc03e_bt_st.stage, (unsigned)sc03e_bt_st.hci_ok,
        (unsigned)sc03e_bt_st.hcd_loaded, (unsigned)sc03e_bt_st.hcd_cmds,
        (unsigned)sc03e_bt_st.manufacturer, (unsigned)sc03e_bt_st.lmp_subver,
        b_dev_major,
        sc03e_bt_st.bdaddr[0], sc03e_bt_st.bdaddr[1], sc03e_bt_st.bdaddr[2],
        sc03e_bt_st.bdaddr[3], sc03e_bt_st.bdaddr[4], sc03e_bt_st.bdaddr[5]);

    /* UART0 RX pump loop (sleeps lazily when closed, drains promptly when BTServer has it open) */
    for (;;) {
        if (b_reprobe_req) {
            b_reprobe_req = 0;
            (void)bt_probe_and_init_chip();
            sc03e_bt_st.stage = 4U;
            continue;
        }
        if (b_scan_req) {
            b_scan_req = 0;
            bt_run_inquiry_scan();
            continue;
        }
        if (!b_open_users && !b_ctl_connected) {
            IOSleep(50);
            continue;
        }
        uint8_t rxchunk[256];
        uint32_t drained = 0;
        while (drained < sizeof(rxchunk) && bt_uart_rx_avail()) {
            rxchunk[drained++] = (uint8_t)(brd(b_uart0 + URXH) & 0xFFU);
            sc03e_bt_st.rx_bytes++;
        }
        if (drained) {
            if (b_ctl_connected && b_ctl_ref) {
                errno_t cerr = ctl_enqueuedata(b_ctl_ref, b_ctl_unit, rxchunk, drained, 0);
                if (cerr == 0) b_ctl_rx_bytes += drained;
                else b_ctl_enq_err = (uint32_t)cerr;
            }
            if (b_open_users) {
                b_lock();
                for (uint32_t i = 0; i < drained; i++) {
                    if (bt_rx_count_locked() < BT_RX_RING_SZ) {
                        b_rx_ring[b_rx_head & BT_RX_RING_MASK] = rxchunk[i];
                        b_rx_head++;
                    }
                }
                b_unlock();
                wakeup((void *)&b_rx_head);
                selwakeup(&b_selinfo);
            }
            IODelay(200);
        } else {
            IOSleep(2);
        }
    }
}

void sc03e_bt_start_async(void)
{
    if (b_started) return;
    b_started = 1;
    thread_t th = THREAD_NULL;
    if (kernel_thread_start(bt_worker_thread, NULL, &th) == KERN_SUCCESS && th != THREAD_NULL)
        thread_deallocate(th);
}

void sc03e_bt_trigger_reprobe(void)
{
    if (b_started) b_reprobe_req = 1U;
}

void sc03e_bt_trigger_scan(void)
{
    if (b_started) b_scan_req = 1U;
}

unsigned sc03e_bt_format_diag(char *out, unsigned cap)
{
    if (!out || !cap) return 0U;
    int n = snprintf(out, cap,
        "SC03E BT stage=%u err=%d hci=%u hcd=%u cmds=%u mfg=0x%04x sub=0x%04x clk=%u mpll=%u clk32=%02x pm=%02x/%02x/%02x/%02x/%02x/%02x baud=%u maj=%u open=%u ctl=%u tx=%u rx=%u st=%02x/%08x/%02x w0=%02x/%02x cmu=%x/%x/%x top1=%05x u=%03x/%03x/%u.%u gpio=%04x/%08x/%02x/%02x/%02x pa=%02x->%02x err=%x txus=%u lb=%u/%02x/%u/%02x/%08x pmu=%04x/%x/%x bd=%02x:%02x:%02x:%02x:%02x:%02x\n",
        (unsigned)sc03e_bt_st.stage, (int)sc03e_bt_st.last_err,
        (unsigned)sc03e_bt_st.hci_ok, (unsigned)sc03e_bt_st.hcd_loaded,
        (unsigned)sc03e_bt_st.hcd_cmds, (unsigned)sc03e_bt_st.manufacturer,
        (unsigned)sc03e_bt_st.lmp_subver, (unsigned)sc03e_bt_st.clk_mode,
        (unsigned)sc03e_bt_st.mpll_mhz,
        (unsigned)sc03e_pmic_clk32_rb,
        (unsigned)sc03e_pmic_diag[0], (unsigned)sc03e_pmic_diag[1],
        (unsigned)sc03e_pmic_diag[2], (unsigned)sc03e_pmic_diag[3],
        (unsigned)sc03e_pmic_diag[4], (unsigned)sc03e_pmic_diag[5],
        (unsigned)sc03e_bt_st.baud,
        (unsigned)sc03e_bt_st.dev_major, (unsigned)sc03e_bt_st.open_cnt,
        (unsigned)sc03e_bt_st.ctl_opens,
        (unsigned)sc03e_bt_st.tx_bytes, (unsigned)sc03e_bt_st.rx_bytes,
        (unsigned)(sc03e_bt_st.utrstat & 0xFFU), (unsigned)sc03e_bt_st.ufstat,
        (unsigned)(sc03e_bt_st.umstat & 0xFFU),
        (unsigned)(sc03e_bt_st.w0_umstat & 0xFFU), (unsigned)(sc03e_bt_st.w0_gpx2 & 0xFFU),
        (unsigned)(sc03e_bt_st.cmu_src & 0xFU), (unsigned)(sc03e_bt_st.cmu_div & 0xFU),
        (unsigned)(sc03e_bt_st.cmu_gate & 1U),
        (unsigned)(b_cmu ? (brd(b_cmu + 0x214U) & 0xFFFFFU) : 0U),
        (unsigned)(b_uart0 ? (brd(b_uart0 + UCON) & 0xFFFU) : 0U),
        (unsigned)(b_uart0 ? (brd(b_uart0 + UFCON) & 0xFFFU) : 0U),
        (unsigned)(b_uart0 ? (brd(b_uart0 + UBRDIV) & 0xFFFFU) : 0U),
        (unsigned)(b_uart0 ? (brd(b_uart0 + UFRACVAL) & 0xFU) : 0U),
        (unsigned)(sc03e_bt_st.gpa0_con & 0xFFFFU),
        (unsigned)sc03e_bt_st.gpl0_con,
        (unsigned)(sc03e_bt_st.gpl0_dat & 0xFFU),
        (unsigned)(sc03e_bt_st.gpx3_dat & 0xFFU),
        (unsigned)(sc03e_bt_st.gpx2_dat & 0xFFU),
        (unsigned)(sc03e_bt_st.gpa0_off & 0xFFU),
        (unsigned)(sc03e_bt_st.gpa0_on & 0xFFU),
        (unsigned)(sc03e_bt_st.uerstat & 0xFU),
        (unsigned)sc03e_bt_st.tx_us,
        (unsigned)sc03e_bt_st.lb_ok, (unsigned)(sc03e_bt_st.lb_rx & 0xFFU),
        (unsigned)sc03e_bt_st.lb_us, (unsigned)(sc03e_bt_st.lb_utr & 0xFFU),
        (unsigned)sc03e_bt_st.lb_ufst,
        (unsigned)(b_pmu ? (brd(b_pmu + 0x0A00U) & 0xFFFFU) : 0U),
        (unsigned)(b_pmu ? (brd(b_pmu + 0x3100U) & 1U) : 0U),
        (unsigned)(b_pmu ? (brd(b_pmu + 0x3120U) & 1U) : 0U),
        sc03e_bt_st.bdaddr[0], sc03e_bt_st.bdaddr[1], sc03e_bt_st.bdaddr[2],
        sc03e_bt_st.bdaddr[3], sc03e_bt_st.bdaddr[4], sc03e_bt_st.bdaddr[5]);
    if (n < 0) return 0U;
    unsigned used = ((unsigned)n >= cap) ? (cap - 1U) : (unsigned)n;
    if (used + 160U < cap) {
        int m = snprintf(out + used, cap - used,
            "  txdbg mc=%02x utr=%02x->%02x uf=%08x->%08x um=%02x->%02x pud=%04x/%04x/%04x/%04x\n",
            (unsigned)sc03e_bt_st.tx_umcon,
            (unsigned)(sc03e_bt_st.tx_utr0 & 0xFFU), (unsigned)(sc03e_bt_st.tx_utr1 & 0xFFU),
            (unsigned)sc03e_bt_st.tx_ufst0, (unsigned)sc03e_bt_st.tx_ufst1,
            (unsigned)(sc03e_bt_st.tx_umst0 & 0xFFU), (unsigned)(sc03e_bt_st.tx_umst1 & 0xFFU),
            (unsigned)(sc03e_bt_st.gpa0_pud & 0xFFFFU), (unsigned)(sc03e_bt_st.gpl0_pud & 0xFFFFU),
            (unsigned)(sc03e_bt_st.gpx2_pud & 0xFFFFU), (unsigned)(sc03e_bt_st.gpx3_pud & 0xFFFFU));
        if (m > 0) used += ((unsigned)m >= cap - used) ? (cap - used - 1U) : (unsigned)m;
    }
    if (used + 128U < cap) {
        int m = snprintf(out + used, cap - used,
            "  io creg=%d/%u ctx=%u/%u(e=%u) dtx=%u/%u opt=%x spd=%u ftx=%02x%02x%02x%02x\n",
            (int)b_ctl_reg_err, (unsigned)(b_ctl_ref != NULL),
            (unsigned)b_ctl_tx_bytes, (unsigned)b_ctl_rx_bytes, (unsigned)b_ctl_enq_err,
            (unsigned)b_dev_tx_bytes, (unsigned)b_dev_rx_bytes,
            (unsigned)b_last_ctl_opt, (unsigned)b_last_ctl_baud,
            b_ctl_first_tx[0], b_ctl_first_tx[1], b_ctl_first_tx[2], b_ctl_first_tx[3]);
        if (m > 0) used += ((unsigned)m >= cap - used) ? (cap - used - 1U) : (unsigned)m;
    }
    if (used + 64U < cap) {
        int m = snprintf(out + used, cap - used,
            "  scan=%u/%u ev=%u err=%d",
            (unsigned)b_scan_state, (unsigned)b_scan_cnt,
            (unsigned)b_scan_evts, (int)b_scan_err);
        if (m > 0) used += ((unsigned)m >= cap - used) ? (cap - used - 1U) : (unsigned)m;
        for (uint32_t i = 0; i < b_scan_cnt && used + 64U < cap; i++) {
            const struct bt_scan_dev *d = &b_scan_devs[i];
            int dm = snprintf(out + used, cap - used,
                " [%02x:%02x:%02x:%02x:%02x:%02x %ddBm \"%s\"]",
                d->bdaddr[5], d->bdaddr[4], d->bdaddr[3],
                d->bdaddr[2], d->bdaddr[1], d->bdaddr[0],
                (int)d->rssi, d->got_name ? d->name : "");
            if (dm > 0) used += ((unsigned)dm >= cap - used) ? (cap - used - 1U) : (unsigned)dm;
        }
        if (used + 2U < cap) { out[used++] = '\n'; out[used] = '\0'; }
    }
    if (used + 96U < cap) {
        int m = snprintf(out + used, cap - used,
            "  ldo=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n",
            sc03e_pmic_ldos[0], sc03e_pmic_ldos[1], sc03e_pmic_ldos[2], sc03e_pmic_ldos[3],
            sc03e_pmic_ldos[4], sc03e_pmic_ldos[5], sc03e_pmic_ldos[6], sc03e_pmic_ldos[7],
            sc03e_pmic_ldos[8], sc03e_pmic_ldos[9], sc03e_pmic_ldos[10], sc03e_pmic_ldos[11],
            sc03e_pmic_ldos[12], sc03e_pmic_ldos[13], sc03e_pmic_ldos[14], sc03e_pmic_ldos[15],
            sc03e_pmic_ldos[16], sc03e_pmic_ldos[17], sc03e_pmic_ldos[18], sc03e_pmic_ldos[19],
            sc03e_pmic_ldos[20], sc03e_pmic_ldos[21], sc03e_pmic_ldos[22], sc03e_pmic_ldos[23],
            sc03e_pmic_ldos[24], sc03e_pmic_ldos[25]);
        if (m > 0) used += ((unsigned)m >= cap - used) ? (cap - used - 1U) : (unsigned)m;
    }
    return used;
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
