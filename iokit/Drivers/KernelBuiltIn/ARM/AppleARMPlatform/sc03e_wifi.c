/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Broadcom BCM4334 SDIO Wi-Fi driver for Samsung Galaxy S III alpha (SC-03E,
 * Exynos 4412 SDHCI3 @ 0x12540000) bridged into XNU BSD networking (en0) and
 * Apple80211 ioctls / KEV_IEEE80211_CLASS events for iOS 7.1.2 wifid.
 *
 * Firmware & NVRAM are loaded at runtime from rootfs (/usr/share/firmware/sc03e/)
 * via XNU VFS KPIs so zero proprietary binaries are embedded in kernel source.
 */
#if defined(BOARD_CONFIG_EXYNOS4412_SC03E)

#include "sc03e_wifi.h"
#include "sc03e_wifi_wpa.h"

#include <stdint.h>
#include <string.h>
#include <libkern/libkern.h>
#include <kern/thread.h>
#include <mach/mach_time.h>
#include <sys/time.h>
#include <sys/fcntl.h>
#include <sys/vnode.h>
#include <sys/uio.h>
#include <sys/socket.h>
#include <sys/errno.h>
#include <sys/kern_event.h>
#include <sys/kpi_mbuf.h>
#include <net/kpi_interface.h>
#include <net/ethernet.h>
#include <net/if_ether.h>
#include <net/bpf.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <net/if.h>
#include <netinet/in.h>

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void IODelay(unsigned microseconds);
extern void IOSleep(unsigned milliseconds);
extern int copyin(const user_addr_t user_addr, void *kernel_addr, size_t nbytes);
extern int copyout(const void *kernel_addr, user_addr_t user_addr, size_t nbytes);
extern kern_return_t kernel_thread_start(thread_continue_t continuation,
    void *parameter, thread_t *new_thread);
extern void kprintf(const char *fmt, ...);

#define SC03E_CMU_TOP_PA    0x1003C000U
#define SC03E_GPIO_R_PA     0x11000000U
#define SC03E_GPIO_L_PA     0x11400000U
#define SC03E_SDHCI3_PA     0x12540000U

#define BCM4334_RAM_SZ      0x00080000U /* 512 KiB internal SRAM */
#define BCM4334_AI_CC       0x18000000U
#define BCM4334_AI_WRAP     0x18103000U
#define BCM4334_SDIO_C      0x18002000U
#define BCM4334_F1_WIN      0x1000AU
#define BCM4334_F1_CSR      0x1000EU

#define CCCR_IOEx           0x02U
#define CCCR_IORx           0x03U
#define CCCR_IENx           0x04U
#define CCCR_BUSIF          0x07U
#define FBR_BLKSIZE(f)      (((uint32_t)(f) * 0x100U) + 0x10U)

#define SDPCM_CH_CTRL       0U
#define SDPCM_CH_EVENT      1U
#define SDPCM_CH_DATA       2U

#define WIFI_FW_PATH        "/usr/share/firmware/sc03e/bcmdhd_sta.bin_b2"
#define WIFI_NVRAM_PATH     "/usr/share/firmware/sc03e/nvram_net.txt_murata_b2"

volatile struct sc03e_wifi_status sc03e_wifi_st;

static uintptr_t w_cmu, w_gpio_l, w_gpio_r, w_sd3;
static uint32_t  w_cur_win = 0xFFFFFFFFU;
static uint32_t  w_arm_wrap = BCM4334_AI_WRAP;
static uint32_t  w_soc_wrap = 0x18104000U;
static uint32_t  w_d11_wrap = 0x18101000U;
static uint32_t  w_sdio_base = BCM4334_SDIO_C;
static uint8_t   w_tx_seq;
static uint16_t  w_cdc_id;
static ifnet_t   w_en0;
static int       w_started;
static volatile uint32_t w_busy, w_state_busy;

static uint8_t   w_tx_buf[2560] __attribute__((aligned(4)));
static uint8_t   w_rx_buf[2560] __attribute__((aligned(4)));
static uint8_t   w_cdc_pkt[2048] __attribute__((aligned(4)));
static uint8_t   w_ctl_rsp[2048];
static uint8_t   w_nvram_buf[3072];
static uint32_t  w_nvram_len;
static uint8_t   w_fw_chunk[4096] __attribute__((aligned(4)));
static volatile uint32_t w_ctl_rsp_len, w_ctl_status;
static volatile uint16_t w_ctl_wait_id;
static volatile int      w_ctl_got;

static uint32_t  w_power = 1U;
static uint8_t   w_cur_ssid[32];
static uint32_t  w_cur_ssid_len;
static uint8_t   w_cur_bssid[6];
static uint32_t  w_cur_chan = 1U;
static int32_t   w_cur_rssi = -55;
static uint32_t  w_auth_lower = 1U;
static uint32_t  w_auth_upper = 1U;
static uint32_t  w_assoc_result;

#define WIFI_MAX_APS 32U
struct wifi_ap_entry {
    uint8_t  bssid[6];
    uint8_t  ssid_len;
    uint8_t  channel;
    uint8_t  ssid[32];
    int16_t  rssi;
    int8_t   noise;
    uint8_t  age;
    uint16_t cap;
    uint16_t beacon_int;
    uint16_t ie_len;
    uint8_t  ies[512];
};
static struct wifi_ap_entry w_aps[WIFI_MAX_APS];
static uint32_t w_ap_cnt, w_ap_idx;
static volatile uint32_t w_scan_pending, w_assoc_pending, w_assoc_done_seq;
static uint8_t  w_scan_ssid[32];
static uint32_t w_scan_ssid_len;
static uint8_t  w_assoc_buf[512];
static uint32_t w_assoc_len;

/* Host-side WPA2-PSK 4-way handshake state */
static volatile int      w_wpa_active, w_wpa_expected, w_wpa_done, w_assoc_fail;
static int               w_wpa_m1_seen, w_wpa_replay_valid;
static volatile uint32_t w_dbg_set_ioc, w_dbg_assoc_cnt, w_dbg_eapol_rx, w_dbg_eapol_tx;
static volatile uint32_t w_dbg_klen, w_dbg_ssid_st, w_dbg_m3_seen, w_dbg_key_rc, w_dbg_ad_len;
static volatile uint32_t w_dbg_ie_st, w_dbg_ie_len, w_dbg_m1_ki, w_dbg_m2_rc, w_dbg_m3_why;
static volatile uint32_t w_dbg_join_st, w_dbg_ie_found, w_dbg_eap_drop;
static volatile uint32_t w_dbg_txf0, w_dbg_txf1, w_dbg_sr_log;
static uint32_t          w_dbg_ev_log[8];
static uint32_t          w_dbg_ev_idx;
static uint32_t          w_dbg_get_hist[8];
static uint32_t          w_dbg_get_idx;
static uint8_t           w_dbg_ep_snip[8];
static uint32_t          w_dbg_ioc_hist[8];
static uint32_t          w_dbg_ioc_idx;
static uint32_t          w_dbg_gfail_hist[8];
static uint32_t          w_dbg_gfail_idx;
static volatile uint32_t w_tx_arp, w_tx_udp, w_tx_syn, w_tx_tcp, w_tx_big, w_tx_err;
static volatile uint32_t w_rx_arp, w_rx_udp, w_rx_synack, w_rx_tcp, w_rx_big;
static volatile uint32_t w_tx_dhcp, w_rx_dhcp, w_tx_ip6, w_tx_oth, w_kdl_on, w_kdl_off;
static volatile uint32_t w_rx_c53err, w_rx_mbuferr, w_rx_iferr, w_last_tx_len, w_last_rx_len;
static volatile uint32_t w_rssi_ev_cnt;
static volatile uint32_t w_if_ioc_hist[4];
static volatile uint32_t w_if_ioc_idx;
static volatile uint32_t w_dbg_retry_cnt;
static volatile uint32_t w_link_lost_pending, w_link_lost_cnt, w_in_assoc;
struct wifi_tcp_tr {
    uint16_t port;
    uint8_t  ip2, ip3;
    uint16_t iplen;
    uint8_t  flags, ok_mask; /* bit0=ip_csum_ok, bit1=tcp_csum_ok */
};
static struct wifi_tcp_tr w_tx_tr[6], w_rx_tr[6];
static volatile uint32_t w_tx_tr_idx, w_rx_tr_idx;

static uint16_t wifi_inet_csum_acc(uint32_t sum, const uint8_t *buf, uint32_t len)
{
    while (len > 1U) {
        sum += ((uint32_t)buf[0] << 8) | buf[1];
        buf += 2U;
        len -= 2U;
    }
    if (len) sum += ((uint32_t)buf[0] << 8);
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)(~sum & 0xFFFFU);
}

static void wifi_record_tcp_tr(struct wifi_tcp_tr *ring, volatile uint32_t *idx,
                               const uint8_t *eth, uint32_t len, int is_tx)
{
    if (len < 54U) return;
    uint32_t ihl = (uint32_t)(eth[14] & 0x0FU) * 4U;
    uint32_t iplen = ((uint32_t)eth[16] << 8) | eth[17];
    if (ihl < 20U || iplen < ihl + 20U || 14U + iplen > len) return;
    const uint8_t *ip = eth + 14U;
    const uint8_t *tcp = ip + ihl;
    uint32_t tlen = iplen - ihl;
    uint8_t ok = 0U;
    if (wifi_inet_csum_acc(0U, ip, ihl) == 0U) ok |= 1U;
    uint32_t psum = ((uint32_t)ip[12] << 8) | ip[13];
    psum += ((uint32_t)ip[14] << 8) | ip[15];
    psum += ((uint32_t)ip[16] << 8) | ip[17];
    psum += ((uint32_t)ip[18] << 8) | ip[19];
    psum += 6U + tlen;
    if (wifi_inet_csum_acc(psum, tcp, tlen) == 0U) ok |= 2U;
    uint32_t s = (*idx)++;
    struct wifi_tcp_tr *e = &ring[s % 6U];
    e->ip2 = is_tx ? ip[18] : ip[14];
    e->ip3 = is_tx ? ip[19] : ip[15];
    e->port = is_tx ? (uint16_t)(((uint16_t)tcp[2] << 8) | tcp[3])
                    : (uint16_t)(((uint16_t)tcp[0] << 8) | tcp[1]);
    e->iplen = (uint16_t)iplen;
    e->flags = tcp[13];
    e->ok_mask = ok;
}
extern volatile uint32_t sc03e_bt_first_probe_done;
static volatile uint32_t w_join_pending;
static char              w_join_ssid[33];
static char              w_join_pass[65];
static uint8_t           w_dbg_ad_snip[24];
static uint8_t           w_wpa_anonce[32], w_wpa_replay[8], w_wpa_bssid[6];
static uint8_t           w_wpa_pmk[32], w_wpa_ptk[48], w_wpa_snonce[32];
static uint8_t           w_wpa_rsnie[32];
static uint32_t          w_wpa_rsnie_len;
static uint8_t           w_wpa_eapol_q[2][512];
static uint32_t          w_wpa_eapol_qlen[2];
static volatile uint32_t w_wpa_eapol_head, w_wpa_eapol_tail;
static uint32_t          w_wpa_nonce_ctr;

static inline uint32_t wrd(uintptr_t a)
{
    uint32_t v = *(volatile uint32_t *)a;
    __asm__ volatile("dsb sy" ::: "memory");
    return v;
}

static inline void wwr(uintptr_t a, uint32_t v)
{
    *(volatile uint32_t *)a = v;
    __asm__ volatile("dsb sy" ::: "memory");
}

static void w_lock(void)
{
    for (uint32_t spins = 0; __sync_lock_test_and_set(&w_busy, 1U); ) {
        if (spins < 25U) { spins++; IODelay(20); }
        else IOSleep(1);
    }
}

static void w_unlock(void) { __sync_lock_release(&w_busy); }

static void w_state_lock(void)
{
    while (__sync_lock_test_and_set(&w_state_busy, 1U))
        __asm__ volatile("yield" ::: "memory");
}

static void w_state_unlock(void) { __sync_lock_release(&w_state_busy); }

static void w_gpio_out(uintptr_t bank, uint8_t pin, int val)
{
    uint32_t dat = wrd(bank + 4U);
    if (val) dat |= (1U << pin);
    else     dat &= ~(1U << pin);
    wwr(bank + 4U, dat);
    uint32_t con = wrd(bank);
    con = (con & ~(0xFU << (pin * 4U))) | (1U << (pin * 4U));
    wwr(bank, con);
}

static void sd3_reset_cmd_dat(void)
{
    wwr(w_sd3 + 0x2CU, wrd(w_sd3 + 0x2CU) | (0x06U << 24));
    for (uint32_t i = 0; i < 1000U && (wrd(w_sd3 + 0x2CU) & (0x06U << 24)); i++)
        IODelay(5);
    wwr(w_sd3 + 0x30U, 0xFFFFFFFFU);
}

static int sd3_cmd(uint16_t cmd_reg, uint32_t arg, uint32_t *resp0)
{
    for (uint32_t i = 0; i < 4000U; i++) {
        if (!(wrd(w_sd3 + 0x24U) & 3U)) break;
        IODelay(5);
    }
    wwr(w_sd3 + 0x30U, 0xFFFFFFFFU);
    wwr(w_sd3 + 0x08U, arg);
    wwr(w_sd3 + 0x0CU, ((uint32_t)cmd_reg) << 16);
    for (uint32_t i = 0; i < 6000U; i++) {
        uint32_t st = wrd(w_sd3 + 0x30U);
        if (st & (1U << 15)) { wwr(w_sd3 + 0x30U, st); return -1; }
        if (st & 1U) {
            wwr(w_sd3 + 0x30U, 1U);
            if (resp0) *resp0 = wrd(w_sd3 + 0x10U);
            return 0;
        }
        IODelay(5);
    }
    return -1;
}

static int sdio_cmd52(uint32_t func, uint32_t addr, uint8_t *val, int write)
{
    uint32_t arg = ((write ? 1U : 0U) << 31) | ((func & 7U) << 28) |
                   ((addr & 0x1FFFFU) << 9) | (write ? (uint32_t)(*val) : 0U);
    uint32_t r = 0;
    if (sd3_cmd((52U << 8) | 0x1AU, arg, &r) != 0)
        return -1;
    if (!write && val) *val = (uint8_t)(r & 0xFFU);
    return 0;
}

static int sdio_cmd53_chunk(uint32_t func, uint32_t addr, uint8_t *buf, uint32_t len,
                            int write, int incr, int blk_mode, uint32_t blk_sz)
{
    uint32_t count = blk_mode ? (len / blk_sz) : (len & 0x1FFU);
    uint32_t arg = ((write ? 1U : 0U) << 31) | ((func & 7U) << 28) |
                   ((blk_mode ? 1U : 0U) << 27) | ((incr ? 1U : 0U) << 26) |
                   ((addr & 0x1FFFFU) << 9) | (count & 0x1FFU);
    uint32_t bsz = blk_mode ? blk_sz : len;
    uint32_t bcnt = blk_mode ? count : 1U;

    for (uint32_t i = 0; i < 4000U; i++) {
        if (!(wrd(w_sd3 + 0x24U) & 3U)) break;
        IODelay(5);
    }
    wwr(w_sd3 + 0x30U, 0xFFFFFFFFU);
    wwr(w_sd3 + 0x04U, (bcnt << 16) | (bsz & 0xFFFU));
    wwr(w_sd3 + 0x08U, arg);
    uint16_t trn = (write ? 0U : (1U << 4)) | (blk_mode ? ((1U << 5) | (1U << 1)) : 0U);
    wwr(w_sd3 + 0x0CU, (((53U << 8) | 0x3AU) << 16) | trn);

    int cmd_done = 0;
    for (uint32_t i = 0; i < 6000U; i++) {
        uint32_t st = wrd(w_sd3 + 0x30U);
        if (st & (1U << 15)) { wwr(w_sd3 + 0x30U, st); sd3_reset_cmd_dat(); return -1; }
        if (st & 1U) { wwr(w_sd3 + 0x30U, 1U); cmd_done = 1; break; }
        IODelay(5);
    }
    if (!cmd_done) { sd3_reset_cmd_dat(); return -1; }

    uint32_t rem = len, off = 0;
    uint32_t want_bit = write ? (1U << 4) : (1U << 5);
    while (rem > 0U) {
        uint32_t waited = 0;
        for (; waited < 10000U; waited++) {
            uint32_t st = wrd(w_sd3 + 0x30U);
            if (st & (1U << 15)) { wwr(w_sd3 + 0x30U, st); sd3_reset_cmd_dat(); return -2; }
            if (st & want_bit) { wwr(w_sd3 + 0x30U, want_bit); break; }
            IODelay(2);
        }
        if (waited >= 10000U) { sd3_reset_cmd_dat(); return -3; }
        uint32_t chunk = (rem > bsz) ? bsz : rem;
        uint32_t words = (chunk + 3U) >> 2;
        if (write) {
            for (uint32_t w = 0; w < words; w++) {
                uint32_t v = 0;
                for (uint32_t b = 0; b < 4U && off + b < len; b++)
                    v |= ((uint32_t)buf[off + b]) << (b * 8U);
                wwr(w_sd3 + 0x20U, v);
                off += 4U;
            }
        } else {
            for (uint32_t w = 0; w < words; w++) {
                uint32_t v = wrd(w_sd3 + 0x20U);
                for (uint32_t b = 0; b < 4U && off + b < len; b++)
                    buf[off + b] = (uint8_t)(v >> (b * 8U));
                off += 4U;
            }
        }
        rem -= chunk;
    }

    for (uint32_t i = 0; i < 10000U; i++) {
        uint32_t st = wrd(w_sd3 + 0x30U);
        if (st & (1U << 15)) { wwr(w_sd3 + 0x30U, st); sd3_reset_cmd_dat(); return -4; }
        if (st & 2U) { wwr(w_sd3 + 0x30U, 2U); return 0; }
        IODelay(2);
    }
    sd3_reset_cmd_dat();
    return -5;
}

