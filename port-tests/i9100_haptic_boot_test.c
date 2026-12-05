/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_haptic_boot.h"
#include "i9100_peripheral_board.h"
#include "i9100_vibrator.h"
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

 /* 1. Default OFF (boot-arg missing): zero motor/GPIO/PWM/clock I/O, state=OFF */
 i9100_haptic_boot_reset_for_test();
 rc = i9100_haptic_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_haptic_diag.magic == I9100_HAPTIC_BOOT_DIAG_MAGIC);
 CHECK(i9100_haptic_diag.version == I9100_HAPTIC_BOOT_DIAG_VERSION);
 CHECK(i9100_haptic_diag.boot_arg_present == 0U);
 CHECK(i9100_haptic_diag.boot_arg_value == 0U);
 CHECK(i9100_haptic_diag.state == I9100_HAPTIC_BOOT_OFF);
 CHECK(i9100_haptic_diag.stage == 0U);
 CHECK(i9100_haptic_diag.last_error == 0);
 CHECK(i9100_haptic_diag.gpio_io_ops == 0U);
 CHECK(i9100_haptic_diag.clock_io_ops == 0U);
 CHECK(i9100_haptic_diag.pwm_io_ops == 0U);
 CHECK(i9100_haptic_diag.motor_io_ops == 0U);
 CHECK(i9100_haptic_diag.rail_ops == 0U);
 CHECK(i9100_haptic_diag.init_calls == 1U);

 /* 2. Explicit OFF (i9100haptic=0): zero I/O, state=OFF */
 i9100_haptic_boot_reset_for_test();
 rc = i9100_haptic_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_haptic_diag.boot_arg_present == 1U);
 CHECK(i9100_haptic_diag.boot_arg_value == 0U);
 CHECK(i9100_haptic_diag.state == I9100_HAPTIC_BOOT_OFF);
 CHECK(i9100_haptic_diag.gpio_io_ops == 0U);
 CHECK(i9100_haptic_diag.clock_io_ops == 0U);
 CHECK(i9100_haptic_diag.pwm_io_ops == 0U);
 CHECK(i9100_haptic_diag.motor_io_ops == 0U);
 CHECK(i9100_haptic_diag.rail_ops == 0U);

 /* 3. Malformed boot-arg (i9100haptic=2): bounded rejection, zero I/O */
 i9100_haptic_boot_reset_for_test();
 rc = i9100_haptic_boot_init(1, 2U);
 CHECK(rc == I9100_VIB_DISABLED);
 CHECK(i9100_haptic_diag.state == I9100_HAPTIC_BOOT_MALFORMED);
 CHECK(i9100_haptic_diag.last_error == I9100_VIB_DISABLED);
 CHECK(i9100_haptic_diag.gpio_io_ops == 0U);
 CHECK(i9100_haptic_diag.clock_io_ops == 0U);
 CHECK(i9100_haptic_diag.pwm_io_ops == 0U);
 CHECK(i9100_haptic_diag.motor_io_ops == 0U);
 CHECK(i9100_haptic_diag.rail_ops == 0U);

 /* 4. Enabled (i9100haptic=1): ownership stack reaches BOUND, 0 motor/GPIO/PWM/clock I/O */
 i9100_haptic_boot_reset_for_test();
 rc = i9100_haptic_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_haptic_diag.state == I9100_HAPTIC_BOOT_BOUND);
 CHECK(i9100_haptic_diag.stage == 6U);
 CHECK(i9100_haptic_diag.last_error == 0);
 CHECK(i9100_haptic_diag.profile_ok == 1U);
 CHECK(i9100_haptic_diag.broker_banks == I9100_BANK_COUNT);
 CHECK(i9100_haptic_diag.clock_gates == I9100_GATE_COUNT);
 CHECK(i9100_haptic_diag.pwm_initialized == 1U);
 CHECK(i9100_haptic_diag.pwm_enabled == 0U);
 CHECK(i9100_haptic_diag.pwm_running == 0U);
 CHECK(i9100_haptic_diag.vibrator_initialized == 1U);
 CHECK(i9100_haptic_diag.vibrator_enabled == 0U);
 CHECK(i9100_haptic_diag.vibrator_active == 0U);
 CHECK(i9100_haptic_diag.vibrator_period_ns == I9100_HAPTIC_BOOT_EUR_PERIOD_NS);
 CHECK(i9100_haptic_diag.gpio_io_ops == 0U);
 CHECK(i9100_haptic_diag.clock_io_ops == 0U);
 CHECK(i9100_haptic_diag.pwm_io_ops == 0U);
 CHECK(i9100_haptic_diag.motor_io_ops == 0U);
 CHECK(i9100_haptic_diag.rail_ops == 0U);

 /* 5. Idempotent second call does not re-init or energize motor */
 rc = i9100_haptic_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_haptic_diag.init_calls == 2U);
 CHECK(i9100_haptic_diag.state == I9100_HAPTIC_BOOT_BOUND);
 CHECK(i9100_haptic_diag.gpio_io_ops == 0U);
 CHECK(i9100_haptic_diag.clock_io_ops == 0U);
 CHECK(i9100_haptic_diag.pwm_io_ops == 0U);
 CHECK(i9100_haptic_diag.motor_io_ops == 0U);
 CHECK(i9100_haptic_diag.rail_ops == 0U);

 puts("PASS i9100_haptic_boot_test (5/5 cases)");
 return 0;
}
