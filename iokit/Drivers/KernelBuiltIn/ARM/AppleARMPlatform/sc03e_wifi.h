/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef SC03E_WIFI_H
#define SC03E_WIFI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct sc03e_wifi_status {
    uint32_t stage;       /* 0=idle 1=waiting_fs 2=sdio_ok 3=fw_ok 4=f2_ready 5=en0_up */
    int32_t  last_err;
    uint32_t probed;
    uint32_t fw_loaded;
    uint32_t f2_ready;
    uint32_t link_up;
    uint32_t chip_id;
    uint32_t ocr;
    uint32_t rca;
    uint32_t tx_pkts;
    uint32_t rx_pkts;
    uint32_t en0_attached;
    uint32_t ap_cnt;
    uint32_t fw_bytes;
    uint32_t nv_bytes;
    uint8_t  mac[6];
    uint8_t  pad[2];
};

extern volatile struct sc03e_wifi_status sc03e_wifi_st;

void     sc03e_wifi_start_async(void);
void     sc03e_wifi_trigger_scan(void);
int      sc03e_wifi_join_psk(const char *ssid, const char *pass);
unsigned sc03e_wifi_format_diag(char *out, unsigned cap);

/* Callback implemented in IOS7SC03EWiFi.cpp */
void     ios7sc03e_wifi_publish_iokit(const uint8_t mac[6]);

#ifdef __cplusplus
}
#endif

#endif /* SC03E_WIFI_H */