static int sdio_f1_set_win(uint32_t addr)
{
    uint32_t win = addr & ~0x7FFFU;
    if (win == w_cur_win) return 0;
    uint8_t b0 = (uint8_t)((win >> 8) & 0xFFU);
    uint8_t b1 = (uint8_t)((win >> 16) & 0xFFU);
    uint8_t b2 = (uint8_t)((win >> 24) & 0xFFU);
    if (sdio_cmd52(1U, BCM4334_F1_WIN + 0U, &b0, 1) != 0) return -1;
    if (sdio_cmd52(1U, BCM4334_F1_WIN + 1U, &b1, 1) != 0) return -1;
    if (sdio_cmd52(1U, BCM4334_F1_WIN + 2U, &b2, 1) != 0) return -1;
    w_cur_win = win;
    return 0;
}

static int bcm_bp_read32(uint32_t addr, uint32_t *out)
{
    if (sdio_f1_set_win(addr) != 0) return -1;
    uint32_t off = (addr & 0x7FFFU) | 0x8000U;
    uint8_t b[4] = { 0 };
    if (sdio_cmd53_chunk(1U, off, b, 4U, 0, 1, 0, 4U) != 0) return -1;
    *out = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    return 0;
}

static int bcm_bp_write32(uint32_t addr, uint32_t val)
{
    if (sdio_f1_set_win(addr) != 0) return -1;
    uint32_t off = (addr & 0x7FFFU) | 0x8000U;
    uint8_t b[4] = { (uint8_t)val, (uint8_t)(val >> 8), (uint8_t)(val >> 16), (uint8_t)(val >> 24) };
    return sdio_cmd53_chunk(1U, off, b, 4U, 1, 1, 0, 4U);
}

static int bcm_bp_write_mem(uint32_t addr, const uint8_t *data, uint32_t len)
{
    uint32_t pos = 0;
    while (pos < len) {
        uint32_t cur = addr + pos;
        if (sdio_f1_set_win(cur) != 0) return -1;
        uint32_t win_rem = 0x8000U - (cur & 0x7FFFU);
        uint32_t n = len - pos;
        if (n > win_rem) n = win_rem;
        if (n > 64U) n = 64U;
        uint32_t off = (cur & 0x7FFFU) | 0x8000U;
        int rc = sdio_cmd53_chunk(1U, off, (uint8_t *)(data + pos), n, 1, 1, 0, n);
        if (rc != 0) return rc;
        pos += n;
    }
    return 0;
}

static void bcm_core_disable(uint32_t wrap, uint32_t prereset, uint32_t reset)
{
    if (!wrap) return;
    uint32_t v = 0;
    if (bcm_bp_read32(wrap + 0x800U, &v) == 0 && (v & 1U)) return;
    (void)bcm_bp_write32(wrap + 0x408U, prereset | 0x03U);
    (void)bcm_bp_read32(wrap + 0x408U, &v);
    IODelay(20);
    (void)bcm_bp_write32(wrap + 0x800U, 1U);
    IODelay(20);
    (void)bcm_bp_write32(wrap + 0x408U, reset | 0x01U);
    (void)bcm_bp_read32(wrap + 0x408U, &v);
}

static void bcm_core_reset(uint32_t wrap, uint32_t prereset, uint32_t reset, uint32_t postreset)
{
    if (!wrap) return;
    uint32_t v = 0;
    bcm_core_disable(wrap, prereset, reset);
    (void)bcm_bp_write32(wrap + 0x408U, reset | 0x03U);
    (void)bcm_bp_read32(wrap + 0x408U, &v);
    (void)bcm_bp_write32(wrap + 0x800U, 0U);
    IODelay(20);
    (void)bcm_bp_write32(wrap + 0x408U, postreset | 0x01U);
    (void)bcm_bp_read32(wrap + 0x408U, &v);
}

static void bcm_scan_erom(void)
{
    uint32_t ep = 0;
    if (bcm_bp_read32(BCM4334_AI_CC + 0xFCU, &ep) != 0 || ep < 0x18000000U)
        return;
    for (int iter = 0; iter < 128; iter++) {
        uint32_t cia = 0;
        if (bcm_bp_read32(ep, &cia) != 0) break;
        ep += 4U;
        if ((cia & 0x0FU) == 0x0FU) break;
        if ((cia & 0x07U) != 0x01U) continue;
        uint32_t cid = (cia >> 8) & 0xFFFU;
        uint32_t cib = 0;
        if (bcm_bp_read32(ep, &cib) != 0) break;
        ep += 4U;
        uint32_t base = 0, wrap = 0;
        for (int j = 0; j < 24; j++) {
            uint32_t ad = 0;
            if (bcm_bp_read32(ep, &ad) != 0) break;
            if ((ad & 0x07U) != 0x05U) {
                if ((ad & 0x0FU) == 0x0FU || (ad & 0x07U) == 0x01U) break;
                ep += 4U;
                continue;
            }
            ep += 4U;
            uint32_t addr = ad & 0xFFFFF000U;
            uint32_t atype = (ad >> 4) & 0x03U;
            if (ad & 0x08U) ep += 4U;
            if ((ad & 0xC0U) == 0xC0U) {
                uint32_t sz = 0;
                (void)bcm_bp_read32(ep, &sz);
                ep += 4U;
                if (sz & 0x08U) ep += 4U;
            }
            if (atype == 0U && !base) base = addr;
            else if ((atype == 2U || atype == 3U) && !wrap) wrap = addr;
        }
        if (cid == 0x82AU && wrap) w_arm_wrap = wrap;
        else if (cid == 0x80EU && wrap) w_soc_wrap = wrap;
        else if (cid == 0x812U && wrap) w_d11_wrap = wrap;
        else if (cid == 0x829U && base) w_sdio_base = base;
    }
}

static int wifi_sdio_probe(void)
{
    w_cmu    = (uintptr_t)ml_io_map(SC03E_CMU_TOP_PA, 0x1000U);
    w_gpio_l = (uintptr_t)ml_io_map(SC03E_GPIO_L_PA, 0x1000U);
    w_gpio_r = (uintptr_t)ml_io_map(SC03E_GPIO_R_PA, 0x1000U);
    w_sd3    = (uintptr_t)ml_io_map(SC03E_SDHCI3_PA, 0x1000U);
    if (!w_cmu || !w_gpio_l || !w_gpio_r || !w_sd3) return -1;

    /* Ungate SDMMC3 + SCLK_MMC3 = MPLL(800MHz)/8/2 = 50 MHz */
    wwr(w_cmu + 0x940U, wrd(w_cmu + 0x940U) | (1U << 8));
    wwr(w_cmu + 0x240U, (wrd(w_cmu + 0x240U) & ~(0xFU << 12)) | (6U << 12));
    wwr(w_cmu + 0x340U, wrd(w_cmu + 0x340U) | (1U << 12));
    wwr(w_cmu + 0x544U, (wrd(w_cmu + 0x544U) & 0x0000FFFFU) | (1U << 24) | (7U << 16));

    /* Pulse WLAN_EN (GPJ0[0]) + pinmux GPK3[0..6] = func 2 */
    w_gpio_out(w_gpio_l + 0x240U, 0, 0);
    IOSleep(15);
    w_gpio_out(w_gpio_l + 0x240U, 0, 1);
    wwr(w_gpio_r + 0x0A0U, (wrd(w_gpio_r + 0x0A0U) & ~0x0FFFFFFFU) | 0x02222222U);
    wwr(w_gpio_r + 0x0A8U, (wrd(w_gpio_r + 0x0A8U) & ~0x00003FFFU) | 0x00003FFCU);
    IOSleep(120);

    w_cur_win = 0xFFFFFFFFU;
    wwr(w_sd3 + 0x2CU, (wrd(w_sd3 + 0x2CU) & 0x00FFFFFFU) | (1U << 24));
    for (uint32_t i = 0; i < 1000U && (wrd(w_sd3 + 0x2CU) & (1U << 24)); i++) IODelay(10);
    wwr(w_sd3 + 0x8CU, (3U << 16));
    wwr(w_sd3 + 0x80U, (1U << 31) | (1U << 30) | (1U << 14) | (1U << 8) | (2U << 4));
    wwr(w_sd3 + 0x84U, (1U << 15) | (1U << 7));
    wwr(w_sd3 + 0x28U, (0x0FU << 8));
    wwr(w_sd3 + 0x2CU, (0x80U << 8) | 0x0001U);
    for (uint32_t i = 0; i < 1000U && !(wrd(w_sd3 + 0x2CU) & 2U); i++) IODelay(10);
    wwr(w_sd3 + 0x2CU, wrd(w_sd3 + 0x2CU) | 4U);
    wwr(w_sd3 + 0x34U, 0x01FF00FFU);
    IOSleep(2);

    (void)sd3_cmd((0U << 8) | 0x00U, 0U, 0);
    IODelay(1000);
    uint32_t ocr = 0;
    if (sd3_cmd((5U << 8) | 0x02U, 0U, &ocr) != 0 || !ocr) return -2;
    for (int tries = 0; tries < 50; tries++) {
        if (sd3_cmd((5U << 8) | 0x02U, ocr & 0x00FF8000U, &ocr) == 0 && (ocr & (1U << 31)))
            break;
        IOSleep(10);
    }
    sc03e_wifi_st.ocr = ocr;
    if (!(ocr & (1U << 31))) return -3;

    uint32_t r3 = 0;
    if (sd3_cmd((3U << 8) | 0x1AU, 0U, &r3) != 0) return -4;
    sc03e_wifi_st.rca = r3 >> 16;
    if (sd3_cmd((7U << 8) | 0x1BU, sc03e_wifi_st.rca << 16, 0) != 0) return -5;

    /* 4-bit bus + 12.5 MHz SDCLK */
    uint8_t v = 0x82U;
    if (sdio_cmd52(0U, CCCR_BUSIF, &v, 1) == 0)
        wwr(w_sd3 + 0x28U, (wrd(w_sd3 + 0x28U) & ~0xFFU) | 0x02U);
    wwr(w_sd3 + 0x2CU, wrd(w_sd3 + 0x2CU) & ~4U);
    wwr(w_sd3 + 0x2CU, (0x02U << 8) | 0x0001U);
    for (uint32_t i = 0; i < 1000U && !(wrd(w_sd3 + 0x2CU) & 2U); i++) IODelay(10);
    wwr(w_sd3 + 0x2CU, wrd(w_sd3 + 0x2CU) | 4U);

    /* Enable Function 1 & set F1=64B, F2=512B */
    v = 0x02U;
    if (sdio_cmd52(0U, CCCR_IOEx, &v, 1) != 0) return -6;
    for (int i = 0; i < 100; i++) {
        v = 0;
        if (sdio_cmd52(0U, CCCR_IORx, &v, 0) == 0 && (v & 0x02U)) break;
        IODelay(2000);
    }
    uint8_t b64[2] = { 64U, 0U }, b512[2] = { 0U, 2U };
    (void)sdio_cmd52(0U, FBR_BLKSIZE(1) + 0U, &b64[0], 1);
    (void)sdio_cmd52(0U, FBR_BLKSIZE(1) + 1U, &b64[1], 1);
    (void)sdio_cmd52(0U, FBR_BLKSIZE(2) + 0U, &b512[0], 1);
    (void)sdio_cmd52(0U, FBR_BLKSIZE(2) + 1U, &b512[1], 1);

    /* Request ALP clock */
    v = 0x08U;
    (void)sdio_cmd52(1U, BCM4334_F1_CSR, &v, 1);
    for (int i = 0; i < 100; i++) {
        v = 0;
        if (sdio_cmd52(1U, BCM4334_F1_CSR, &v, 0) == 0 && (v & 0x40U)) break;
        IODelay(1000);
    }

    uint32_t cid = 0;
    if (bcm_bp_read32(BCM4334_AI_CC, &cid) == 0)
        sc03e_wifi_st.chip_id = cid & 0xFFFFU;
    bcm_scan_erom();
    bcm_core_disable(w_arm_wrap, 0U, 0U);
    bcm_core_reset(w_d11_wrap, 0x0CU, 0x04U, 0x04U);
    bcm_core_reset(w_soc_wrap, 0U, 0U, 0U);
    sc03e_wifi_st.probed = 1U;
    sc03e_wifi_st.stage = 2U;
    return 0;
}

/* --- SDPCM / BDC / CDC Framing --------------------------------------------- */
static int sdpcm_tx_frame(uint8_t chan, const uint8_t *payload, uint32_t plen)
{
    uint32_t hdr_len = 12U;
    uint32_t total = hdr_len + plen;
    uint32_t padded = (total + 3U) & ~3U;
    if (padded > sizeof(w_tx_buf)) return -1;
    w_tx_buf[0] = (uint8_t)(total & 0xFFU);
    w_tx_buf[1] = (uint8_t)((total >> 8) & 0xFFU);
    w_tx_buf[2] = (uint8_t)(~w_tx_buf[0]);
    w_tx_buf[3] = (uint8_t)(~w_tx_buf[1]);
    w_tx_buf[4] = w_tx_seq++;
    w_tx_buf[5] = chan & 0x0FU;
    w_tx_buf[6] = 0U;
    w_tx_buf[7] = (uint8_t)hdr_len;
    w_tx_buf[8] = w_tx_buf[9] = w_tx_buf[10] = w_tx_buf[11] = 0U;
    memcpy(w_tx_buf + hdr_len, payload, plen);
    for (uint32_t i = total; i < padded; i++) w_tx_buf[i] = 0U;
    if (padded >= 512U) {
        uint32_t blks = (padded + 511U) & ~511U;
        if (blks > sizeof(w_tx_buf)) return -1;
        for (uint32_t i = padded; i < blks; i++) w_tx_buf[i] = 0U;
        return sdio_cmd53_chunk(2U, 0x8000U, w_tx_buf, blks, 1, 0, 1, 512U);
    }
    return sdio_cmd53_chunk(2U, 0x8000U, w_tx_buf, padded, 1, 0, 0, padded);
}

static void wifi_deliver_rx_eth(const uint8_t *eth, uint32_t len)
{
    if (!w_en0 || len < 14U || len > 1520U) return;
    w_last_rx_len = len;
    if (len >= 500U) w_rx_big++;
    uint16_t etype = ((uint16_t)eth[12] << 8) | eth[13];
    if (etype == 0x0806U) {
        w_rx_arp++;
    } else if (etype == 0x0800U && len >= 34U) {
        uint8_t ip_proto = eth[23];
        uint32_t ihl = (uint32_t)(eth[14] & 0x0FU) * 4U;
        if (ip_proto == 17U) {
            w_rx_udp++;
            if (14U + ihl + 4U <= len) {
                uint16_t sp = ((uint16_t)eth[14U + ihl] << 8) | eth[14U + ihl + 1U];
                uint16_t dp = ((uint16_t)eth[14U + ihl + 2U] << 8) | eth[14U + ihl + 3U];
                if (sp == 67U || dp == 68U || sp == 68U || dp == 67U) w_rx_dhcp++;
            }
        }
        else if (ip_proto == 6U && 14U + ihl + 14U <= len) {
            uint8_t tf = eth[14U + ihl + 13U];
            if ((tf & 0x12U) == 0x12U) w_rx_synack++;
            w_rx_tcp++;
            wifi_record_tcp_tr(w_rx_tr, &w_rx_tr_idx, eth, len, 0);
        }
    }
    mbuf_t m = NULL;
    unsigned int maxseg = 1U;
    if (mbuf_allocpacket(MBUF_DONTWAIT, len, &maxseg, &m) != 0 || !m) {
        w_rx_mbuferr++;
        return;
    }
    uint8_t *dst = (uint8_t *)mbuf_data(m);
    if (!dst) { mbuf_freem(m); w_rx_mbuferr++; return; }
    memcpy(dst, eth, len);
    mbuf_setlen(m, len);
    mbuf_pkthdr_setlen(m, len);
    mbuf_pkthdr_setheader(m, dst);
    mbuf_adj(m, 14);
    mbuf_pkthdr_setrcvif(m, w_en0);
    if (ifnet_input(w_en0, m, NULL) != 0) { mbuf_freem(m); w_rx_iferr++; }
    else sc03e_wifi_st.rx_pkts++;
}

