/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_sensors_boot.h"
#include "i9100_sensors.h"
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

 /* 1. Default OFF (boot-arg missing): zero I2C/claim/delay I/O, state=OFF */
 i9100_sensors_boot_reset_for_test();
 rc = i9100_sensors_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_sensors_diag.magic == I9100_SENSORS_BOOT_DIAG_MAGIC);
 CHECK(i9100_sensors_diag.version == I9100_SENSORS_BOOT_DIAG_VERSION);
 CHECK(i9100_sensors_diag.boot_arg_present == 0U);
 CHECK(i9100_sensors_diag.boot_arg_value == 0U);
 CHECK(i9100_sensors_diag.state == I9100_SENSORS_BOOT_OFF);
 CHECK(i9100_sensors_diag.stage == 0U);
 CHECK(i9100_sensors_diag.last_error == 0);
 CHECK(i9100_sensors_diag.i2c_io_ops == 0U);
 CHECK(i9100_sensors_diag.claim_ops == 0U);
 CHECK(i9100_sensors_diag.delay_ops == 0U);
 CHECK(i9100_sensors_diag.init_calls == 1U);

 /* 2. Explicit OFF (i9100sensors=0): zero I/O, state=OFF */
 i9100_sensors_boot_reset_for_test();
 rc = i9100_sensors_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_sensors_diag.boot_arg_present == 1U);
 CHECK(i9100_sensors_diag.boot_arg_value == 0U);
 CHECK(i9100_sensors_diag.state == I9100_SENSORS_BOOT_OFF);
 CHECK(i9100_sensors_diag.i2c_io_ops == 0U);
 CHECK(i9100_sensors_diag.claim_ops == 0U);
 CHECK(i9100_sensors_diag.delay_ops == 0U);

 /* 3. Malformed boot-arg (i9100sensors=2): bounded rejection, zero I/O */
 i9100_sensors_boot_reset_for_test();
 rc = i9100_sensors_boot_init(1, 2U);
 CHECK(rc == I9100_SENSOR_DISABLED);
 CHECK(i9100_sensors_diag.state == I9100_SENSORS_BOOT_MALFORMED);
 CHECK(i9100_sensors_diag.last_error == I9100_SENSOR_DISABLED);
 CHECK(i9100_sensors_diag.i2c_io_ops == 0U);
 CHECK(i9100_sensors_diag.claim_ops == 0U);
 CHECK(i9100_sensors_diag.delay_ops == 0U);

 /* 4. Enabled (i9100sensors=1): K3DH/K3G/AK8975 + HID usage reach BOUND, 0 I/O */
 i9100_sensors_boot_reset_for_test();
 rc = i9100_sensors_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_sensors_diag.state == I9100_SENSORS_BOOT_BOUND);
 CHECK(i9100_sensors_diag.stage == 6U);
 CHECK(i9100_sensors_diag.last_error == 0);
 CHECK(i9100_sensors_diag.profile_ok == 1U);
 CHECK(i9100_sensors_diag.sensors_bound == 3U);
 CHECK(i9100_sensors_diag.k3dh_initialized == 1U);
 CHECK(i9100_sensors_diag.k3dh_active == 0U);
 CHECK(i9100_sensors_diag.k3dh_address == 0x19U);
 CHECK(i9100_sensors_diag.k3g_initialized == 1U);
 CHECK(i9100_sensors_diag.k3g_active == 0U);
 CHECK(i9100_sensors_diag.k3g_address == 0x69U);
 CHECK(i9100_sensors_diag.ak8975_initialized == 1U);
 CHECK(i9100_sensors_diag.ak8975_active == 0U);
 CHECK(i9100_sensors_diag.ak8975_address == 0x0CU);
 CHECK(i9100_sensors_diag.hid_usages_ok == 3U);
 CHECK(i9100_sensors_diag.i2c_io_ops == 0U);
 CHECK(i9100_sensors_diag.claim_ops == 0U);
 CHECK(i9100_sensors_diag.delay_ops == 0U);

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_sensors_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_sensors_diag.init_calls == 2U);
 CHECK(i9100_sensors_diag.state == I9100_SENSORS_BOOT_BOUND);
 CHECK(i9100_sensors_diag.i2c_io_ops == 0U);
 CHECK(i9100_sensors_diag.claim_ops == 0U);
 CHECK(i9100_sensors_diag.delay_ops == 0U);

 puts("PASS i9100_sensors_boot_test (5/5 cases)");
 return 0;
}
