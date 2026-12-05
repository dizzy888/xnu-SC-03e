/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_bt_diag_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_power_shared.h"
#include "i9100_bluetooth_h4.h"
#include "i9100_bt_probe.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

int i9100_power_read_pmic(struct i9100_power_read_client *client,
                          unsigned reg, uint8_t *out)
{
 (void)client;
 (void)reg;
 (void)out;
 return I9100_SHARED_DISABLED;
}

static void check_zero_hw_io(void)
{
 CHECK(i9100_bt_diag.gpio_read_ops == 0U);
 CHECK(i9100_bt_diag.gpio_write_ops == 0U);
 CHECK(i9100_bt_diag.uart_read_ops == 0U);
 CHECK(i9100_bt_diag.uart_write_ops == 0U);
 CHECK(i9100_bt_diag.h4_write_ops == 0U);
 CHECK(i9100_bt_diag.h4_quiesce_ops == 0U);
 CHECK(i9100_bt_diag.probe_read_ops == 0U);
 CHECK(i9100_bt_diag.supply_ops == 0U);
 CHECK(i9100_bt_diag.delay_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 i9100_bt_diag_boot_reset_for_test();
 rc = i9100_bt_diag_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_bt_diag.magic == I9100_BT_DIAG_BOOT_MAGIC);
 CHECK(i9100_bt_diag.version == I9100_BT_DIAG_BOOT_VERSION);
 CHECK(i9100_bt_diag.boot_arg_present == 0U);
 CHECK(i9100_bt_diag.boot_arg_value == 0U);
 CHECK(i9100_bt_diag.state == I9100_BT_DIAG_BOOT_OFF);
 CHECK(i9100_bt_diag.stage == 0U);
 CHECK(i9100_bt_diag.last_error == 0);
 CHECK(i9100_bt_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100bt=0): zero I/O, state=OFF */
 i9100_bt_diag_boot_reset_for_test();
 rc = i9100_bt_diag_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_bt_diag.boot_arg_present == 1U);
 CHECK(i9100_bt_diag.boot_arg_value == 0U);
 CHECK(i9100_bt_diag.state == I9100_BT_DIAG_BOOT_OFF);
 CHECK(i9100_bt_diag.stage == 0U);
 CHECK(i9100_bt_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100bt=2): bounded rejection, zero I/O */
 i9100_bt_diag_boot_reset_for_test();
 rc = i9100_bt_diag_boot_init(1, 2U);
 CHECK(rc == I9100_BT_DISABLED);
 CHECK(i9100_bt_diag.state == I9100_BT_DIAG_BOOT_MALFORMED);
 CHECK(i9100_bt_diag.last_error == I9100_BT_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100bt=1): full Radio+BT stack BOUND with 0 HW I/O */
 i9100_bt_diag_boot_reset_for_test();
 rc = i9100_bt_diag_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_bt_diag.state == I9100_BT_DIAG_BOOT_BOUND);
 CHECK(i9100_bt_diag.stage == 6U);
 CHECK(i9100_bt_diag.last_error == 0);
 CHECK(i9100_bt_diag.profile_ok == 1U);
 CHECK(i9100_bt_diag.broker_banks == I9100_BANK_COUNT);
 CHECK(i9100_bt_diag.radio_power_default_off_ok == 1U);
 CHECK(i9100_bt_diag.radio_power_enabled == 0U);
 CHECK(i9100_bt_diag.radio_power_ready == 0U);
 CHECK(i9100_bt_diag.radio_survey_checked == 1U);
 CHECK(i9100_bt_diag.uart_initialized == 1U);
 CHECK(i9100_bt_diag.uart_enabled == 0U);
 CHECK(i9100_bt_diag.uart_prepared == 0U);
 CHECK(i9100_bt_diag.uart_fault == 0U);
 CHECK(i9100_bt_diag.uart_baud_plan_ok == 1U);
 CHECK(i9100_bt_diag.uart_planned_baud >= 112896U && i9100_bt_diag.uart_planned_baud <= 117504U);
 CHECK(i9100_bt_diag.h4_initialized == 1U);
 CHECK(i9100_bt_diag.h4_enabled == 0U);
 CHECK(i9100_bt_diag.h4_fault == 0U);
 CHECK(i9100_bt_diag.probe_initialized == 1U);
 CHECK(i9100_bt_diag.probe_enabled == 1U);
 CHECK(i9100_bt_diag.probe_phase == I9100_BP_PREPARED);
 CHECK(i9100_bt_diag.probe_fault == 0U);
 CHECK(i9100_bt_diag.probe_completed == 0U);
 CHECK(i9100_bt_diag.boot_default_off_ok == 1U);
 CHECK(i9100_bt_diag.acl_default_off_ok == 1U);
 CHECK(i9100_bt_diag.stream_default_off_ok == 1U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_bt_diag_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_bt_diag.init_calls == 2U);
 CHECK(i9100_bt_diag.state == I9100_BT_DIAG_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_bt_diag_boot_test (5/5 cases)");
 return 0;
}