static int sdpcm_poll_rx_once(void)
{
    uint8_t hdr[4] = { 0 };
    if (sdio_cmd53_chunk(2U, 0x8000U, hdr, 4U, 0, 0, 0, 4U) != 0) return 0;
    uint16_t len = (uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8);
    uint16_t chk = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);
    if (len < 12U || (uint16_t)(len ^ chk) != 0xFFFFU) return 0;
    uint32_t rem = ((uint32_t)len - 4U + 3U) & ~3U;
    uint32_t rd_len = (rem > 512U) ? ((rem + 511U) & ~511U) : rem;
    if (rd_len + 4U > sizeof(w_rx_buf)) {
        while (rem > 0U) {
            uint32_t d = (rem >= 512U) ? 512U : rem;
            int blk = (d == 512U) ? 1 : 0;
            if (sdio_cmd53_chunk(2U, 0x8000U, w_rx_buf, d, 0, 0, blk, blk ? 512U : d) != 0) break;
            rem -= d;
        }
        return 1;
    }
    memcpy(w_rx_buf, hdr, 4U);
    int blk = (rd_len >= 512U) ? 1 : 0;
    if (sdio_cmd53_chunk(2U, 0x8000U, w_rx_buf + 4U, rd_len, 0, 0, blk, blk ? 512U : rd_len) != 0) {
        w_rx_c53err++;
        return 0;
    }

    uint8_t chan = w_rx_buf[5] & 0x0FU;
    uint8_t doff = w_rx_buf[7];
    if (doff < 12U || doff > len) return 1;
    uint8_t *pl = w_rx_buf + doff;
    uint32_t plen = (uint32_t)len - doff;

    if (chan == SDPCM_CH_CTRL && plen >= 16U) {
        uint16_t rid = (uint16_t)((((uint32_t)pl[8] | ((uint32_t)pl[9] << 8) |
                       ((uint32_t)pl[10] << 16) | ((uint32_t)pl[11] << 24)) >> 16) & 0xFFFFU);
        if (rid == w_ctl_wait_id) {
            w_ctl_status = (uint32_t)pl[12] | ((uint32_t)pl[13] << 8) |
                           ((uint32_t)pl[14] << 16) | ((uint32_t)pl[15] << 24);
            uint32_t cpy = plen - 16U;
            if (cpy > sizeof(w_ctl_rsp)) cpy = sizeof(w_ctl_rsp);
            memcpy(w_ctl_rsp, pl + 16U, cpy);
            w_ctl_rsp_len = cpy;
            w_ctl_got = 1;
        }
    } else if (chan == SDPCM_CH_DATA && plen > 4U) {
        uint32_t bdc_off = 4U + ((uint32_t)pl[3] * 4U);
        if (bdc_off < plen) {
            const uint8_t *eth = pl + bdc_off;
            uint32_t elen = plen - bdc_off;
            if (w_wpa_active && elen >= 14U && eth[12] == 0x88U && eth[13] == 0x8EU) {
                w_dbg_eapol_rx++;
                if (elen <= sizeof(w_wpa_eapol_q[0])) {
                    w_state_lock();
                    if ((uint32_t)(w_wpa_eapol_head - w_wpa_eapol_tail) < 2U) {
                        uint32_t slot = w_wpa_eapol_head & 1U;
                        memcpy(w_wpa_eapol_q[slot], eth, elen);
                        w_wpa_eapol_qlen[slot] = elen;
                        __asm__ volatile("dmb sy" ::: "memory");
                        w_wpa_eapol_head++;
                    }
                    w_state_unlock();
                }
            } else {
                wifi_deliver_rx_eth(eth, elen);
            }
        }
    } else if (chan == SDPCM_CH_EVENT && plen > 4U) {
        uint32_t bdc_off = 4U + ((uint32_t)pl[3] * 4U);
        if (bdc_off + 48U <= plen) {
            const uint8_t *ev = pl + bdc_off;
            if (ev[12] == 0x88U && ev[13] == 0x6CU) {
                uint16_t eflags = ((uint16_t)ev[26] << 8) | ev[27];
                uint32_t etype  = ((uint32_t)ev[28] << 24) | ((uint32_t)ev[29] << 16) |
                                  ((uint32_t)ev[30] << 8)  | ev[31];
                uint32_t estatus = ((uint32_t)ev[32] << 24) | ((uint32_t)ev[33] << 16) |
                                   ((uint32_t)ev[34] << 8)  | ev[35];
                uint32_t ereason = ((uint32_t)ev[36] << 24) | ((uint32_t)ev[37] << 16) |
                                   ((uint32_t)ev[38] << 8)  | ev[39];
                w_dbg_ev_log[w_dbg_ev_idx & 7U] =
                    ((etype & 0xFFU) << 24) | ((estatus & 0xFFFU) << 12) | (ereason & 0xFFFU);
                w_dbg_ev_idx++;
                if (etype == 16U /* WLC_E_LINK */) {
                    if ((eflags & 1U) && w_cur_ssid_len > 0U && (!w_wpa_expected || w_wpa_done)) {
                        sc03e_wifi_st.link_up = 1U;
                    } else if (!(eflags & 1U)) {
                        sc03e_wifi_st.link_up = 0U;
                        if (!w_in_assoc)
                            w_link_lost_pending = 1U;
                    }
                } else if (etype == 0U /* WLC_E_SET_SSID */) {
                    if (estatus == 0U && !w_wpa_expected) sc03e_wifi_st.link_up = 1U;
                    else if (estatus != 0U) w_assoc_fail = 1;
                } else if (etype == 5U /* WLC_E_DEAUTH */ || etype == 6U /* WLC_E_DEAUTH_IND */ ||
                           etype == 11U /* WLC_E_DISASSOC */ || etype == 12U /* WLC_E_DISASSOC_IND */ ||
                           etype == 31U /* WLC_E_BCNLOST_MSG */) {
                    sc03e_wifi_st.link_up = 0U;
                    if (!w_in_assoc)
                        w_link_lost_pending = 1U;
                }
            }
        }
    }
    return 1;
}

static int bcm_cdc_cmd(uint32_t cmd, int is_set, uint8_t *buf, uint32_t len, uint32_t *out_len, uint32_t *out_status)
{
    if (!sc03e_wifi_st.f2_ready || len > 2000U) return -1;
    w_lock();
    uint16_t id = ++w_cdc_id;
    uint32_t flags = (is_set ? 2U : 0U) | ((uint32_t)id << 16);
    w_cdc_pkt[0] = (uint8_t)cmd;         w_cdc_pkt[1] = (uint8_t)(cmd >> 8);
    w_cdc_pkt[2] = (uint8_t)(cmd >> 16); w_cdc_pkt[3] = (uint8_t)(cmd >> 24);
    w_cdc_pkt[4] = (uint8_t)len;         w_cdc_pkt[5] = (uint8_t)(len >> 8);
    w_cdc_pkt[6] = (uint8_t)(len >> 16); w_cdc_pkt[7] = (uint8_t)(len >> 24);
    w_cdc_pkt[8] = (uint8_t)flags;       w_cdc_pkt[9] = (uint8_t)(flags >> 8);
    w_cdc_pkt[10] = (uint8_t)(flags >> 16); w_cdc_pkt[11] = (uint8_t)(flags >> 24);
    w_cdc_pkt[12] = w_cdc_pkt[13] = w_cdc_pkt[14] = w_cdc_pkt[15] = 0U;
    if (len && buf) memcpy(w_cdc_pkt + 16U, buf, len);

    w_ctl_wait_id = id;
    w_ctl_got = 0;
    w_ctl_status = 0xFFFFFFFFU;
    int rc = sdpcm_tx_frame(SDPCM_CH_CTRL, w_cdc_pkt, 16U + len);
    if (rc == 0) {
        for (int tries = 0; tries < 250 && !w_ctl_got; tries++) {
            (void)sdpcm_poll_rx_once();
            if (!w_ctl_got) IOSleep(2);
        }
    }
    int got = w_ctl_got;
    uint32_t rlen = w_ctl_rsp_len;
    uint32_t cstat = w_ctl_status;
    if (got && out_len && buf) {
        uint32_t cpy = (rlen < *out_len) ? rlen : *out_len;
        memcpy(buf, w_ctl_rsp, cpy);
        *out_len = cpy;
    }
    if (out_status) *out_status = got ? cstat : 0xFFFFFFFFU;
    w_unlock();
    return (rc == 0 && got) ? 0 : -2;
}

/* --- Events, Scan, WPA2-PSK, and APPLE80211 Ioctls ------------------------- */
static void wifi_post_80211_event(uint32_t code)
{
    struct kev_msg msg;
    static const char ifn[16] = "en0";
    bzero(&msg, sizeof(msg));
    msg.vendor_code  = KEV_VENDOR_APPLE;
    msg.kev_class    = 6U; /* KEV_IEEE80211_CLASS */
    msg.kev_subclass = 1U; /* KEV_IEEE80211_SUBCLASS */
    msg.event_code   = code;
    msg.dv[0].data_length = 16U;
    msg.dv[0].data_ptr = (void *)ifn;
    (void)kev_post_msg(&msg);
}

/* Post APPLE80211_M_RSSI_CHANGED (39) with the exact 16-byte LQM payload
 * expected by iOS 7.1.2 wifid (0x69446..0x69548) so SpringBoard displays real
 * Wi-Fi signal strength bars instead of stuck 1-bar rssiMin (-95 dBm). */
static void wifi_post_rssi_event(int32_t rssi, int16_t noise)
{
    struct {
        uint8_t  rssi_valid;
        uint8_t  pad0[3];
        int32_t  rssi;
        uint8_t  snr_valid;
        uint8_t  pad1;
        int16_t  snr;
        uint8_t  noise_valid;
        uint8_t  pad2;
        int16_t  noise;
    } lqm;
    struct kev_msg msg;
    static const char ifn[16] = "en0";
    if (rssi > -10 || rssi < -100) rssi = -55;
    if (noise > -40 || noise < -110) noise = -90;
    int32_t snr = rssi - (int32_t)noise;
    if (snr < 0) snr = 0;
    bzero(&lqm, sizeof(lqm));
    lqm.rssi_valid  = 1U;
    lqm.rssi        = rssi;
    lqm.snr_valid   = 1U;
    lqm.snr         = (int16_t)snr;
    lqm.noise_valid = 1U;
    lqm.noise       = noise;
    bzero(&msg, sizeof(msg));
    msg.vendor_code  = KEV_VENDOR_APPLE;
    msg.kev_class    = 6U;
    msg.kev_subclass = 1U;
    msg.event_code   = 39U; /* APPLE80211_M_RSSI_CHANGED */
    msg.dv[0].data_length = 16U;
    msg.dv[0].data_ptr    = (void *)ifn;
    msg.dv[1].data_length = sizeof(lqm);
    msg.dv[1].data_ptr    = &lqm;
    (void)kev_post_msg(&msg);
    w_rssi_ev_cnt++;
}

static void wifi_refresh_live_rssi(void)
{
    if (!sc03e_wifi_st.f2_ready || !sc03e_wifi_st.link_up) return;
    uint8_t rb[12];
    bzero(rb, sizeof(rb));
    if ((w_cur_bssid[0] | w_cur_bssid[1] | w_cur_bssid[2] |
         w_cur_bssid[3] | w_cur_bssid[4] | w_cur_bssid[5]) != 0U)
        memcpy(rb + 4U, w_cur_bssid, 6U);
    uint32_t rbl = sizeof(rb), st = 0xFFFFFFFFU;
    if (bcm_cdc_cmd(127U /* WLC_GET_RSSI */, 0, rb, sizeof(rb), &rbl, &st) == 0 && st == 0U && rbl >= 4U) {
        int32_t v = (int32_t)((uint32_t)rb[0] | ((uint32_t)rb[1] << 8) |
                              ((uint32_t)rb[2] << 16) | ((uint32_t)rb[3] << 24));
        if (v < -10 && v > -100) w_cur_rssi = v;
    }
}

static void wifi_post_dl_event(uint32_t code)
{
    struct { uint32_t if_family; uint32_t if_unit; char if_name[16]; } ned;
    struct kev_msg msg;
    bzero(&ned, sizeof(ned));
    bzero(&msg, sizeof(msg));
    ned.if_family = IFNET_FAMILY_ETHERNET;
    ned.if_unit = 0;
    ned.if_name[0] = 'e'; ned.if_name[1] = 'n';
    msg.vendor_code  = KEV_VENDOR_APPLE;
    msg.kev_class    = KEV_NETWORK_CLASS;
    msg.kev_subclass = KEV_DL_SUBCLASS;
    msg.event_code   = code;
    msg.dv[0].data_length = sizeof(ned);
    msg.dv[0].data_ptr = &ned;
    if (code == KEV_DL_LINK_ON) w_kdl_on++;
    else if (code == KEV_DL_LINK_OFF) w_kdl_off++;
    (void)kev_post_msg(&msg);
}

static void wifi_scan_merge_results(const uint8_t *sres, uint32_t srl)
{
    if (srl <= 12U) return;
    uint32_t cnt = (uint32_t)sres[8] | ((uint32_t)sres[9] << 8) |
                   ((uint32_t)sres[10] << 16) | ((uint32_t)sres[11] << 24);
    uint32_t pos = 12U;
    for (uint32_t k = 0; k < cnt && pos <= srl && srl - pos >= 84U; k++) {
        uint32_t blen = (uint32_t)sres[pos + 4U] | ((uint32_t)sres[pos + 5U] << 8) |
                        ((uint32_t)sres[pos + 6U] << 16) | ((uint32_t)sres[pos + 7U] << 24);
        if (blen < 84U || blen > srl - pos) break;
        const uint8_t *bssid = sres + pos + 8U;
        struct wifi_ap_entry *ap = NULL;
        for (uint32_t i = 0; i < w_ap_cnt; i++) {
            if (memcmp(w_aps[i].bssid, bssid, 6U) == 0) { ap = &w_aps[i]; break; }
        }
        if (!ap) {
            if (w_ap_cnt < WIFI_MAX_APS) ap = &w_aps[w_ap_cnt++];
            else {
                uint32_t worst = 0;
                for (uint32_t i = 1; i < w_ap_cnt; i++)
                    if (w_aps[i].rssi < w_aps[worst].rssi) worst = i;
                ap = &w_aps[worst];
            }
        }
        memcpy(ap->bssid, bssid, 6U);
        ap->beacon_int = (uint16_t)sres[pos + 14U] | ((uint16_t)sres[pos + 15U] << 8);
        ap->cap        = (uint16_t)sres[pos + 16U] | ((uint16_t)sres[pos + 17U] << 8);
        ap->ssid_len   = sres[pos + 18U];
        if (ap->ssid_len > 32U) ap->ssid_len = 32U;
        bzero(ap->ssid, 32U);
        memcpy(ap->ssid, sres + pos + 19U, ap->ssid_len);
        uint16_t chsp = (uint16_t)sres[pos + 72U] | ((uint16_t)sres[pos + 73U] << 8);
        ap->channel = (uint8_t)(chsp & 0xFFU);
        if (!ap->channel || ap->channel > 14U) ap->channel = 1U;
        ap->rssi  = (int16_t)((uint16_t)sres[pos + 78U] | ((uint16_t)sres[pos + 79U] << 8));
        ap->noise = (int8_t)sres[pos + 80U];
        if (!ap->noise) ap->noise = -90;
        ap->age = 0;
        ap->ie_len = 0;
        if (blen >= 124U) {
            uint16_t ieo = (uint16_t)sres[pos + 116U] | ((uint16_t)sres[pos + 117U] << 8);
            uint32_t iel = (uint32_t)sres[pos + 120U] | ((uint32_t)sres[pos + 121U] << 8) |
                           ((uint32_t)sres[pos + 122U] << 16) | ((uint32_t)sres[pos + 123U] << 24);
            if (ieo >= 84U && ieo < blen && iel > 0U) {
                if (iel > blen - ieo) iel = blen - ieo;
                if (iel > sizeof(ap->ies)) iel = sizeof(ap->ies);
                uint32_t valid_ie = 0;
                while (valid_ie + 2U <= iel) {
                    uint32_t elen = 2U + (uint32_t)sres[pos + ieo + valid_ie + 1U];
                    if (elen > iel - valid_ie) break;
                    valid_ie += elen;
                }
                memcpy(ap->ies, sres + pos + ieo, valid_ie);
                ap->ie_len = (uint16_t)valid_ie;
            }
        }
        uint32_t step = (blen + 3U) & ~3U;
        if (step < blen || step > srl - pos) break;
        pos += step;
    }
}

static uint32_t wifi_do_scan(int post_event)
{
    if (!sc03e_wifi_st.f2_ready || !w_power) return 0U;
    uint8_t dir_ssid[32];
    uint32_t dir_len = 0;
    w_state_lock();
    dir_len = w_scan_ssid_len;
    if (dir_len > 32U) dir_len = 32U;
    if (dir_len) memcpy(dir_ssid, w_scan_ssid, dir_len);
    w_scan_ssid_len = 0;
    if (!dir_len) {
        uint32_t keep = 0;
        for (uint32_t i = 0; i < w_ap_cnt; i++) {
            if (w_aps[i].age < 3U) {
                w_aps[i].age++;
                if (keep != i) w_aps[keep] = w_aps[i];
                keep++;
            }
        }
        w_ap_cnt = keep;
    }
    w_ap_idx = 0;
    w_state_unlock();

    /* Scan all 13 channels in 3 groups (1..5, 6..9, 10..13) so every WLC_SCAN_RESULTS
     * response fits safely inside w_ctl_rsp[2048] without SDPCM truncation. */
    static const uint8_t grp_start[3] = { 1U, 6U, 10U };
    static const uint8_t grp_cnt[3]   = { 5U, 4U, 4U  };
    static uint8_t sres[1960];
    int ngroups = dir_len ? 1 : 3;

    for (int g = 0; g < ngroups; g++) {
        uint8_t sp[96];
        bzero(sp, sizeof(sp));
        if (dir_len) {
            sp[0] = (uint8_t)dir_len;
            memcpy(sp + 4U, dir_ssid, dir_len);
        }
        for (unsigned i = 36U; i < 42U; i++) sp[i] = 0xFFU;
        sp[42] = 2U; sp[43] = 0U; sp[44] = 2U;
        sp[48] = 40U; sp[52] = 75U;
        for (unsigned i = 56U; i < 60U; i++) sp[i] = 0xFFU;
        uint8_t nc = dir_len ? 13U : grp_cnt[g];
        uint8_t c0 = dir_len ? 1U  : grp_start[g];
        sp[60] = nc;
        for (unsigned c = 0; c < nc; c++) {
            sp[64U + c * 2U] = (uint8_t)(c0 + c);
            sp[65U + c * 2U] = 0x10U;
        }
        uint32_t sl = 64U + (uint32_t)nc * 2U;
        if (bcm_cdc_cmd(50U /* WLC_SCAN */, 1, sp, sl, &sl, 0) != 0)
            continue;
        IOSleep(dir_len ? 550U : 380U);
        bzero(sres, sizeof(sres));
        sres[0] = (uint8_t)(sizeof(sres) & 0xFFU);
        sres[1] = (uint8_t)(sizeof(sres) >> 8);
        uint32_t srl = sizeof(sres);
        if (bcm_cdc_cmd(51U /* WLC_SCAN_RESULTS */, 0, sres, sizeof(sres), &srl, 0) == 0 && srl > 12U) {
            w_state_lock();
            wifi_scan_merge_results(sres, srl);
            w_state_unlock();
        }
    }
    w_state_lock();
    w_ap_idx = 0;
    uint32_t found = w_ap_cnt;
    sc03e_wifi_st.ap_cnt = found;
    w_state_unlock();
    if (post_event) wifi_post_80211_event(10U /* APPLE80211_M_SCAN_DONE */);
    return found;
}

/*
 * Sanitize modern WPA2/WPA3-Transition RSN IEs (id=48) for iOS 7.1.2 wifid.
 * iOS 7.1.2 wifid (_performAssociation) takes MAX(AKM suite type) across all
 * AKM suites in the RSN IE and aborts with -3900 BEFORE calling SIOCSA80211
 * ASSOCIATE if MAX(AKM) != 2 (PSK) && != 1 (EAP) (e.g., WPA3-SAE = 8,
 * PSK-SHA256 = 6, FT-PSK = 4). Rewrite any RSN IE offering WPA2-PSK (or EAP)
 * into a clean 22-byte IEEE 802.11i WPA2 RSN IE with MFP flags cleared.
 */
