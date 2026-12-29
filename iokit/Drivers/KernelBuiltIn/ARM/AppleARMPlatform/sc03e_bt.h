/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SC03E_BT_H
#define SC03E_BT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct sc03e_bt_status {
    uint32_t stage;       /* 0=idle 1=uart_ok 2=hci_ok 3=hcd_ok 4=dev_ready */
    int32_t  last_err;
    uint32_t hci_ok;
    uint32_t hcd_loaded;
    uint32_t hcd_cmds;
    uint32_t dev_major;
    uint32_t baud;
    uint32_t open_cnt;
    uint32_t tx_bytes;
    uint32_t rx_bytes;
    uint32_t utrstat;
    uint32_t ufstat;
    uint32_t umstat;
    uint32_t cmu_src;
    uint32_t cmu_div;
    uint32_t cmu_gate;
    uint32_t gpa0_con;
    uint32_t gpl0_con;
    uint32_t gpl0_dat;
    uint32_t gpx3_dat;
    uint32_t gpx2_dat;
    uint32_t ctl_opens;
    uint32_t mpll_mhz;
    uint32_t w0_umstat;
    uint32_t w0_gpx2;
    uint32_t clk_mode;    /* 0=XUSBXTI_24M 1=SCLK_MPLL/4 */
    uint32_t tx_us;
    uint32_t g850;
    uint32_t g970;
    uint32_t m310;
    uint32_t src_dmc;
    uint32_t pret_uart;
    uint32_t lb_ok;
    uint32_t lb_rx;
    uint32_t lb_us;
    uint32_t lb_utr;
    uint32_t lb_ufst;
    uint32_t gpa0_off;
    uint32_t gpa0_on;
    uint32_t uerstat;
    uint32_t tx_utr0;
    uint32_t tx_utr1;
    uint32_t tx_ufst0;
    uint32_t tx_ufst1;
    uint32_t tx_umst0;
    uint32_t tx_umst1;
    uint32_t tx_umcon;
    uint32_t gpa0_pud;
    uint32_t gpl0_pud;
    uint32_t gpx2_pud;
    uint32_t gpx3_pud;
    uint16_t manufacturer;
    uint16_t lmp_subver;
    uint8_t  hci_ver;
    uint8_t  bdaddr[6];
    uint8_t  pad;
};

extern volatile struct sc03e_bt_status sc03e_bt_st;

void     sc03e_bt_start_async(void);
void     sc03e_bt_trigger_reprobe(void);
void     sc03e_bt_trigger_scan(void);
unsigned sc03e_bt_format_diag(char *out, unsigned cap);

/* Callback implemented in IOS7SC03EBluetooth.cpp */
void     ios7sc03e_bt_publish_iokit(void);

#ifdef __cplusplus
}
#endif

#endif /* SC03E_BT_H */
