/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_wifi_boot.h"
#include "i9100_sdio.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

static void check_zero_hw_io(void)
{
 CHECK(i9100_wifi_diag.sdio_read_ops == 0U);
 CHECK(i9100_wifi_diag.sdio_write_ops == 0U);
 CHECK(i9100_wifi_diag.delay_ops == 0U);
 CHECK(i9100_wifi_diag.sha256_ops == 0U);
 CHECK(i9100_wifi_diag.ethernet_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 i9100_wifi_boot_reset_for_test();
 rc = i9100_wifi_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_wifi_diag.magic == I9100_WIFI_BOOT_MAGIC);
 CHECK(i9100_wifi_diag.version == I9100_WIFI_BOOT_VERSION);
 CHECK(i9100_wifi_diag.boot_arg_present == 0U);
 CHECK(i9100_wifi_diag.boot_arg_value == 0U);
 CHECK(i9100_wifi_diag.state == I9100_WIFI_BOOT_OFF);
 CHECK(i9100_wifi_diag.stage == 0U);
 CHECK(i9100_wifi_diag.last_error == 0);
 CHECK(i9100_wifi_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100wifi=0): zero I/O, state=OFF */
 i9100_wifi_boot_reset_for_test();
 rc = i9100_wifi_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_wifi_diag.boot_arg_present == 1U);
 CHECK(i9100_wifi_diag.boot_arg_value == 0U);
 CHECK(i9100_wifi_diag.state == I9100_WIFI_BOOT_OFF);
 CHECK(i9100_wifi_diag.stage == 0U);
 CHECK(i9100_wifi_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100wifi=2): bounded rejection, zero I/O */
 i9100_wifi_boot_reset_for_test();
 rc = i9100_wifi_boot_init(1, 2U);
 CHECK(rc == I9100_SDIO_DISABLED);
 CHECK(i9100_wifi_diag.state == I9100_WIFI_BOOT_MALFORMED);
 CHECK(i9100_wifi_diag.last_error == I9100_SDIO_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100wifi=1): full Wi-Fi pure-C stack BOUND with 0 HW I/O */
 i9100_wifi_boot_reset_for_test();
 rc = i9100_wifi_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_wifi_diag.state == I9100_WIFI_BOOT_BOUND);
 CHECK(i9100_wifi_diag.stage == 6U);
 CHECK(i9100_wifi_diag.last_error == 0);
 CHECK(i9100_wifi_diag.profile_ok == 1U);
 CHECK(i9100_wifi_diag.sdio_initialized == 1U);
 CHECK(i9100_wifi_diag.sdio_active == 0U);
 CHECK(i9100_wifi_diag.sdio_fault == 0U);
 CHECK(i9100_wifi_diag.sdio_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.f2_initialized == 1U);
 CHECK(i9100_wifi_diag.f2_enabled == 0U);
 CHECK(i9100_wifi_diag.f2_io_ok == 1U);
 CHECK(i9100_wifi_diag.bcm_initialized == 1U);
 CHECK(i9100_wifi_diag.bcm_enabled == 0U);
 CHECK(i9100_wifi_diag.bcm_protocol_ready == 0U);
 CHECK(i9100_wifi_diag.bcm_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.chip_initialized == 1U);
 CHECK(i9100_wifi_diag.chip_probed == 0U);
 CHECK(i9100_wifi_diag.chip_ram_ready == 0U);
 CHECK(i9100_wifi_diag.chip_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.core_download_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.fw_layout_ok == 1U);
 CHECK(i9100_wifi_diag.fw_nvram_address > 0U);
 CHECK(i9100_wifi_diag.fw_token_address == (294912U - 4U));
 CHECK(i9100_wifi_diag.fw_token != 0U);
 CHECK(i9100_wifi_diag.nvram_validate_ok == 1U);
 CHECK(i9100_wifi_diag.fw_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.bcm_boot_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.wlan_default_off_ok == 1U);
 CHECK(i9100_wifi_diag.pump_default_off_ok == 1U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_wifi_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_wifi_diag.init_calls == 2U);
 CHECK(i9100_wifi_diag.state == I9100_WIFI_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_wifi_boot_test (5/5 cases)");
 return 0;
}