static uint16_t wifi_parse_rsn_akm_mask(const uint8_t *ie, uint16_t len,
                                        uint8_t grp_out[4], uint8_t *pw_out)
{
    if (len < 10U || ie[0] != 48U || ie[2] != 0x01U || ie[3] != 0x00U)
        return 0U;
    if (grp_out) memcpy(grp_out, ie + 4U, 4U);
    uint16_t p = 8U;
    uint16_t pcnt = (uint16_t)ie[p] | ((uint16_t)ie[p + 1U] << 8);
    p = (uint16_t)(p + 2U);
    uint8_t pw_type = 0x04U; /* default CCMP */
    int has_ccmp = 0, has_tkip = 0;
    for (uint16_t i = 0; i < pcnt && p + 4U <= len; i++, p = (uint16_t)(p + 4U)) {
        if (ie[p] == 0x00U && ie[p + 1U] == 0x0FU && ie[p + 2U] == 0xACU) {
            if (ie[p + 3U] == 0x04U) has_ccmp = 1;
            else if (ie[p + 3U] == 0x02U) has_tkip = 1;
        }
    }
    if (pw_out) *pw_out = has_ccmp ? 0x04U : (has_tkip ? 0x02U : pw_type);
    if (p + 2U > len) return 0U;
    uint16_t acnt = (uint16_t)ie[p] | ((uint16_t)ie[p + 1U] << 8);
    p = (uint16_t)(p + 2U);
    uint16_t mask = 0U;
    for (uint16_t i = 0; i < acnt && p + 4U <= len; i++, p = (uint16_t)(p + 4U)) {
        if (ie[p] == 0x00U && ie[p + 1U] == 0x0FU && ie[p + 2U] == 0xACU && ie[p + 3U] < 16U)
            mask |= (uint16_t)(1U << ie[p + 3U]);
    }
    return mask;
}

static int wifi_fill_scan_result(uint32_t uptr, const struct wifi_ap_entry *ap)
{
    uint8_t sr[144];
    if (copyin((user_addr_t)uptr, sr, 144U) != 0) return EFAULT;
    uint16_t max_ie = (uint16_t)sr[0x8AU] | ((uint16_t)sr[0x8BU] << 8);
    uint32_t ie_ptr = *(uint32_t *)(sr + 0x8CU);
    int16_t noise = ap->noise ? ap->noise : -90;
    int16_t rssi = ap->rssi ? ap->rssi : -55;
    bzero(sr, sizeof(sr));
    *(uint32_t *)(sr + 0x00U) = 1U;
    *(uint32_t *)(sr + 0x04U) = 1U;
    *(uint32_t *)(sr + 0x08U) = ap->channel ? ap->channel : 1U;
    *(uint32_t *)(sr + 0x0CU) = 0x0AU;
    *(int16_t  *)(sr + 0x10U) = 1;
    *(int16_t  *)(sr + 0x12U) = noise;
    *(int16_t  *)(sr + 0x14U) = (int16_t)(rssi - noise);
    *(int16_t  *)(sr + 0x16U) = rssi;
    *(uint16_t *)(sr + 0x18U) = ap->beacon_int ? ap->beacon_int : 100U;
    *(uint16_t *)(sr + 0x1AU) = ap->cap;
    memcpy(sr + 0x1CU, ap->bssid, 6U);
    sr[0x22U] = 4U;
    *(uint32_t *)(sr + 0x24U) = 1U;  *(uint32_t *)(sr + 0x28U) = 11U;
    *(uint32_t *)(sr + 0x2CU) = 24U; *(uint32_t *)(sr + 0x30U) = 54U;
    sr[0x60U] = ap->ssid_len;
    memcpy(sr + 0x61U, ap->ssid, ap->ssid_len);

    uint8_t fie[512];
    uint16_t iel = 0, lim = ap->ie_len;
    if (lim > sizeof(fie)) lim = sizeof(fie);
    uint16_t pos = 0;
    while (pos + 2U <= lim) {
        uint8_t id = ap->ies[pos];
        uint16_t elen = (uint16_t)(2U + ap->ies[pos + 1U]);
        if (pos + elen > lim) break;
        if (id == 48U) {
            uint8_t grp[4] = { 0x00U, 0x0FU, 0xACU, 0x04U };
            uint8_t pw_type = 0x04U;
            uint16_t akm_mask = wifi_parse_rsn_akm_mask(ap->ies + pos, elen, grp, &pw_type);
            if (akm_mask & ((1U << 2) | (1U << 1))) {
                uint8_t clean_rsn[22] = {
                    0x30U, 20U, 0x01U, 0x00U,
                    grp[0], grp[1], grp[2], grp[3],
                    0x01U, 0x00U, 0x00U, 0x0FU, 0xACU, pw_type,
                    0x01U, 0x00U, 0x00U, 0x0FU, 0xACU, (uint8_t)((akm_mask & (1U << 2)) ? 0x02U : 0x01U),
                    0x00U, 0x00U
                };
                if ((uint32_t)iel + 22U <= max_ie && (uint32_t)iel + 22U <= sizeof(fie)) {
                    memcpy(fie + iel, clean_rsn, 22U);
                    iel = (uint16_t)(iel + 22U);
                }
            } else if ((uint32_t)iel + elen <= max_ie && (uint32_t)iel + elen <= sizeof(fie)) {
                memcpy(fie + iel, ap->ies + pos, elen);
                iel = (uint16_t)(iel + elen);
            }
            pos = (uint16_t)(pos + elen);
            continue;
        }
        int keep = (id == 0U || id == 1U || id == 3U || id == 50U);
        if (id == 221U && elen >= 6U &&
            ap->ies[pos + 2U] == 0x00U && ap->ies[pos + 3U] == 0x50U &&
            ap->ies[pos + 4U] == 0xF2U && ap->ies[pos + 5U] == 0x01U)
            keep = 1;
        if (keep && (uint32_t)iel + elen <= max_ie && (uint32_t)iel + elen <= sizeof(fie)) {
            memcpy(fie + iel, ap->ies + pos, elen);
            iel = (uint16_t)(iel + elen);
        }
        pos = (uint16_t)(pos + elen);
    }
    if (ie_ptr && iel) (void)copyout(fie, (user_addr_t)ie_ptr, iel);
    if (iel >= 22U) w_dbg_sr_log = ((uint32_t)max_ie << 16) | (uint32_t)iel;
    sr[0x8AU] = (uint8_t)iel;
    sr[0x8BU] = (uint8_t)(iel >> 8);
    *(uint32_t *)(sr + 0x8CU) = ie_ptr;
    return copyout(sr, (user_addr_t)uptr, 144U);
}

static int wifi_install_key(uint32_t idx, uint32_t algo, uint32_t flags,
                            const uint8_t *key, uint32_t klen, const uint8_t ea[6])
{
    uint8_t wk[164];
    bzero(wk, sizeof(wk));
    if (klen > 32U) klen = 32U;
    *(uint32_t *)(wk + 0U) = idx;
    *(uint32_t *)(wk + 4U) = klen;
    memcpy(wk + 8U, key, klen);
    *(uint32_t *)(wk + 112U) = algo;
    *(uint32_t *)(wk + 116U) = flags;
    if (ea) memcpy(wk + 156U, ea, 6U);
    uint32_t l = sizeof(wk), st = 0xFFFFFFFFU;
    int rc = bcm_cdc_cmd(45U /* WLC_SET_KEY */, 1, wk, sizeof(wk), &l, &st);
    if (rc != 0 || st != 0U) {
        uint8_t iv[9 + 164];
        memcpy(iv, "wsec_key", 9U);
        memcpy(iv + 9U, wk, 164U);
        uint32_t ivl = sizeof(iv), st2 = 0xFFFFFFFFU;
        rc = bcm_cdc_cmd(263U, 1, iv, sizeof(iv), &ivl, &st2);
        st = (st << 16) | (st2 & 0xFFFFU);
    }
    return (rc == 0 && (st & 0xFFFFU) == 0U) ? 0 : -1;
}

static int wifi_send_eapol(const uint8_t dst[6], const uint8_t *eapol, uint32_t elen)
{
    if (elen > 400U) return -1;
    uint8_t bdc[4 + 14 + 400];
    bdc[0] = 0x20U; bdc[1] = bdc[2] = bdc[3] = 0U;
    memcpy(bdc + 4U, dst, 6U);
    memcpy(bdc + 10U, (const void *)sc03e_wifi_st.mac, 6U);
    bdc[16] = 0x88U; bdc[17] = 0x8EU;
    memcpy(bdc + 18U, eapol, elen);
    w_lock();
    int rc = sdpcm_tx_frame(SDPCM_CH_DATA, bdc, 18U + elen);
    w_dbg_eapol_tx++;
    w_unlock();
    return rc;
}

