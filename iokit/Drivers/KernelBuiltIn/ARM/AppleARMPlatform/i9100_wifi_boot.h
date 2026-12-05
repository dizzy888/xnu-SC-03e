/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_WIFI_BOOT_H
#define I9100_WIFI_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_WIFI_BOOT_MAGIC   0x57494631U /* "WIF1" */
#define I9100_WIFI_BOOT_VERSION 1U

enum i9100_wifi_boot_state {
 I9100_WIFI_BOOT_OFF       = 0,
 I9100_WIFI_BOOT_BOUND     = 1,
 I9100_WIFI_BOOT_MALFORMED = 2,
 I9100_WIFI_BOOT_FAULT     = 3
};

struct i9100_wifi_boot_info {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t sdio_initialized;
 uint32_t sdio_active;
 uint32_t sdio_fault;
 uint32_t sdio_default_off_ok;
 uint32_t f2_initialized;
 uint32_t f2_enabled;
 uint32_t f2_io_ok;
 uint32_t bcm_initialized;
 uint32_t bcm_enabled;
 uint32_t bcm_protocol_ready;
 uint32_t bcm_default_off_ok;
 uint32_t chip_initialized;
 uint32_t chip_probed;
 uint32_t chip_ram_ready;
 uint32_t chip_default_off_ok;
 uint32_t core_download_default_off_ok;
 uint32_t fw_layout_ok;
 uint32_t fw_nvram_address;
 uint32_t fw_token_address;
 uint32_t fw_token;
 uint32_t nvram_validate_ok;
 uint32_t fw_default_off_ok;
 uint32_t bcm_boot_default_off_ok;
 uint32_t wlan_default_off_ok;
 uint32_t pump_default_off_ok;
 uint32_t sdio_read_ops;
 uint32_t sdio_write_ops;
 uint32_t delay_ops;
 uint32_t sha256_ops;
 uint32_t ethernet_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_wifi_boot_info i9100_wifi_diag;

/* Default-OFF boot wiring entry for GT-I9100 BCM4330 / SDIO / WLAN pure-C
 * core stack (sdio / bcm4330 / chip / core_download / f2 / firmware /
 * boot / pump / wlan_control, boot-arg: i9100wifi=1).
 * - Missing or 0: stays OFF with zero SDIO/GPIO/LDO17/VTF/RF hardware
 *   access, returns 0.
 * - 1: validates U1 board profile and binds SDIO, F2, BCM4330, chip,
 *   core download, firmware layout/NVRAM, boot, WLAN control, and pump
 *   default-OFF gates to BOUND using zero-I/O stub callbacks; NEVER
 *   writes SDIO/GPIO/LDO17/VTF/RF registers and NEVER touches external SD
 *   power rails; populates i9100_wifi_diag for read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_wifi_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_wifi_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
