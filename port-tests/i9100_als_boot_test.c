/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_als_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_i2c_gpio_split.h"
#include "i9100_cm3663_bus.h"
#include "i9100_als_poll.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero GPIO ops, state=OFF */
 i9100_als_boot_reset_for_test();
 rc = i9100_als_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_als_diag.magic == I9100_ALS_BOOT_DIAG_MAGIC);
 CHECK(i9100_als_diag.version == I9100_ALS_BOOT_DIAG_VERSION);
 CHECK(i9100_als_diag.boot_arg_present == 0U);
 CHECK(i9100_als_diag.boot_arg_value == 0U);
 CHECK(i9100_als_diag.state == I9100_ALS_BOOT_OFF);
 CHECK(i9100_als_diag.stage == 0U);
 CHECK(i9100_als_diag.last_error == 0);
 CHECK(i9100_als_diag.gpio_io_ops == 0U);
 CHECK(i9100_als_diag.init_calls == 1U);

 /* 2. Explicit OFF (i9100als=0): zero GPIO ops, state=OFF */
 i9100_als_boot_reset_for_test();
 rc = i9100_als_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_als_diag.boot_arg_present == 1U);
 CHECK(i9100_als_diag.boot_arg_value == 0U);
 CHECK(i9100_als_diag.state == I9100_ALS_BOOT_OFF);
 CHECK(i9100_als_diag.gpio_io_ops == 0U);

 /* 3. Malformed boot-arg (i9100als=2): bounded rejection, zero GPIO ops */
 i9100_als_boot_reset_for_test();
 rc = i9100_als_boot_init(1, 2U);
 CHECK(rc == I9100_ALS_POLL_DISABLED);
 CHECK(i9100_als_diag.state == I9100_ALS_BOOT_MALFORMED);
 CHECK(i9100_als_diag.last_error == I9100_ALS_POLL_DISABLED);
 CHECK(i9100_als_diag.gpio_io_ops == 0U);

 /* 4. Enabled (i9100als=1): full 5-module pure-C stack reaches BOUND, 0 GPIO ops */
 i9100_als_boot_reset_for_test();
 rc = i9100_als_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_als_diag.state == I9100_ALS_BOOT_BOUND);
 CHECK(i9100_als_diag.stage == 6U);
 CHECK(i9100_als_diag.last_error == 0);
 CHECK(i9100_als_diag.profile_ok == 1U);
 CHECK(i9100_als_diag.broker_banks == I9100_BANK_COUNT);
 CHECK(i9100_als_diag.split_state == I9100_I2C_SPLIT_OFF);
 CHECK(i9100_als_diag.bus_state == I9100_CBUS_BOUND);
 CHECK(i9100_als_diag.poll_state == I9100_ALS_POLL_S_BOUND);
 CHECK(i9100_als_diag.poll_device_state == I9100_CM3663_OFF);
 CHECK(i9100_als_diag.poll_queue_depth == 0U);
 CHECK(i9100_als_diag.gpio_io_ops == 0U);

 /* 5. Idempotent second call does not re-init or touch GPIO */
 rc = i9100_als_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_als_diag.init_calls == 2U);
 CHECK(i9100_als_diag.state == I9100_ALS_BOOT_BOUND);
 CHECK(i9100_als_diag.gpio_io_ops == 0U);

 puts("PASS i9100_als_boot_test (5/5 cases)");
 return 0;
}