static int wpa_mac_nonzero(const uint8_t a[6]) { return (a[0]|a[1]|a[2]|a[3]|a[4]|a[5]) != 0U; }
static int wpa_bytes_eq(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint8_t diff = 0;
    for (uint32_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0U;
}
static int wpa_replay_gt(const uint8_t a[8], const uint8_t b[8])
{
    for (int i = 0; i < 8; i++) if (a[i] != b[i]) return a[i] > b[i];
    return 0;
}

static uint32_t wifi_get_txframe_cnt(void)
{
    uint8_t cb[64];
    bzero(cb, sizeof(cb));
    memcpy(cb, "counters", 9U);
    uint32_t cl = sizeof(cb), st = 0xFFFFFFFFU;
    if (bcm_cdc_cmd(262U, 0, cb, sizeof(cb), &cl, &st) == 0 && st == 0U && cl >= 12U) {
        return (uint32_t)cb[4] | ((uint32_t)cb[5] << 8) |
               ((uint32_t)cb[6] << 16) | ((uint32_t)cb[7] << 24);
    }
    return 0xFFFFFFFFU;
}

static void wifi_process_eapol(void)
{
    for (;;) {
        uint8_t pkt[512];
        uint32_t elen = 0;
        w_state_lock();
        if (w_wpa_eapol_tail != w_wpa_eapol_head) {
            uint32_t slot = w_wpa_eapol_tail & 1U;
            elen = w_wpa_eapol_qlen[slot];
            if (elen > sizeof(pkt)) elen = sizeof(pkt);
            memcpy(pkt, w_wpa_eapol_q[slot], elen);
            w_wpa_eapol_tail++;
        }
        w_state_unlock();
        if (!elen) return;
        if (!w_wpa_active || elen < 14U + 99U) { w_dbg_eap_drop |= 1U; continue; }
        const uint8_t *src = pkt + 6;
        const uint8_t *ep  = pkt + 14;
        uint32_t ep_avail = elen - 14U;
        memcpy(w_dbg_ep_snip, ep, 8U);
        if (ep[1] != 3U) { w_dbg_eap_drop |= 2U; continue; }
        uint16_t body_len = ((uint16_t)ep[2] << 8) | ep[3];
        uint32_t ep_len = 4U + (uint32_t)body_len;
        if (ep_len > ep_avail || ep_len < 99U) { w_dbg_eap_drop |= 4U; continue; }
        uint8_t desc_type = ep[4];
        uint16_t kinfo = ((uint16_t)ep[5] << 8) | ep[6];
        uint16_t kd_len = ((uint16_t)ep[97] << 8) | ep[98];
        if (99U + (uint32_t)kd_len > ep_len) { w_dbg_eap_drop |= 8U; continue; }
        uint16_t kver = kinfo & 0x0007U;
        if (kver != 2U) { w_dbg_eap_drop |= 16U; continue; }
        int is_pw = (kinfo & 0x0008U) != 0, is_ack = (kinfo & 0x0080U) != 0;
        int is_mic = (kinfo & 0x0100U) != 0, is_sec = (kinfo & 0x0200U) != 0;
        int is_enc = (kinfo & 0x1000U) != 0;

        if (is_pw && is_ack && !is_mic) {
            if (w_wpa_done) { w_dbg_eap_drop |= 32U; continue; }
            if (wpa_mac_nonzero(w_cur_bssid) && !wpa_bytes_eq(src, w_cur_bssid, 6U))
                w_dbg_eap_drop |= 64U; /* log mismatch, but trust live AP src MAC */
            w_dbg_m1_ki = ((uint32_t)desc_type << 16) | (uint32_t)kinfo;
            struct wpa_sha1_ctx sc;
            uint8_t seed[48], d0[20], d1[20];
            uint32_t t = (uint32_t)mach_absolute_time();
            uint32_t ctr = ++w_wpa_nonce_ctr;
            for (int i = 0; i < 4; i++) seed[i] = (uint8_t)(t >> (i * 8));
            for (int i = 0; i < 4; i++) seed[4 + i] = (uint8_t)(ctr >> (i * 8));
            memcpy(seed + 8, (const void *)sc03e_wifi_st.mac, 6U);
            memcpy(seed + 14, ep + 17, 32U);
            seed[46] = 0U; seed[47] = 1U;
            wpa_sha1_init(&sc); wpa_sha1_update(&sc, seed, 47U); wpa_sha1_final(&sc, d0);
            seed[46] = 1U;
            wpa_sha1_init(&sc); wpa_sha1_update(&sc, seed, 48U); wpa_sha1_final(&sc, d1);
            memcpy(w_wpa_snonce, d0, 20U);
            memcpy(w_wpa_snonce + 20, d1, 12U);
            memcpy(w_wpa_anonce, ep + 17, 32U);
            memcpy(w_wpa_bssid, src, 6U);
            w_wpa_m1_seen = 1;
            wpa_derive_ptk(w_wpa_pmk, src, (const uint8_t *)sc03e_wifi_st.mac, ep + 17, w_wpa_snonce, w_wpa_ptk);

            {
                uint8_t ieb[256];
                bzero(ieb, sizeof(ieb));
                memcpy(ieb, "assoc_req_ies", 14U);
                uint32_t iel = sizeof(ieb), ie_st = 0xFFFFFFFFU;
                int ierc = bcm_cdc_cmd(262U, 0, ieb, sizeof(ieb), &iel, &ie_st);
                w_dbg_ie_st = (ierc == 0) ? ie_st : 0xDEAD0000U;
                w_dbg_ie_len = iel;
                w_dbg_ie_found = 0U;
                if (ierc == 0 && ie_st == 0U) {
                    uint32_t p = 0;
                    while (p + 2U <= iel) {
                        uint8_t tag = ieb[p], tl = ieb[p + 1U];
                        if (p + 2U + tl > iel) break;
                        if (tag == 0x30U && (uint32_t)tl + 2U <= sizeof(w_wpa_rsnie)) {
                            w_wpa_rsnie_len = (uint32_t)tl + 2U;
                            memcpy(w_wpa_rsnie, ieb + p, w_wpa_rsnie_len);
                            w_dbg_ie_found = 1U;
                            break;
                        }
                        p += 2U + tl;
                    }
                }
            }

            uint32_t m2_len = 99U + w_wpa_rsnie_len;
            uint8_t m2[160];
            bzero(m2, sizeof(m2));
            m2[0] = ep[0]; m2[1] = 3U;
            m2[2] = (uint8_t)((m2_len - 4U) >> 8); m2[3] = (uint8_t)(m2_len - 4U);
            m2[4] = desc_type;
            uint16_t m2_ki = kver | 0x0108U;
            m2[5] = (uint8_t)(m2_ki >> 8); m2[6] = (uint8_t)m2_ki;
            memcpy(m2 + 9, ep + 9, 8U);
            memcpy(m2 + 17, w_wpa_snonce, 32U);
            m2[97] = (uint8_t)(w_wpa_rsnie_len >> 8); m2[98] = (uint8_t)w_wpa_rsnie_len;
            memcpy(m2 + 99, w_wpa_rsnie, w_wpa_rsnie_len);
            uint8_t mic[20];
            wpa_hmac_sha1(w_wpa_ptk, 16U, m2, m2_len, mic);
            memcpy(m2 + 81, mic, 16U);
            w_dbg_txf0 = wifi_get_txframe_cnt();
            w_dbg_m2_rc = (uint32_t)wifi_send_eapol(src, m2, m2_len);
            IOSleep(40);
            w_dbg_txf1 = wifi_get_txframe_cnt();
            continue;
        }

        if (is_pw && is_ack && is_mic) {
            w_dbg_m3_seen++;
            if (!w_wpa_m1_seen || w_wpa_done) { w_dbg_m3_why = 1U; continue; }
            if (!wpa_bytes_eq(src, w_wpa_bssid, 6U) || !wpa_bytes_eq(ep + 17, w_wpa_anonce, 32U)) { w_dbg_m3_why = 2U; continue; }
            if (w_wpa_replay_valid && !wpa_replay_gt(ep + 9, w_wpa_replay)) { w_dbg_m3_why = 3U; continue; }
            uint8_t chk[512], mic[20];
            memcpy(chk, ep, ep_len);
            bzero(chk + 81, 16U);
            wpa_hmac_sha1(w_wpa_ptk, 16U, chk, ep_len, mic);
            if (!wpa_bytes_eq(mic, ep + 81, 16U)) { w_dbg_m3_why = 4U; continue; }
            uint8_t gtk[32]; uint32_t gtk_len = 0, gtk_id = 0;
            if (is_enc) {
                if (kd_len < 24U || kd_len > 320U) { w_dbg_m3_why = 5U; continue; }
                uint8_t plain[320];
                if (wpa_aes_unwrap(w_wpa_ptk + 16, ep + 99, kd_len, plain) != 0) { w_dbg_m3_why = 6U; continue; }
                uint32_t plen = (uint32_t)kd_len - 8U, p = 0;
                while (p + 2U <= plen) {
                    uint8_t tag = plain[p], tl = plain[p + 1U];
                    if (tag == 0xDDU && tl == 0U) break;
                    if (p + 2U + tl > plen) break;
                    if (tag == 0xDDU && tl >= 8U &&
                        plain[p + 2U] == 0x00U && plain[p + 3U] == 0x0FU &&
                        plain[p + 4U] == 0xACU && plain[p + 5U] == 0x01U) {
                        gtk_id = plain[p + 6U] & 0x03U;
                        gtk_len = (uint32_t)tl - 6U;
                        if (gtk_len > 32U) gtk_len = 32U;
                        memcpy(gtk, plain + p + 8U, gtk_len);
                    }
                    p += 2U + tl;
                }
            }
            uint8_t m4[99];
            bzero(m4, sizeof(m4));
            m4[0] = 1U; m4[1] = 3U; m4[2] = 0U; m4[3] = 95U; m4[4] = desc_type;
            uint16_t m4_ki = kver | 0x0308U;
            m4[5] = (uint8_t)(m4_ki >> 8); m4[6] = (uint8_t)m4_ki;
            memcpy(m4 + 9, ep + 9, 8U);
            wpa_hmac_sha1(w_wpa_ptk, 16U, m4, 99U, mic);
            memcpy(m4 + 81, mic, 16U);
            wifi_send_eapol(src, m4, 99U);
            IOSleep(20);
            memcpy(w_cur_bssid, src, 6U);
            if (wifi_install_key(0U, 4U, 2U, w_wpa_ptk + 32, 16U, src) != 0) { w_dbg_key_rc = 1U; continue; }
            if (gtk_len >= 16U) {
                uint8_t z6[6] = { 0 };
                if (wifi_install_key(gtk_id, (gtk_len == 16U) ? 4U : 2U, 2U, gtk, gtk_len, z6) != 0) { w_dbg_key_rc = 2U; continue; }
            }
            w_dbg_key_rc = 0U;
            memcpy(w_wpa_replay, ep + 9, 8U);
            w_wpa_replay_valid = 1;
            w_wpa_done = 1;
            sc03e_wifi_st.link_up = 1U;
            continue;
        }

        if (!is_pw && is_ack && is_mic && is_sec && w_wpa_done) {
            if (!wpa_bytes_eq(src, w_wpa_bssid, 6U)) continue;
            if (!w_wpa_replay_valid || !wpa_replay_gt(ep + 9, w_wpa_replay)) continue;
            uint8_t chk[512], mic[20];
            memcpy(chk, ep, ep_len);
            bzero(chk + 81, 16U);
            wpa_hmac_sha1(w_wpa_ptk, 16U, chk, ep_len, mic);
            if (!wpa_bytes_eq(mic, ep + 81, 16U)) continue;
            if (!is_enc || kd_len < 24U || kd_len > 320U) continue;
            uint8_t plain[320];
            if (wpa_aes_unwrap(w_wpa_ptk + 16, ep + 99, kd_len, plain) != 0) continue;
            int installed = 0;
            uint32_t plen = (uint32_t)kd_len - 8U, p = 0;
            while (p + 2U <= plen) {
                uint8_t tag = plain[p], tl = plain[p + 1U];
                if (tag == 0xDDU && tl == 0U) break;
                if (p + 2U + tl > plen) break;
                if (tag == 0xDDU && tl >= 8U &&
                    plain[p + 2U] == 0x00U && plain[p + 3U] == 0x0FU &&
                    plain[p + 4U] == 0xACU && plain[p + 5U] == 0x01U) {
                    uint32_t gid = plain[p + 6U] & 0x03U;
                    uint32_t gl = (uint32_t)tl - 6U;
                    if (gl >= 16U && gl <= 32U) {
                        uint8_t z6[6] = { 0 };
                        if (wifi_install_key(gid, (gl == 16U) ? 4U : 2U, 2U, plain + p + 8U, gl, z6) == 0)
                            installed = 1;
                    }
                }
                p += 2U + tl;
            }
            if (!installed) continue;
            memcpy(w_wpa_replay, ep + 9, 8U);
            uint8_t gm2[99];
            bzero(gm2, sizeof(gm2));
            gm2[0] = ep[0]; gm2[1] = 3U; gm2[2] = 0U; gm2[3] = 95U; gm2[4] = desc_type;
            uint16_t gki = kver | 0x0300U;
            gm2[5] = (uint8_t)(gki >> 8); gm2[6] = (uint8_t)gki;
            memcpy(gm2 + 9, ep + 9, 8U);
            wpa_hmac_sha1(w_wpa_ptk, 16U, gm2, 99U, mic);
            memcpy(gm2 + 81, mic, 16U);
            wifi_send_eapol(src, gm2, 99U);
        }
    }
}

static int wifi_directed_scan_ssid(const uint8_t *ssid, uint32_t slen, uint32_t chan)
{
    if (!sc03e_wifi_st.f2_ready || !ssid || !slen || slen > 32U) return 0;
    uint8_t sp[96];
    bzero(sp, sizeof(sp));
    sp[0] = (uint8_t)slen;
    memcpy(sp + 4U, ssid, slen);
    for (unsigned i = 36U; i < 42U; i++) sp[i] = 0xFFU;
    sp[42] = 2U; sp[43] = 0U; sp[44] = (chan >= 1U && chan <= 14U) ? 4U : 2U;
    sp[48] = (chan >= 1U && chan <= 14U) ? 100U : 60U;
    sp[52] = 80U;
    for (unsigned i = 56U; i < 60U; i++) sp[i] = 0xFFU;
    uint8_t nc = 0U;
    if (chan >= 1U && chan <= 14U) {
        sp[64] = (uint8_t)chan; sp[65] = 0x10U;
        nc = 1U;
    } else {
        for (unsigned c = 0; c < 13U; c++) {
            sp[64U + c * 2U] = (uint8_t)(1U + c);
            sp[65U + c * 2U] = 0x10U;
        }
        nc = 13U;
    }
    sp[60] = nc;
    uint32_t sl = 64U + (uint32_t)nc * 2U;
    if (bcm_cdc_cmd(50U /* WLC_SCAN */, 1, sp, sl, &sl, 0) != 0)
        return 0;
    IOSleep(nc == 1U ? 260U : 950U);
    static uint8_t dsres[1960];
    bzero(dsres, sizeof(dsres));
    dsres[0] = (uint8_t)(sizeof(dsres) & 0xFFU);
    dsres[1] = (uint8_t)(sizeof(dsres) >> 8);
    uint32_t srl = sizeof(dsres);
    if (bcm_cdc_cmd(51U /* WLC_SCAN_RESULTS */, 0, dsres, sizeof(dsres), &srl, 0) == 0 && srl > 12U) {
        w_state_lock();
        wifi_scan_merge_results(dsres, srl);
        w_state_unlock();
        return 1;
    }
    return 0;
}

static void wifi_handle_link_lost(void)
{
    int need_notify = 0;
    int need_dl_off = 0;
    w_state_lock();
    if (sc03e_wifi_st.link_up || w_cur_ssid_len > 0U || w_kdl_on > w_kdl_off)
        need_notify = 1;
    if (w_kdl_on > w_kdl_off)
        need_dl_off = 1;
    sc03e_wifi_st.link_up = 0U;
    w_cur_ssid_len = 0U;
    bzero(w_cur_ssid, 32U);
    bzero(w_cur_bssid, 6U);
    w_wpa_active = w_wpa_expected = w_wpa_done = w_wpa_m1_seen = w_wpa_replay_valid = 0;
    w_assoc_result = 0U;
    w_state_unlock();
    if (need_notify) {
        w_link_lost_cnt++;
        wifi_post_80211_event(3U); /* APPLE80211_M_BSSID_CHANGED */
        wifi_post_80211_event(4U); /* APPLE80211_M_LINK_CHANGED */
        if (need_dl_off)
            wifi_post_dl_event(KEV_DL_LINK_OFF);
        kprintf("SC03E WIFI link lost notified cnt=%u kdl=%u/%u\n",
            (unsigned)w_link_lost_cnt, (unsigned)w_kdl_on, (unsigned)w_kdl_off);
    }
}

static int wifi_do_associate(const uint8_t *ad, uint32_t ad_len)
{
    if (!sc03e_wifi_st.f2_ready || ad_len < 56U) return EINVAL;
    w_in_assoc = 1U;
    w_link_lost_pending = 0U;
    uint16_t auth_lo = (uint16_t)ad[6] | ((uint16_t)ad[7] << 8);
    uint16_t auth_hi = (uint16_t)ad[8] | ((uint16_t)ad[9] << 8);
    uint32_t slen = (uint32_t)ad[12] | ((uint32_t)ad[13] << 8) |
                    ((uint32_t)ad[14] << 16) | ((uint32_t)ad[15] << 24);
    if (slen > 32U) slen = 32U;
    w_cur_ssid_len = slen;
    bzero(w_cur_ssid, 32U);
    memcpy(w_cur_ssid, ad + 16U, slen);
    memcpy(w_cur_bssid, ad + 48U, 6U);
    uint32_t was_up = sc03e_wifi_st.link_up;
    int need_dl_off = (w_kdl_on > w_kdl_off);
    w_auth_lower = auth_lo; w_auth_upper = auth_hi;
    sc03e_wifi_st.link_up = 0U;
    w_assoc_result = 0xFFFFU; /* wifid 0x6b4ea in-progress sentinel */
    if (was_up || need_dl_off) {
        wifi_post_80211_event(3U);
        wifi_post_80211_event(4U);
        if (need_dl_off)
            wifi_post_dl_event(KEV_DL_LINK_OFF);
        IOSleep(60);
    }
    w_wpa_active = w_wpa_expected = w_wpa_done = w_wpa_m1_seen = w_wpa_replay_valid = w_assoc_fail = 0;
    w_state_lock();
    w_wpa_eapol_head = w_wpa_eapol_tail = 0U;
    uint8_t grp_cipher[4] = { 0x00U, 0x0FU, 0xACU, 0x04U };
    int want_bssid = wpa_mac_nonzero(w_cur_bssid);
    const struct wifi_ap_entry *best = 0;
    for (uint32_t i = 0; i < w_ap_cnt; i++) {
        if (want_bssid && wpa_bytes_eq(w_aps[i].bssid, w_cur_bssid, 6U)) { best = &w_aps[i]; break; }
        if (!best && w_aps[i].ssid_len == slen && wpa_bytes_eq(w_aps[i].ssid, w_cur_ssid, slen)) best = &w_aps[i];
    }
    w_dbg_assoc_cnt++;
    w_dbg_ad_len = ad_len;
    w_dbg_klen = 0; w_dbg_m3_seen = 0; w_dbg_key_rc = 99U; w_dbg_ssid_st = 0xFFFFFFFFU;
    if (ad_len >= 78U) memcpy(w_dbg_ad_snip, ad + 54U, 24U);
    int has_rsn = 0;
    uint8_t pw_type = 0x04U;
    uint32_t matched_chan = 0U;
    if (best) {
        matched_chan = best->channel;
        w_cur_chan = best->channel;
        w_cur_rssi = best->rssi;
        if (!want_bssid) memcpy(w_cur_bssid, best->bssid, 6U);
        uint16_t pos = 0;
        while (pos + 2U <= best->ie_len) {
            uint8_t id = best->ies[pos], tl = best->ies[pos + 1U];
            if (pos + 2U + tl > best->ie_len) break;
            if (id == 48U && tl >= 6U) {
                has_rsn = 1;
                (void)wifi_parse_rsn_akm_mask(best->ies + pos, (uint16_t)(2U + tl), grp_cipher, &pw_type);
                break;
            }
            pos = (uint16_t)(pos + 2U + tl);
        }
    }
    w_state_unlock();

    /* Use exact pairwise cipher (4=AES-CCMP, 2=TKIP) instead of 6 (TKIP|AES),
     * so BCM4334 emits a single-cipher 22-byte RSN IE in AssocReq matching M2! */
    uint32_t wsec_val = (pw_type == 0x02U) ? 2U : 4U;
    uint32_t wsec = 0, wpa_auth = 0;
    if (auth_hi & 0x818U) { wsec = wsec_val; wpa_auth = 0x80U; }
    else if (auth_hi & 0x06U) { wsec = wsec_val; wpa_auth = has_rsn ? 0x80U : 0x04U; }
    else if (auth_hi != 0U && has_rsn) { wsec = wsec_val; wpa_auth = 0x80U; }

    if (wpa_auth && ad_len >= 104U) {
        uint32_t klen = (uint32_t)ad[60] | ((uint32_t)ad[61] << 8) |
                        ((uint32_t)ad[62] << 16) | ((uint32_t)ad[63] << 24);
        const uint8_t *pmk_src = ad + 72U;
        if (klen != 32U && ad_len >= 108U) {
            /* Also check alternate apple80211_key packing (key_len at +64, key at +76 or +68) */
            uint32_t klen2 = (uint32_t)ad[64] | ((uint32_t)ad[65] << 8) |
                             ((uint32_t)ad[66] << 16) | ((uint32_t)ad[67] << 24);
            if (klen2 == 32U) { klen = 32U; pmk_src = ad + 76U; }
        }
        w_dbg_klen = klen;
        if (klen == 32U) {
            uint8_t rsn_tail[14] = {
                0x01,0x00, 0x00,0x0f,0xac,pw_type, 0x01,0x00, 0x00,0x0f,0xac,0x02, 0x00,0x00
            };
            memcpy(w_wpa_pmk, pmk_src, 32U);
            w_wpa_rsnie[0] = 0x30U; w_wpa_rsnie[1] = 20U;
            w_wpa_rsnie[2] = 0x01U; w_wpa_rsnie[3] = 0x00U;
            memcpy(w_wpa_rsnie + 4, grp_cipher, 4U);
            memcpy(w_wpa_rsnie + 8, rsn_tail, 14U);
            w_wpa_rsnie_len = 22U;
            w_wpa_active = 1;
            w_wpa_expected = 1;
        }
    }

    /* Disassociate cleanly from any previous BSS and drain stale events first! */
    {
        uint8_t d4[4] = { 0 }; uint32_t dl = 4U;
        (void)bcm_cdc_cmd(52U /* WLC_DISASSOC */, 1, d4, 0U, &dl, 0);
        IOSleep(100);
        w_lock();
        for (int r = 0; r < 16 && sdpcm_poll_rx_once(); r++) ;
        w_unlock();
        w_state_lock();
        w_wpa_eapol_head = w_wpa_eapol_tail = 0U;
        w_state_unlock();
        w_assoc_fail = 0;
        w_dbg_eap_drop = 0U;
    }

    /* Keep radio fully awake during association + 4-way handshake */
    {
        uint8_t pm0[4] = { 0, 0, 0, 0 }; uint32_t pml = 4U;
        (void)bcm_cdc_cmd(86U, 1, pm0, 4U, &pml, 0);
    }
    uint8_t b4[4] = { 1U, 0, 0, 0 }; uint32_t l4 = 4U;
    (void)bcm_cdc_cmd(20U, 1, b4, 4U, &l4, 0);
    b4[0] = (auth_lo == 2U) ? 1U : 0U; l4 = 4U;
    (void)bcm_cdc_cmd(22U, 1, b4, 4U, &l4, 0);
    b4[0] = (uint8_t)wsec; l4 = 4U;
    (void)bcm_cdc_cmd(134U, 1, b4, 4U, &l4, 0);
    b4[0] = (uint8_t)wpa_auth; l4 = 4U;
    (void)bcm_cdc_cmd(165U, 1, b4, 4U, &l4, 0);
    {
        uint8_t sw[16]; bzero(sw, sizeof(sw)); memcpy(sw, "sup_wpa", 8U);
        uint32_t swl = 12U; (void)bcm_cdc_cmd(263U, 1, sw, swl, &swl, 0);
    }
    {
        uint8_t wr[20]; bzero(wr, sizeof(wr)); memcpy(wr, "wsec_restrict", 14U);
        wr[14] = (uint8_t)(wpa_auth ? 1U : 0U);
        uint32_t wrl = 18U; (void)bcm_cdc_cmd(263U, 1, wr, wrl, &wrl, 0);
    }
    {
        uint8_t mf[8]; bzero(mf, sizeof(mf)); memcpy(mf, "mfp", 4U);
        uint32_t mfl = 8U; (void)bcm_cdc_cmd(263U, 1, mf, mfl, &mfl, 0);
    }
    {
        uint8_t ro[16]; bzero(ro, sizeof(ro)); memcpy(ro, "roam_off", 9U);
        ro[9] = 1U;
        uint32_t rol = 13U; (void)bcm_cdc_cmd(263U, 1, ro, rol, &rol, 0);
    }

    /* BCM4334B2 does not implement WLC_SET_VAR "join" (-20 BCME_UNSUPPORTED),
     * so go straight to WLC_SET_SSID (26). If the firmware cache missed the AP
     * (WLC_E_SET_SSID status=3 NO_NETWORKS or timeout before M1), do a fast
     * directed scan on the AP's channel (attempt 1) and a full 13ch scan
     * (attempt 2) before giving up. */
    int rc = -1, linked = 0;
    uint32_t ssid_st = 0xFFFFFFFFU;
    for (int attempt = 0; attempt < 3 && !linked; attempt++) {
        if (attempt >= 1) {
            w_dbg_retry_cnt++;
            w_assoc_fail = 0;
            w_wpa_m1_seen = 0;
            w_wpa_replay_valid = 0;
            w_state_lock();
            w_wpa_eapol_head = w_wpa_eapol_tail = 0U;
            w_state_unlock();
            uint32_t sc_ch = (attempt == 1) ? matched_chan : 0U;
            (void)wifi_directed_scan_ssid(w_cur_ssid, slen, sc_ch);
            uint8_t d4[4] = { 0 }; uint32_t dl = 4U;
            (void)bcm_cdc_cmd(52U, 1, d4, 0U, &dl, 0);
            IOSleep(40);
            b4[0] = 1U; l4 = 4U; (void)bcm_cdc_cmd(20U, 1, b4, 4U, &l4, 0);
            b4[0] = (auth_lo == 2U) ? 1U : 0U; l4 = 4U; (void)bcm_cdc_cmd(22U, 1, b4, 4U, &l4, 0);
            b4[0] = (uint8_t)wsec; l4 = 4U; (void)bcm_cdc_cmd(134U, 1, b4, 4U, &l4, 0);
            b4[0] = (uint8_t)wpa_auth; l4 = 4U; (void)bcm_cdc_cmd(165U, 1, b4, 4U, &l4, 0);
        }
        uint8_t ssid_req[36]; bzero(ssid_req, sizeof(ssid_req));
        ssid_req[0] = (uint8_t)slen;
        memcpy(ssid_req + 4U, w_cur_ssid, slen);
        uint32_t srl = sizeof(ssid_req);
        ssid_st = 0xFFFFFFFFU;
        rc = bcm_cdc_cmd(26U /* WLC_SET_SSID */, 1, ssid_req, sizeof(ssid_req), &srl, &ssid_st);
        w_dbg_join_st = (uint32_t)attempt;
        w_dbg_ssid_st = ssid_st;
        if (rc != 0) continue;
        int max_tries = (attempt == 0) ? 350 : 500;
        for (int tries = 0; tries < max_tries; tries++) {
            w_lock();
            for (int r = 0; r < 12 && sdpcm_poll_rx_once(); r++) ;
            w_unlock();
            if (w_wpa_eapol_tail != w_wpa_eapol_head) wifi_process_eapol();
            if (w_assoc_fail) break;
            if (w_wpa_active) {
                if (w_wpa_done) { linked = 1; break; }
            } else if (sc03e_wifi_st.link_up || (tries % 15) == 14) {
                uint8_t bss[6] = { 0 }; uint32_t bl = 6U, bss_st = 0xFFFFFFFFU;
                if (bcm_cdc_cmd(23U, 0, bss, 6U, &bl, &bss_st) == 0 && bss_st == 0U && wpa_mac_nonzero(bss)) {
                    memcpy(w_cur_bssid, bss, 6U);
                    linked = 1; break;
                }
            }
            IOSleep(10);
        }
        if (linked || w_wpa_m1_seen) break; /* Don't wipe an in-progress EAPOL handshake */
    }
    kprintf("SC03E WIFI assoc linked=%d auth=%u/%u adlen=%u klen=%u act=%d st=%u eapol=%u/%u m1=%d m3=%u done=%d fail=%d key=%u\n",
        linked, (unsigned)auth_lo, (unsigned)auth_hi, (unsigned)ad_len, (unsigned)w_dbg_klen,
        w_wpa_active, (unsigned)w_dbg_ssid_st, (unsigned)w_dbg_eapol_rx, (unsigned)w_dbg_eapol_tx,
        w_wpa_m1_seen, (unsigned)w_dbg_m3_seen, w_wpa_done, w_assoc_fail, (unsigned)w_dbg_key_rc);
    if (linked) {
        if (wpa_mac_nonzero(w_wpa_bssid))
            memcpy(w_cur_bssid, w_wpa_bssid, 6U);
        /* Guarantee balanced LINK_OFF before LINK_ON so IPConfiguration and
         * SpringBoard status bar always see a clean link-up transition. */
        if (w_kdl_on > w_kdl_off) {
            wifi_post_dl_event(KEV_DL_LINK_OFF);
            IOSleep(40);
        }
        sc03e_wifi_st.link_up = 1U;
        w_assoc_result = 1U;
        if (w_en0)
            ifnet_set_flags(w_en0, IFF_UP | IFF_RUNNING, IFF_UP | IFF_RUNNING);
        wifi_refresh_live_rssi();
        wifi_post_80211_event(9U);
        wifi_post_80211_event(3U);
        wifi_post_80211_event(4U);
        wifi_post_dl_event(KEV_DL_LINK_ON);
        wifi_post_rssi_event(w_cur_rssi, -90);
        w_link_lost_pending = 0U;
        w_in_assoc = 0U;
        return 0;
    }
    w_wpa_active = 0;
    w_cur_ssid_len = 0U;
    bzero(w_cur_ssid, 32U);
    bzero(w_cur_bssid, 6U);
    w_assoc_result = 9U;
    wifi_post_80211_event(9U);
    wifi_post_80211_event(3U);
    wifi_post_80211_event(4U);
    if (w_kdl_on > w_kdl_off)
        wifi_post_dl_event(KEV_DL_LINK_OFF);
    w_link_lost_pending = 0U;
    w_in_assoc = 0U;
    return EIO;
}

struct sc03e_apple80211req {
    char     ifname[16];
    int32_t  req_type;
    int32_t  req_val;
    uint32_t req_len;
    uint32_t req_data;
};

static int wifi_handle_a80211(struct sc03e_apple80211req *req, int is_set)
{
    int32_t t = req->req_type;
    int rc = 0;
    uint8_t tmp[512];
    bzero(tmp, sizeof(tmp));

    if (!is_set) {
        if (t != 11 && t != 13 && t != 16 && t != 17 && t != 19 && t != 9 && t != 1) {
            w_dbg_get_hist[w_dbg_get_idx & 7U] = (uint32_t)t;
            w_dbg_get_idx++;
        }
        switch (t) {
        case 1: /* SSID */
            if (!sc03e_wifi_st.link_up || !w_cur_ssid_len) { rc = ENXIO; break; }
            if (req->req_len > w_cur_ssid_len) req->req_len = w_cur_ssid_len;
            if (req->req_data && req->req_len) rc = copyout(w_cur_ssid, (user_addr_t)req->req_data, req->req_len);
            break;
        case 2: /* AUTH_TYPE */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = w_auth_lower; *(uint32_t *)(tmp + 8) = w_auth_upper;
            if (req->req_data && req->req_len >= 12U) rc = copyout(tmp, (user_addr_t)req->req_data, 12U);
            break;
        case 4: /* CHANNEL */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 1U;
            *(uint32_t *)(tmp + 8) = w_cur_chan; *(uint32_t *)(tmp + 12) = 0x0AU;
            if (req->req_data && req->req_len >= 16U) rc = copyout(tmp, (user_addr_t)req->req_data, 16U);
            break;
        case 5: case 18: case 32: case 37: case 50: case 54: case 57:
            req->req_val = (t == 54) ? 1 : 0;
            break;
        case 6: /* PROTMODE */
            *(uint32_t *)(tmp + 0) = 1U;
            if (req->req_data && req->req_len >= 12U) rc = copyout(tmp, (user_addr_t)req->req_data, 12U);
            break;
        case 7: /* TXPOWER */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 15U; *(uint32_t *)(tmp + 8) = 1U;
            if (req->req_data && req->req_len >= 12U) rc = copyout(tmp, (user_addr_t)req->req_data, 12U);
            break;
        case 8: /* RATE */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 1U; *(uint32_t *)(tmp + 8) = 54U;
            if (req->req_data && req->req_len >= 12U)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 24U ? req->req_len : 24U);
            break;
        case 9: /* BSSID */
            if (!sc03e_wifi_st.link_up) { rc = ENOTCONN; break; }
            if (req->req_data && req->req_len >= 6U) rc = copyout(w_cur_bssid, (user_addr_t)req->req_data, 6U);
            break;
        case 11: /* SCAN_RESULT */
            if (!req->req_data || req->req_len < 144U) { rc = EINVAL; break; }
            {
                struct wifi_ap_entry snap; int have = 0;
                w_state_lock();
                if (w_ap_idx < w_ap_cnt) { snap = w_aps[w_ap_idx++]; have = 1; }
                w_state_unlock();
                if (!have) { rc = EIO; break; }
                rc = wifi_fill_scan_result(req->req_data, &snap);
            }
            break;
        case 12: /* CARD_CAPABILITIES (iOS 7.1.2 wifid reads raw bitmask directly, NO version header) */
            tmp[0] = 0x6FU; tmp[1] = 0xE7U; tmp[2] = 0x3FU;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 224U ? req->req_len : 224U);
            break;
        case 13: req->req_val = sc03e_wifi_st.link_up ? 4 : 0; break;
        case 14: /* PHY_MODE */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 0x1EU; *(uint32_t *)(tmp + 8) = 0x14U;
            if (req->req_data && req->req_len >= 12U) rc = copyout(tmp, (user_addr_t)req->req_data, 12U);
            break;
        case 15: req->req_val = 1; break;
        case 16: case 17: /* RSSI / NOISE */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 1U; *(uint32_t *)(tmp + 8) = 1U;
            *(int32_t *)(tmp + 12) = (t == 16) ? w_cur_rssi : -90;
            *(int32_t *)(tmp + 28) = (t == 16) ? w_cur_rssi : -90;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 52U ? req->req_len : 52U);
            break;
        case 19: /* POWER */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 1U; *(uint32_t *)(tmp + 8) = w_power;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 24U ? req->req_len : 24U);
            break;
        case 21: req->req_val = (int32_t)w_assoc_result; break;
        case 27: /* SUPPORTED_CHANNELS */
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 13U;
            for (uint32_t c = 0; c < 13U; c++) {
                *(uint32_t *)(tmp + 8U + c * 12U + 0U) = 1U;
                *(uint32_t *)(tmp + 8U + c * 12U + 4U) = c + 1U;
                *(uint32_t *)(tmp + 8U + c * 12U + 8U) = 0x0AU;
            }
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 164U ? req->req_len : 164U);
            break;
        case 28: req->req_val = 1; break;
        case 29:
            *(uint32_t *)(tmp + 0) = 1U;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 16U ? req->req_len : 16U);
            break;
        case 39:
            *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = 4U;
            *(uint32_t *)(tmp + 8) = 1U; *(uint32_t *)(tmp + 12) = 11U;
            *(uint32_t *)(tmp + 16) = 24U; *(uint32_t *)(tmp + 20) = 54U;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 68U ? req->req_len : 68U);
            break;
        case 43: case 44:
            {
                const char *vs = (t == 43) ? "SC03E-BCM4334 6.10" : "BCM4334B2 Murata";
                uint32_t vl = (uint32_t)strlen(vs);
                *(uint32_t *)(tmp + 0) = 1U; *(uint32_t *)(tmp + 4) = vl;
                memcpy(tmp + 8U, vs, vl + 1U);
                if (req->req_data && req->req_len)
                    rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 8U + vl + 1U ? req->req_len : 8U + vl + 1U);
            }
            break;
        case 51:
            tmp[0] = 'U'; tmp[1] = 'S'; tmp[2] = 0;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 3U ? req->req_len : 3U);
            break;
        case 103: /* CURRENT_NETWORK */
            if (!sc03e_wifi_st.link_up || !w_cur_ssid_len) { rc = ENOTCONN; break; }
            if (!req->req_data || req->req_len < 144U) { rc = EINVAL; break; }
            {
                struct wifi_ap_entry cur;
                bzero(&cur, sizeof(cur));
                memcpy(cur.bssid, w_cur_bssid, 6U);
                cur.ssid_len = (uint8_t)w_cur_ssid_len;
                memcpy(cur.ssid, w_cur_ssid, w_cur_ssid_len);
                cur.channel = (uint8_t)w_cur_chan; cur.rssi = (int16_t)w_cur_rssi;
                cur.noise = -90; cur.beacon_int = 100U; cur.cap = 0x0411U;
                w_state_lock();
                for (uint32_t i = 0; i < w_ap_cnt; i++) {
                    if (wpa_bytes_eq(w_aps[i].bssid, w_cur_bssid, 6U) ||
                        (w_aps[i].ssid_len == w_cur_ssid_len && wpa_bytes_eq(w_aps[i].ssid, w_cur_ssid, w_cur_ssid_len))) {
                        cur = w_aps[i]; break;
                    }
                }
                w_state_unlock();
                rc = wifi_fill_scan_result(req->req_data, &cur);
            }
            break;
        case 106:
            if (req->req_data && req->req_len >= 16U) {
                int32_t rb[4] = { 1, -95, -35, -85 };
                rc = copyout(rb, (user_addr_t)req->req_data, 16U);
            } else rc = EINVAL;
            break;
        case 115:
            req->req_val = 0;
            if (req->req_data && req->req_len)
                rc = copyout(tmp, (user_addr_t)req->req_data, req->req_len < 64U ? req->req_len : 64U);
            break;
        default:
            rc = EOPNOTSUPP;
            w_dbg_gfail_hist[w_dbg_gfail_idx & 7U] = (uint32_t)t;
            w_dbg_gfail_idx++;
            break;
        }
    } else {
        w_dbg_set_ioc = (uint32_t)t;
        if (t != 10 && t != 86) {
            w_dbg_ioc_hist[w_dbg_ioc_idx & 7U] = (uint32_t)t;
            w_dbg_ioc_idx++;
        }
        if (t != 10 && t != 86 && t != 19 && t != 5 && t != 18 && t != 51)
            kprintf("SC03E WIFI SIOCSA80211 t=%d len=%u val=%d\n", (int)t, (unsigned)req->req_len, (int)req->req_val);
        switch (t) {
        case 19: /* POWER */
            if (!req->req_data || req->req_len < 12U) rc = EINVAL;
            else if (copyin((user_addr_t)req->req_data, tmp, 12U) != 0) rc = EFAULT;
            else {
                uint32_t np = *(uint32_t *)(tmp + 8);
                w_power = np ? 1U : 0U;
                uint8_t d4[4] = { 0 }; uint32_t dl = 4U;
                (void)bcm_cdc_cmd(w_power ? 2U : 3U, 1, d4, 0U, &dl, 0);
                if (w_power) {
                    uint8_t mpc[8] = { 'm','p','c',0, 0,0,0,0 }; uint32_t ml = 8U;
                    (void)bcm_cdc_cmd(263U, 1, mpc, 8U, &ml, 0);
                    uint8_t pm[4] = { 0,0,0,0 }; uint32_t pml = 4U;
                    (void)bcm_cdc_cmd(86U, 1, pm, 4U, &pml, 0);
                    uint8_t evm[32]; bzero(evm, sizeof(evm)); memcpy(evm, "event_msgs", 11U);
                    for (unsigned i = 0; i < 8U; i++) evm[11U + i] = 0xFFU;
                    uint32_t evl = 27U; (void)bcm_cdc_cmd(263U, 1, evm, evl, &evl, 0);
                    uint8_t infra[4] = { 1,0,0,0 }; uint32_t il = 4U;
                    (void)bcm_cdc_cmd(20U, 1, infra, 4U, &il, 0);
                    if (w_en0)
                        ifnet_set_flags(w_en0, IFF_UP | IFF_RUNNING, IFF_UP | IFF_RUNNING);
                } else if (sc03e_wifi_st.link_up || w_cur_ssid_len > 0U || w_kdl_on > w_kdl_off) {
                    sc03e_wifi_st.link_up = 0U; w_cur_ssid_len = 0U;
                    bzero(w_cur_ssid, 32U);
                    bzero(w_cur_bssid, 6U);
                    w_wpa_active = w_wpa_expected = w_wpa_done = w_wpa_m1_seen = w_wpa_replay_valid = 0;
                    wifi_post_80211_event(3U);
                    wifi_post_80211_event(4U);
                    if (w_kdl_on > w_kdl_off)
                        wifi_post_dl_event(KEV_DL_LINK_OFF);
                }
                wifi_post_80211_event(1U);
            }
            break;
        case 10: case 86:
            if (t == 10 && req->req_data && req->req_len >= 84U &&
                copyin((user_addr_t)req->req_data, tmp, 84U) == 0) {
                uint32_t dsl = *(uint32_t *)(tmp + 44U);
                if (dsl > 0U && dsl <= 32U) {
                    w_state_lock();
                    w_scan_ssid_len = dsl;
                    memcpy(w_scan_ssid, tmp + 48U, dsl);
                    w_state_unlock();
                }
            }
            w_scan_pending = 1U;
            break;
        case 20: /* ASSOCIATE */
            if (req->req_data && req->req_len >= 56U) {
                uint32_t cpy = req->req_len < sizeof(w_assoc_buf) ? req->req_len : sizeof(w_assoc_buf);
                if (copyin((user_addr_t)req->req_data, tmp, cpy) == 0) {
                    w_state_lock();
                    uint32_t seq0 = w_assoc_done_seq;
                    memcpy(w_assoc_buf, tmp, cpy);
                    w_assoc_len = cpy;
                    w_assoc_result = 0xFFFFU;
                    w_assoc_pending = 1U;
                    w_state_unlock();
                    /* Wait synchronously for wifi_worker_thread to finish association
                     * so w_assoc_result is already 1 (SUCCESS) or 9 (FAIL) when ioctl
                     * returns — satisfies BOTH wifid 0x6b4ea (==0xFFFF) and 0x6beb2 (==0)! */
                    for (int tw = 0; tw < 350 && w_assoc_done_seq == seq0; tw++)
                        IOSleep(20);
                } else rc = EFAULT;
            } else rc = EINVAL;
            break;
        case 22: /* DISASSOCIATE */
            {
                uint32_t was_up = (sc03e_wifi_st.link_up || w_cur_ssid_len > 0U || w_kdl_on > w_kdl_off);
                uint8_t d4[4] = { 0 }; uint32_t dl = 4U;
                (void)bcm_cdc_cmd(52U, 1, d4, 0U, &dl, 0);
                sc03e_wifi_st.link_up = 0U; w_assoc_result = 0U;
                w_wpa_active = w_wpa_expected = w_wpa_done = w_wpa_m1_seen = w_wpa_replay_valid = 0;
                w_cur_ssid_len = 0U;
                bzero(w_cur_ssid, 32U);
                bzero(w_cur_bssid, 6U);
                if (was_up) {
                    wifi_post_80211_event(3U);
                    wifi_post_80211_event(4U);
                    if (w_kdl_on > w_kdl_off)
                        wifi_post_dl_event(KEV_DL_LINK_OFF);
                }
            }
            break;
        case 5: case 18: case 47: case 51: rc = 0; break;
        default:
            rc = EOPNOTSUPP;
            w_dbg_gfail_hist[w_dbg_gfail_idx & 7U] = (uint32_t)t;
            w_dbg_gfail_idx++;
            break;
        }
    }
    return rc;
}

static errno_t wifi_en0_output(ifnet_t ifp, mbuf_t m)
{
    (void)ifp;
    if (!m) return 0;
    uint32_t len = (uint32_t)mbuf_pkthdr_len(m);
    if (!sc03e_wifi_st.f2_ready || len < 14U || len > 1520U) { mbuf_freem(m); return 0; }
    uint8_t bdc[1536];
    bdc[0] = 0x20U; bdc[1] = bdc[2] = bdc[3] = 0U;
    mbuf_copydata(m, 0, len, bdc + 4U);
    mbuf_freem(m);
    const uint8_t *eth = bdc + 4U;
    w_last_tx_len = len;
    if (len >= 500U) w_tx_big++;
    uint16_t etype = ((uint16_t)eth[12] << 8) | eth[13];
    if (etype == 0x0806U) {
        w_tx_arp++;
    } else if (etype == 0x86DDU) {
        w_tx_ip6++;
    } else if (etype == 0x0800U && len >= 34U) {
        uint8_t ip_proto = eth[23];
        uint32_t ihl = (uint32_t)(eth[14] & 0x0FU) * 4U;
        if (ip_proto == 17U) {
            w_tx_udp++;
            if (14U + ihl + 4U <= len) {
                uint16_t sp = ((uint16_t)eth[14U + ihl] << 8) | eth[14U + ihl + 1U];
                uint16_t dp = ((uint16_t)eth[14U + ihl + 2U] << 8) | eth[14U + ihl + 3U];
                if (sp == 67U || dp == 68U || sp == 68U || dp == 67U) w_tx_dhcp++;
            }
        }
        else if (ip_proto == 6U && 14U + ihl + 14U <= len) {
            uint8_t tf = eth[14U + ihl + 13U];
            if ((tf & 0x12U) == 0x02U) w_tx_syn++;
            w_tx_tcp++;
            wifi_record_tcp_tr(w_tx_tr, &w_tx_tr_idx, eth, len, 1);
        }
    } else {
        w_tx_oth++;
    }
    w_lock();
    if (sdpcm_tx_frame(SDPCM_CH_DATA, bdc, 4U + len) == 0) sc03e_wifi_st.tx_pkts++;
    else w_tx_err++;
    w_unlock();
    return 0;
}

static errno_t wifi_en0_ioctl(ifnet_t ifp, u_long cmd, void *data)
{
    if (cmd == 0xC0286938UL /* SIOCGIFMEDIA */ && data) {
        uint8_t *m = (uint8_t *)data;
        *(uint32_t *)(m + 0x10U) = 0x80U;
        *(uint32_t *)(m + 0x14U) = 0U;
        *(uint32_t *)(m + 0x18U) = 1U | (sc03e_wifi_st.link_up ? 2U : 0U);
        *(uint32_t *)(m + 0x1CU) = 0x80U;
        uint32_t ucnt = *(uint32_t *)(m + 0x20U);
        uint32_t uptr = *(uint32_t *)(m + 0x24U);
        *(uint32_t *)(m + 0x20U) = 1U;
        if (ucnt >= 1U && uptr) { uint32_t mw = 0x80U; (void)copyout(&mw, (user_addr_t)uptr, 4U); }
        return 0;
    }
    if ((cmd == 0xC02069C9UL /* SIOCGA80211 */ || cmd == 0x802069C8UL /* SIOCSA80211 */) && data)
        return wifi_handle_a80211((struct sc03e_apple80211req *)data, (cmd == 0x802069C8UL) ? 1 : 0);
    /* ether_ioctl() unconditionally returns EOPNOTSUPP in XNU; handle standard
     * Ethernet ioctls cleanly so configd/IPConfiguration/BPF never error out
     * when toggling Wi-Fi or switching networks. */
    switch (cmd) {
    case 0x80206910UL: /* SIOCSIFFLAGS */
    case 0x80006910UL: /* SIOCSIFFLAGS (internal/promisc) */
    case 0x8020690CUL: /* SIOCSIFADDR */
    case 0x80206919UL: /* SIOCDIFADDR */
    case 0x80206931UL: /* SIOCADDMULTI */
    case 0x80206932UL: /* SIOCDELMULTI */
    case 0x8020693CUL: /* SIOCSIFLLADDR */
        return 0;
    case 0xC0206944UL: /* SIOCGIFDEVMTU */
        if (data) {
            uint32_t *dm = (uint32_t *)((uint8_t *)data + 16U);
            dm[0] = 1500U; dm[1] = 68U; dm[2] = 1500U;
        }
        return 0;
    case 0x80206934UL: /* SIOCSIFMTU */
        if (data) {
            uint32_t mtu = *(uint32_t *)((uint8_t *)data + 16U);
            if (mtu >= 68U && mtu <= 1500U) ifnet_set_mtu(ifp, mtu);
        }
        return 0;
    default:
        w_if_ioc_hist[w_if_ioc_idx & 3U] = (uint32_t)cmd;
        w_if_ioc_idx++;
        return ether_ioctl(ifp, (u_int32_t)cmd, data);
    }
}

static void wifi_en0_detach(ifnet_t ifp) { (void)ifp; }

/* Convert text nvram_net.txt into Broadcom NUL-separated key=value pairs, overriding macaddr */
static uint32_t wifi_format_nvram(const uint8_t *raw, uint32_t raw_len, uint8_t *out, uint32_t cap)
{
    uint32_t out_len = 0, i = 0;
    int saw_mac = 0;
    while (i < raw_len && out_len + 4U < cap) {
        while (i < raw_len && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\r' || raw[i] == '\n')) i++;
        if (i >= raw_len) break;
        if (raw[i] == '#') {
            while (i < raw_len && raw[i] != '\n') i++;
            continue;
        }
        uint32_t start = i;
        while (i < raw_len && raw[i] != '\n' && raw[i] != '\r') i++;
        uint32_t end = i;
        while (end > start && (raw[end - 1U] == ' ' || raw[end - 1U] == '\t')) end--;
        uint32_t len = end - start;
        if (!len) continue;
        if (len >= 8U && memcmp(raw + start, "macaddr=", 8U) == 0) {
            static const char mac_kv[] = "macaddr=88:30:8a:e8:b5:60";
            uint32_t ml = (uint32_t)sizeof(mac_kv) - 1U;
            if (out_len + ml + 1U < cap) {
                memcpy(out + out_len, mac_kv, ml);
                out[out_len + ml] = 0;
                out_len += ml + 1U;
            }
            saw_mac = 1;
            continue;
        }
        if (len >= 6U && memcmp(raw + start, "ccode=", 6U) == 0) {
            static const char cc_kv[] = "ccode=ALL";
            if (out_len + sizeof(cc_kv) < cap) {
                memcpy(out + out_len, cc_kv, sizeof(cc_kv));
                out_len += (uint32_t)sizeof(cc_kv);
            }
            continue;
        }
        if (len >= 7U && memcmp(raw + start, "regrev=", 7U) == 0) {
            static const char rr_kv[] = "regrev=0";
            if (out_len + sizeof(rr_kv) < cap) {
                memcpy(out + out_len, rr_kv, sizeof(rr_kv));
                out_len += (uint32_t)sizeof(rr_kv);
            }
            continue;
        }
        if (out_len + len + 1U < cap) {
            memcpy(out + out_len, raw + start, len);
            out[out_len + len] = 0;
            out_len += len + 1U;
        }
    }
    if (!saw_mac && out_len + 28U < cap) {
        static const char mac_kv[] = "macaddr=88:30:8a:e8:b5:60";
        memcpy(out + out_len, mac_kv, sizeof(mac_kv));
        out_len += (uint32_t)sizeof(mac_kv);
    }
    if (out_len < cap) out[out_len++] = 0; /* trailing NUL */
    return out_len;
}

static int wifi_download_firmware_and_boot(void)
{
    vfs_context_t ctx = vfs_context_current();
    vnode_t fvp = NULL, nvp = NULL;
    int err = vnode_open(WIFI_FW_PATH, FREAD, 0, 0, &fvp, ctx);
    if (err != 0 || !fvp) return -100 - err;

    /* Stream firmware directly from HFS+ in 4 KiB chunks into BCM4334 SRAM @ 0x0 */
    uint32_t off = 0;
    int rc = 0;
    while (off < BCM4334_RAM_SZ - 4096U) {
        int resid = 0;
        err = vn_rdwr(UIO_READ, fvp, (caddr_t)w_fw_chunk, (int)sizeof(w_fw_chunk),
            (off_t)off, UIO_SYSSPACE, 0, vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
        if (err != 0) { rc = -110 - err; break; }
        uint32_t got = (uint32_t)sizeof(w_fw_chunk) - (uint32_t)resid;
        if (got == 0U) break;
        w_lock();
        rc = bcm_bp_write_mem(off, w_fw_chunk, got);
        w_unlock();
        if (rc != 0) { rc = -120; break; }
        off += got;
        if (got < sizeof(w_fw_chunk)) break;
    }
    (void)vnode_close(fvp, FREAD, ctx);
    sc03e_wifi_st.fw_bytes = off;
    if (rc != 0 || off < 100000U) return rc ? rc : -121;

    /* Read & format Murata NVRAM */
    err = vnode_open(WIFI_NVRAM_PATH, FREAD, 0, 0, &nvp, ctx);
    if (err != 0 || !nvp) return -130 - err;
    int resid = 0;
    err = vn_rdwr(UIO_READ, nvp, (caddr_t)w_fw_chunk, (int)sizeof(w_fw_chunk),
        0, UIO_SYSSPACE, 0, vfs_context_ucred(ctx), &resid, vfs_context_proc(ctx));
    (void)vnode_close(nvp, FREAD, ctx);
    if (err != 0) return -135 - err;
    uint32_t raw_nv = (uint32_t)sizeof(w_fw_chunk) - (uint32_t)resid;
    w_nvram_len = wifi_format_nvram(w_fw_chunk, raw_nv, w_nvram_buf, sizeof(w_nvram_buf));
    sc03e_wifi_st.nv_bytes = w_nvram_len;
    if (w_nvram_len < 64U) return -136;

    /* Write NVRAM + length token at top of 512 KiB SRAM, then release ARM CM3 reset */
    w_lock();
    uint32_t padded = (w_nvram_len + 3U) & ~3U;
    uint32_t words = padded >> 2;
    uint32_t token = ((~words & 0xFFFFU) << 16) | (words & 0xFFFFU);
    uint32_t nv_addr = BCM4334_RAM_SZ - 4U - padded;

    rc = bcm_bp_write_mem(nv_addr, w_nvram_buf, w_nvram_len);
    if (rc == 0 && padded > w_nvram_len) {
        uint8_t zpad[4] = { 0 };
        rc = bcm_bp_write_mem(nv_addr + w_nvram_len, zpad, padded - w_nvram_len);
    }
    if (rc == 0) rc = bcm_bp_write32(BCM4334_RAM_SZ - 4U, token);
    if (rc == 0) {
        uint8_t zero = 0, f1_only = 0x02U;
        (void)sdio_cmd52(0U, CCCR_IOEx, &f1_only, 1);
        (void)sdio_cmd52(1U, 0x1000FU, &zero, 1);
        (void)bcm_bp_write32(w_sdio_base + 0x48U, 4U << 16);
        (void)bcm_bp_write32(w_sdio_base + 0x20U, 0xFFFFFFFFU);
        bcm_core_reset(w_arm_wrap, 0U, 0U, 0U);
        uint32_t rbt2 = token;
        for (int i = 0; i < 60; i++) {
            (void)bcm_bp_read32(BCM4334_RAM_SZ - 4U, &rbt2);
            if (rbt2 != token && rbt2 >= 0x1000U && rbt2 < BCM4334_RAM_SZ) break;
            IODelay(5000);
        }
        w_unlock();
        IOSleep(150);
        w_lock();
        uint8_t csr = 0x10U;
        (void)sdio_cmd52(1U, BCM4334_F1_CSR, &csr, 1);
        for (int i = 0; i < 100; i++) {
            uint8_t s = 0;
            if (sdio_cmd52(1U, BCM4334_F1_CSR, &s, 0) == 0 && (s & 0x80U)) break;
            IODelay(2000);
        }
        (void)bcm_bp_write32(w_sdio_base + 0x48U, 4U << 16);
        uint8_t b512[2] = { 0U, 2U }, ien = 0x07U;
        (void)sdio_cmd52(0U, FBR_BLKSIZE(2) + 0U, &b512[0], 1);
        (void)sdio_cmd52(0U, FBR_BLKSIZE(2) + 1U, &b512[1], 1);
        (void)sdio_cmd52(0U, CCCR_IENx, &ien, 1);
        uint8_t v = 0x06U;
        (void)sdio_cmd52(0U, CCCR_IOEx, &v, 1);
        for (int tries = 0; tries < 200; tries++) {
            v = 0;
            if (sdio_cmd52(0U, CCCR_IORx, &v, 0) == 0 && (v & 0x04U)) {
                sc03e_wifi_st.f2_ready = 1U;
                sc03e_wifi_st.fw_loaded = 1U;
                sc03e_wifi_st.stage = 4U;
                break;
            }
            IODelay(5000);
        }
        if (sc03e_wifi_st.f2_ready) {
            uint8_t wm = 8U;
            (void)sdio_cmd52(1U, 0x10008U, &wm, 1);
            (void)sdio_cmd52(1U, 0x1000FU, &zero, 1);
            (void)bcm_bp_write32(w_sdio_base + 0x24U, 0x200000F0U);
        } else {
            rc = -140;
        }
    }
    w_unlock();
    return rc;
}

static void wifi_attach_en0(void)
{
    if (w_en0) return;
    static const uint8_t bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const char uid[] = "sc03e-bcm4334-en0";
    struct ifnet_init_params p;
    bzero(&p, sizeof(p));
    p.uniqueid       = uid;
    p.uniqueid_len   = sizeof(uid) - 1U;
    p.name           = "en";
    p.unit           = 0;
    p.family         = IFNET_FAMILY_ETHERNET;
    p.type           = IFT_ETHER;
    p.output         = wifi_en0_output;
    p.demux          = ether_demux;
    p.add_proto      = ether_add_proto;
    p.del_proto      = ether_del_proto;
    p.check_multi    = ether_check_multi;
    p.framer         = ether_frameout;
    p.softc          = (void *)&sc03e_wifi_st;
    p.ioctl          = wifi_en0_ioctl;
    p.detach         = wifi_en0_detach;
    p.broadcast_len  = 6U;
    p.broadcast_addr = bcast;

    ifnet_t ifp = NULL;
    if (ifnet_allocate(&p, &ifp) != 0 || !ifp) return;
    ifnet_set_mtu(ifp, 1500U);
    ifnet_set_addrlen(ifp, 6U);
    ifnet_set_hdrlen(ifp, 14U);
    ifnet_set_baudrate(ifp, 54000000ULL);
    ifnet_set_flags(ifp, IFF_UP | IFF_BROADCAST | IFF_RUNNING | IFF_SIMPLEX | IFF_MULTICAST, 0xFFFFU);

    struct sockaddr_dl sdl;
    bzero(&sdl, sizeof(sdl));
    sdl.sdl_len = sizeof(sdl);
    sdl.sdl_family = AF_LINK;
    sdl.sdl_type = IFT_ETHER;
    sdl.sdl_alen = 6;
    memcpy(sdl.sdl_data, (const void *)sc03e_wifi_st.mac, 6U);

    if (ifnet_attach(ifp, &sdl) == 0) {
        w_en0 = ifp;
        sc03e_wifi_st.en0_attached = 1U;
        sc03e_wifi_st.stage = 5U;
        (void)ifnet_set_lladdr(ifp, (const void *)sc03e_wifi_st.mac, 6U);
        (void)bpf_attach(ifp, DLT_EN10MB, 14U, NULL, NULL);
        ios7sc03e_wifi_publish_iokit((const uint8_t *)sc03e_wifi_st.mac);
    }
}

static void wifi_worker_thread(void *param, wait_result_t wr)
{
    (void)param; (void)wr;
    sc03e_wifi_st.stage = 1U;
    /* Wait up to 30 s for rootfs mount to expose WIFI_FW_PATH */
    for (int w = 0; w < 60; w++) {
        vnode_t vp = NULL;
        vfs_context_t ctx = vfs_context_current();
        if (vnode_open(WIFI_FW_PATH, FREAD, 0, 0, &vp, ctx) == 0 && vp) {
            (void)vnode_close(vp, FREAD, ctx);
            break;
        }
        IOSleep(500);
    }

    /* Let BT finish its clean pre-WLAN probe first (up to 4 s) so WLAN_EN stays
     * low while BCM4334 BT boots, matching Stock Android rfkill bringup. */
    for (int bw = 0; bw < 40 && !sc03e_bt_first_probe_done; bw++)
        IOSleep(100);

    int rc = wifi_sdio_probe();
    if (rc != 0) {
        sc03e_wifi_st.last_err = rc;
        kprintf("SC03E WIFI sdio probe failed rc=%d\n", rc);
        return;
    }

    rc = wifi_download_firmware_and_boot();
    if (rc != 0) {
        sc03e_wifi_st.last_err = rc;
        kprintf("SC03E WIFI fw boot failed rc=%d fw=%u nv=%u\n",
            rc, (unsigned)sc03e_wifi_st.fw_bytes, (unsigned)sc03e_wifi_st.nv_bytes);
        return;
    }

    /* Read cur_etheraddr (fallback to SC-03E EFS MAC 88:30:8A:E8:B5:60) */
    sc03e_wifi_st.mac[0] = 0x88U; sc03e_wifi_st.mac[1] = 0x30U; sc03e_wifi_st.mac[2] = 0x8AU;
    sc03e_wifi_st.mac[3] = 0xE8U; sc03e_wifi_st.mac[4] = 0xB5U; sc03e_wifi_st.mac[5] = 0x60U;
    {
        uint8_t q[32]; bzero(q, sizeof(q)); memcpy(q, "cur_etheraddr", 14U);
        uint32_t ql = sizeof(q);
        if (bcm_cdc_cmd(262U, 0, q, 20U, &ql, 0) == 0 && ql >= 6U)
            memcpy((void *)sc03e_wifi_st.mac, q, 6U);
    }
    /* Configure MPC=0 (keep PHY awake), PM=0, event_msgs, infra, UP */
    {
        uint8_t mpc[8] = { 'm','p','c',0, 0,0,0,0 }; uint32_t ml = 8U;
        (void)bcm_cdc_cmd(263U, 1, mpc, 8U, &ml, 0);
        uint8_t pm[4] = { 0,0,0,0 }; uint32_t pml = 4U;
        (void)bcm_cdc_cmd(86U, 1, pm, 4U, &pml, 0);
        uint8_t evm[32]; bzero(evm, sizeof(evm)); memcpy(evm, "event_msgs", 11U);
        for (unsigned i = 0; i < 8U; i++) evm[11U + i] = 0xFFU;
        uint32_t evl = 27U; (void)bcm_cdc_cmd(263U, 1, evm, evl, &evl, 0);
        uint8_t infra[4] = { 1,0,0,0 }; uint32_t il = 4U;
        (void)bcm_cdc_cmd(20U, 1, infra, 4U, &il, 0);
        uint8_t dummy[4] = { 0 }; uint32_t dl = 4U;
        (void)bcm_cdc_cmd(2U, 1, dummy, 0U, &dl, 0);
    }
    IOSleep(100);
    (void)wifi_do_scan(0);
    wifi_attach_en0();
    kprintf("SC03E WIFI ready chip=0x%04x mac=%02x:%02x:%02x:%02x:%02x:%02x aps=%u en0=%u\n",
        (unsigned)sc03e_wifi_st.chip_id,
        sc03e_wifi_st.mac[0], sc03e_wifi_st.mac[1], sc03e_wifi_st.mac[2],
        sc03e_wifi_st.mac[3], sc03e_wifi_st.mac[4], sc03e_wifi_st.mac[5],
        (unsigned)sc03e_wifi_st.ap_cnt, (unsigned)sc03e_wifi_st.en0_attached);

    /* Main SDPCM RX + async scan/assoc loop */
    uint32_t idle_cnt = 0, prev_tx = 0, rssi_tick = 0;
    for (;;) {
        if (w_join_pending) {
            char j_ssid[33], j_pass[65];
            w_state_lock();
            w_join_pending = 0;
            memcpy(j_ssid, w_join_ssid, sizeof(j_ssid));
            memcpy(j_pass, w_join_pass, sizeof(j_pass));
            w_state_unlock();
            uint32_t sl = (uint32_t)strlen(j_ssid);
            uint32_t pl = (uint32_t)strlen(j_pass);
            if (sl > 0U && sl <= 32U) {
                uint8_t ad[128];
                bzero(ad, sizeof(ad));
                ad[0] = 1U; ad[6] = 1U;
                ad[8] = (pl > 0U) ? 8U : 0U; /* WPA2-PSK or OPEN */
                ad[12] = (uint8_t)sl;
                memcpy(ad + 16U, j_ssid, sl);
                w_state_lock();
                for (uint32_t i = 0; i < w_ap_cnt; i++) {
                    if (w_aps[i].ssid_len == sl && memcmp(w_aps[i].ssid, j_ssid, sl) == 0) {
                        memcpy(ad + 48U, w_aps[i].bssid, 6U);
                        break;
                    }
                }
                w_state_unlock();
                if (pl > 0U) {
                    ad[60] = 32U;
                    wpa_pbkdf2_sha1((const uint8_t *)j_pass, pl, (const uint8_t *)j_ssid, sl, ad + 72U);
                }
                idle_cnt = 0;
                (void)wifi_do_associate(ad, sizeof(ad));
                continue;
            }
        }
        if (w_assoc_pending) {
            uint8_t assoc_copy[512]; uint32_t assoc_len = 0;
            w_state_lock();
            if (w_assoc_pending) {
                w_assoc_pending = 0;
                assoc_len = w_assoc_len < sizeof(assoc_copy) ? w_assoc_len : sizeof(assoc_copy);
                memcpy(assoc_copy, w_assoc_buf, assoc_len);
            }
            w_state_unlock();
            if (assoc_len) {
                idle_cnt = 0;
                (void)wifi_do_associate(assoc_copy, assoc_len);
                w_assoc_done_seq++;
                continue;
            }
        }
        if (w_scan_pending) {
            w_scan_pending = 0; idle_cnt = 0;
            IOSleep(30);
            (void)wifi_do_scan(1);
            continue;
        }
        w_lock();
        int got = 0;
        for (int b = 0; b < 16; b++) {
            if (!sdpcm_poll_rx_once()) break;
            got = 1;
        }
        w_unlock();
        if (w_wpa_eapol_tail != w_wpa_eapol_head) wifi_process_eapol();
        if (w_link_lost_pending && !w_in_assoc) {
            w_link_lost_pending = 0U;
            wifi_handle_link_lost();
            rssi_tick = 0U;
            continue;
        }
        uint32_t cur_tx = sc03e_wifi_st.tx_pkts;
        if (got || cur_tx != prev_tx) { prev_tx = cur_tx; idle_cnt = 0; }
        else {
            if (idle_cnt < 40U) idle_cnt++;
            uint32_t slp = sc03e_wifi_st.link_up ? (idle_cnt >= 40U ? 15U : 1U) : (idle_cnt >= 40U ? 50U : 20U);
            IOSleep(slp);
            if (sc03e_wifi_st.link_up) {
                rssi_tick += slp;
                if (rssi_tick >= 2000U) {
                    rssi_tick = 0U;
                    uint8_t bss[6] = { 0 };
                    uint32_t bl = 6U, bss_st = 0xFFFFFFFFU;
                    if (!w_in_assoc &&
                        (bcm_cdc_cmd(23U /* WLC_GET_BSSID */, 0, bss, 6U, &bl, &bss_st) != 0 ||
                         bss_st != 0U || !wpa_mac_nonzero(bss))) {
                        w_link_lost_pending = 1U;
                    } else {
                        wifi_refresh_live_rssi();
                        wifi_post_rssi_event(w_cur_rssi, -90);
                    }
                }
            }
        }
    }
}

void sc03e_wifi_start_async(void)
{
    if (w_started) return;
    w_started = 1;
    thread_t th = THREAD_NULL;
    if (kernel_thread_start(wifi_worker_thread, NULL, &th) == KERN_SUCCESS && th != THREAD_NULL)
        thread_deallocate(th);
}

void sc03e_wifi_trigger_scan(void)
{
    if (sc03e_wifi_st.f2_ready) w_scan_pending = 1U;
}

int sc03e_wifi_join_psk(const char *ssid, const char *pass)
{
    if (!sc03e_wifi_st.f2_ready || !ssid || !ssid[0]) return -1;
    uint32_t sl = (uint32_t)strlen(ssid);
    uint32_t pl = pass ? (uint32_t)strlen(pass) : 0U;
    if (sl > 32U || pl > 64U) return -2;
    w_state_lock();
    memcpy(w_join_ssid, ssid, sl); w_join_ssid[sl] = '\0';
    if (pl) memcpy(w_join_pass, pass, pl);
    w_join_pass[pl] = '\0';
    w_join_pending = 1U;
    w_state_unlock();
    return 0;
}

extern volatile uint32_t sc03e_connectx_cnt;
extern volatile uint32_t sc03e_connectx_last_err;
extern volatile uint32_t sc03e_connectx_dst_ip;
extern volatile uint32_t sc03e_connectx_dst_port;
extern volatile uint32_t sc03e_nosys_hist[8];
extern volatile uint32_t sc03e_aks_wrap_cnt;
extern volatile uint32_t sc03e_aks_unwrap_cnt;
extern volatile uint32_t sc03e_aks_hist[8];

static void wifi_get_en0_ipv4(uint8_t ip4[4])
{
    ip4[0] = ip4[1] = ip4[2] = ip4[3] = 0U;
    if (!w_en0) return;
    ifaddr_t *addrs = NULL;
    if (ifnet_get_address_list_family(w_en0, &addrs, AF_INET) == 0 && addrs) {
        for (int i = 0; addrs[i] != NULL; i++) {
            struct sockaddr_in sin;
            bzero(&sin, sizeof(sin));
            if (ifaddr_address(addrs[i], (struct sockaddr *)&sin, sizeof(sin)) == 0 &&
                sin.sin_family == AF_INET) {
                uint32_t a = sin.sin_addr.s_addr; /* network byte order */
                ip4[0] = (uint8_t)(a & 0xFFU);
                ip4[1] = (uint8_t)((a >> 8) & 0xFFU);
                ip4[2] = (uint8_t)((a >> 16) & 0xFFU);
                ip4[3] = (uint8_t)((a >> 24) & 0xFFU);
                break;
            }
        }
        ifnet_free_address_list(addrs);
    }
}

unsigned sc03e_wifi_format_diag(char *out, unsigned cap)
{
    if (!out || !cap) return 0U;
    int n = snprintf(out, cap,
        "SC03E WIFI stage=%u err=%d probed=%u chip=0x%04x fw=%u nv=%u f2=%u en0=%u link=%u aps=%u tx=%u rx=%u mac=%02x:%02x:%02x:%02x:%02x:%02x\n"
        "  assoc cnt=%u ioc=%u ad=%u auth=%u/%u klen=%u jst=%x st=%u eap=%u/%u m1=%d m3=%u dn=%d fl=%d ky=%u ki=%06x ie=%x/%u/%u/%u m2rc=%d txf=%u->%u drp=%x sr=%08x\n"
        "  ev=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x hist=%u,%u,%u,%u,%u,%u,%u,%u gh=%u,%u,%u,%u,%u,%u,%u,%u gf=%u,%u,%u,%u,%u,%u,%u,%u\n"
        "  ep=%02x%02x%02x%02x%02x%02x%02x%02x rsn=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n",
        (unsigned)sc03e_wifi_st.stage, (int)sc03e_wifi_st.last_err,
        (unsigned)sc03e_wifi_st.probed, (unsigned)sc03e_wifi_st.chip_id,
        (unsigned)sc03e_wifi_st.fw_bytes, (unsigned)sc03e_wifi_st.nv_bytes,
        (unsigned)sc03e_wifi_st.f2_ready, (unsigned)sc03e_wifi_st.en0_attached,
        (unsigned)sc03e_wifi_st.link_up, (unsigned)sc03e_wifi_st.ap_cnt,
        (unsigned)sc03e_wifi_st.tx_pkts, (unsigned)sc03e_wifi_st.rx_pkts,
        sc03e_wifi_st.mac[0], sc03e_wifi_st.mac[1], sc03e_wifi_st.mac[2],
        sc03e_wifi_st.mac[3], sc03e_wifi_st.mac[4], sc03e_wifi_st.mac[5],
        (unsigned)w_dbg_assoc_cnt, (unsigned)w_dbg_set_ioc, (unsigned)w_dbg_ad_len,
        (unsigned)w_auth_lower, (unsigned)w_auth_upper, (unsigned)w_dbg_klen,
        (unsigned)w_dbg_join_st, (unsigned)w_dbg_ssid_st,
        (unsigned)w_dbg_eapol_rx, (unsigned)w_dbg_eapol_tx,
        w_wpa_m1_seen, (unsigned)w_dbg_m3_seen, w_wpa_done, w_assoc_fail, (unsigned)w_dbg_key_rc,
        (unsigned)w_dbg_m1_ki, (unsigned)w_dbg_ie_st, (unsigned)w_dbg_ie_len,
        (unsigned)w_wpa_rsnie_len, (unsigned)w_dbg_ie_found,
        (int)w_dbg_m2_rc, (unsigned)w_dbg_txf0, (unsigned)w_dbg_txf1,
        (unsigned)w_dbg_eap_drop, (unsigned)w_dbg_sr_log,
        (unsigned)w_dbg_ev_log[0], (unsigned)w_dbg_ev_log[1],
        (unsigned)w_dbg_ev_log[2], (unsigned)w_dbg_ev_log[3],
        (unsigned)w_dbg_ev_log[4], (unsigned)w_dbg_ev_log[5],
        (unsigned)w_dbg_ev_log[6], (unsigned)w_dbg_ev_log[7],
        (unsigned)w_dbg_ioc_hist[0], (unsigned)w_dbg_ioc_hist[1],
        (unsigned)w_dbg_ioc_hist[2], (unsigned)w_dbg_ioc_hist[3],
        (unsigned)w_dbg_ioc_hist[4], (unsigned)w_dbg_ioc_hist[5],
        (unsigned)w_dbg_ioc_hist[6], (unsigned)w_dbg_ioc_hist[7],
        (unsigned)w_dbg_get_hist[0], (unsigned)w_dbg_get_hist[1],
        (unsigned)w_dbg_get_hist[2], (unsigned)w_dbg_get_hist[3],
        (unsigned)w_dbg_get_hist[4], (unsigned)w_dbg_get_hist[5],
        (unsigned)w_dbg_get_hist[6], (unsigned)w_dbg_get_hist[7],
        (unsigned)w_dbg_gfail_hist[0], (unsigned)w_dbg_gfail_hist[1],
        (unsigned)w_dbg_gfail_hist[2], (unsigned)w_dbg_gfail_hist[3],
        (unsigned)w_dbg_gfail_hist[4], (unsigned)w_dbg_gfail_hist[5],
        (unsigned)w_dbg_gfail_hist[6], (unsigned)w_dbg_gfail_hist[7],
        w_dbg_ep_snip[0], w_dbg_ep_snip[1], w_dbg_ep_snip[2], w_dbg_ep_snip[3],
        w_dbg_ep_snip[4], w_dbg_ep_snip[5], w_dbg_ep_snip[6], w_dbg_ep_snip[7],
        w_wpa_rsnie[0], w_wpa_rsnie[1], w_wpa_rsnie[2], w_wpa_rsnie[3],
        w_wpa_rsnie[4], w_wpa_rsnie[5], w_wpa_rsnie[6], w_wpa_rsnie[7],
        w_wpa_rsnie[8], w_wpa_rsnie[9], w_wpa_rsnie[10], w_wpa_rsnie[11],
        w_wpa_rsnie[12], w_wpa_rsnie[13], w_wpa_rsnie[14], w_wpa_rsnie[15],
        w_wpa_rsnie[16], w_wpa_rsnie[17], w_wpa_rsnie[18], w_wpa_rsnie[19],
        w_wpa_rsnie[20], w_wpa_rsnie[21]);
    if (n < 0) return 0U;
    unsigned used = ((unsigned)n >= cap) ? (cap - 1U) : (unsigned)n;
    if (used + 260U < cap) {
        uint8_t ip4[4];
        wifi_get_en0_ipv4(ip4);
        uint32_t dip = sc03e_connectx_dst_ip;
        uint32_t iff = w_en0 ? (uint32_t)ifnet_flags(w_en0) : 0U;
        int m0 = snprintf(out + used, cap - used,
            "  ip=%u.%u.%u.%u iff=%x kdl=%u/%u ll=%u rty=%u rssi=%d/%u cx=%u/%u(%u.%u.%u.%u:%u) aks=%u/%u\n"
            "  txp=a:%u/u:%u/dh:%u/6:%u/o:%u/s:%u/t:%u/b:%u/e:%u(l=%u) rxp=a:%u/u:%u/dh:%u/sa:%u/t:%u/b:%u(l=%u) ioc=%x,%x\n",
            ip4[0], ip4[1], ip4[2], ip4[3], iff, (unsigned)w_kdl_on, (unsigned)w_kdl_off,
            (unsigned)w_link_lost_cnt,
            (unsigned)w_dbg_retry_cnt, (int)w_cur_rssi, (unsigned)w_rssi_ev_cnt,
            (unsigned)sc03e_connectx_cnt, (unsigned)sc03e_connectx_last_err,
            (unsigned)((dip >> 24) & 0xFFU), (unsigned)((dip >> 16) & 0xFFU),
            (unsigned)((dip >> 8) & 0xFFU), (unsigned)(dip & 0xFFU),
            (unsigned)sc03e_connectx_dst_port,
            (unsigned)sc03e_aks_wrap_cnt, (unsigned)sc03e_aks_unwrap_cnt,
            (unsigned)w_tx_arp, (unsigned)w_tx_udp, (unsigned)w_tx_dhcp,
            (unsigned)w_tx_ip6, (unsigned)w_tx_oth,
            (unsigned)w_tx_syn, (unsigned)w_tx_tcp,
            (unsigned)w_tx_big, (unsigned)w_tx_err, (unsigned)w_last_tx_len,
            (unsigned)w_rx_arp, (unsigned)w_rx_udp, (unsigned)w_rx_dhcp,
            (unsigned)w_rx_synack, (unsigned)w_rx_tcp,
            (unsigned)w_rx_big, (unsigned)w_last_rx_len,
            (unsigned)w_if_ioc_hist[0], (unsigned)w_if_ioc_hist[1]);
        if (m0 > 0) used += ((unsigned)m0 >= cap - used) ? (cap - used - 1U) : (unsigned)m0;
    }
    if (used + 220U < cap) {
        int mt = snprintf(out + used, cap - used, "  txt=");
        if (mt > 0) used += (unsigned)mt;
        uint32_t tn = w_tx_tr_idx < 6U ? w_tx_tr_idx : 6U;
        for (uint32_t i = 0; i < tn && used + 32U < cap; i++) {
            uint32_t idx = (w_tx_tr_idx - tn + i) % 6U;
            mt = snprintf(out + used, cap - used, "%u.%u:%u/%02x/%u/%u ",
                w_tx_tr[idx].ip2, w_tx_tr[idx].ip3, w_tx_tr[idx].port,
                w_tx_tr[idx].flags, w_tx_tr[idx].iplen, w_tx_tr[idx].ok_mask);
            if (mt > 0) used += (unsigned)mt;
        }
        mt = snprintf(out + used, cap - used, "\n  rxt=");
        if (mt > 0 && used + (unsigned)mt < cap) used += (unsigned)mt;
        uint32_t rn = w_rx_tr_idx < 6U ? w_rx_tr_idx : 6U;
        for (uint32_t i = 0; i < rn && used + 32U < cap; i++) {
            uint32_t idx = (w_rx_tr_idx - rn + i) % 6U;
            mt = snprintf(out + used, cap - used, "%u.%u:%u/%02x/%u/%u ",
                w_rx_tr[idx].ip2, w_rx_tr[idx].ip3, w_rx_tr[idx].port,
                w_rx_tr[idx].flags, w_rx_tr[idx].iplen, w_rx_tr[idx].ok_mask);
            if (mt > 0) used += (unsigned)mt;
        }
        if (used + 2U < cap) { out[used++] = '\n'; out[used] = '\0'; }
    }
    w_state_lock();
    for (uint32_t k = 0; k < w_ap_cnt && k < 14U && used + 64U < cap; k++) {
        char ss[33];
        uint32_t sl = w_aps[k].ssid_len < 32U ? w_aps[k].ssid_len : 32U;
        for (uint32_t j = 0; j < sl; j++) {
            uint8_t c = w_aps[k].ssid[j];
            ss[j] = (c >= 0x20U && c < 0x7FU) ? (char)c : '?';
        }
        ss[sl] = '\0';
        uint16_t akm_mask = 0U;
        uint16_t ip = 0U;
        while (ip + 2U <= w_aps[k].ie_len) {
            uint16_t el = (uint16_t)(2U + w_aps[k].ies[ip + 1U]);
            if (ip + el > w_aps[k].ie_len) break;
            if (w_aps[k].ies[ip] == 48U) {
                akm_mask = wifi_parse_rsn_akm_mask(w_aps[k].ies + ip, el, NULL, NULL);
                break;
            }
            ip = (uint16_t)(ip + el);
        }
        int m = snprintf(out + used, cap - used, "  AP[%u] ch=%u rssi=%d %s akm=0x%x ssid=%s\n",
            (unsigned)k, (unsigned)w_aps[k].channel, (int)w_aps[k].rssi,
            (w_aps[k].cap & 0x10U) ? "WPA" : "OPEN", (unsigned)akm_mask, ss);
        if (m > 0) used += ((unsigned)m >= cap - used) ? (cap - used - 1U) : (unsigned)m;
    }
    w_state_unlock();
    return used;
}

#endif /* BOARD_CONFIG_EXYNOS4412_SC03E */
