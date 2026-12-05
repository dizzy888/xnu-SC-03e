/* SPDX-License-Identifier: BSD-2-Clause */
#include "i9100_bus_boot.h"
#include "i9100_gpio2_domain.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned host_irq_toggle_ops;

int ml_set_interrupts_enabled(int enable)
{
 (void)enable;
 host_irq_toggle_ops++;
 return 1;
}

#define CHECK(cond) do { \
 if (!(cond)) { \
  fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
  exit(1); \
 } \
} while (0)

static void check_zero_hw_io(void)
{
 CHECK(i9100_bus_diag.gdom_read_ops == 0U);
 CHECK(i9100_bus_diag.gdom_write_ops == 0U);
 CHECK(i9100_bus_diag.gpio_read_ops == 0U);
 CHECK(i9100_bus_diag.gpio_write_ops == 0U);
 CHECK(i9100_bus_diag.i2c_read_ops == 0U);
 CHECK(i9100_bus_diag.i2c_write_ops == 0U);
 CHECK(i9100_bus_diag.cascade_read_ops == 0U);
 CHECK(i9100_bus_diag.cascade_write_ops == 0U);
 CHECK(i9100_bus_diag.gic_read_ops == 0U);
 CHECK(i9100_bus_diag.gic_write_ops == 0U);
 CHECK(i9100_bus_diag.sysmmu_read_ops == 0U);
 CHECK(i9100_bus_diag.sysmmu_write_ops == 0U);
 CHECK(i9100_bus_diag.delay_ops == 0U);
 CHECK(i9100_bus_diag.barrier_ops == 0U);
 CHECK(host_irq_toggle_ops == 0U);
}

int main(void)
{
 int rc;

 /* 1. Default OFF (boot-arg missing): zero I/O, state=OFF */
 host_irq_toggle_ops = 0U;
 i9100_bus_boot_reset_for_test();
 rc = i9100_bus_boot_init(0, 0U);
 CHECK(rc == 0);
 CHECK(i9100_bus_diag.magic == I9100_BUS_BOOT_MAGIC);
 CHECK(i9100_bus_diag.version == I9100_BUS_BOOT_VERSION);
 CHECK(i9100_bus_diag.boot_arg_present == 0U);
 CHECK(i9100_bus_diag.boot_arg_value == 0U);
 CHECK(i9100_bus_diag.state == I9100_BUS_BOOT_OFF);
 CHECK(i9100_bus_diag.stage == 0U);
 CHECK(i9100_bus_diag.last_error == 0);
 CHECK(i9100_bus_diag.init_calls == 1U);
 check_zero_hw_io();

 /* 2. Explicit OFF (i9100bus=0): zero I/O, state=OFF */
 host_irq_toggle_ops = 0U;
 i9100_bus_boot_reset_for_test();
 rc = i9100_bus_boot_init(1, 0U);
 CHECK(rc == 0);
 CHECK(i9100_bus_diag.boot_arg_present == 1U);
 CHECK(i9100_bus_diag.boot_arg_value == 0U);
 CHECK(i9100_bus_diag.state == I9100_BUS_BOOT_OFF);
 CHECK(i9100_bus_diag.stage == 0U);
 CHECK(i9100_bus_diag.last_error == 0);
 check_zero_hw_io();

 /* 3. Malformed boot-arg (i9100bus=2): bounded rejection, zero I/O */
 host_irq_toggle_ops = 0U;
 i9100_bus_boot_reset_for_test();
 rc = i9100_bus_boot_init(1, 2U);
 CHECK(rc == I9100_GDOM_DISABLED);
 CHECK(i9100_bus_diag.state == I9100_BUS_BOOT_MALFORMED);
 CHECK(i9100_bus_diag.last_error == I9100_GDOM_DISABLED);
 check_zero_hw_io();

 /* 4. Enabled (i9100bus=1): full Bus/IRQ/SysMMU stack BOUND with 0 HW I/O */
 host_irq_toggle_ops = 0U;
 i9100_bus_boot_reset_for_test();
 rc = i9100_bus_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_bus_diag.state == I9100_BUS_BOOT_BOUND);
 CHECK(i9100_bus_diag.stage == 6U);
 CHECK(i9100_bus_diag.last_error == 0);
 CHECK(i9100_bus_diag.profile_ok == 1U);
 CHECK(i9100_bus_diag.gdom_eval_ok == 1U);
 CHECK(i9100_bus_diag.gdom_eval_verdict == I9100_GDOM_V_COMPATIBLE);
 CHECK(i9100_bus_diag.gdom_eval_peer_external != 0U);
 CHECK(i9100_bus_diag.gdom_initialized == 1U);
 CHECK(i9100_bus_diag.gdom_enabled == 0U);
 CHECK(i9100_bus_diag.gdom_default_off_ok == 1U);
 CHECK(i9100_bus_diag.i2c_gpio_valid == 0U);
 CHECK(i9100_bus_diag.i2c_gpio_default_off_ok == 1U);
 CHECK(i9100_bus_diag.i2c_samsung_initialized == 1U);
 CHECK(i9100_bus_diag.i2c_samsung_enabled == 0U);
 CHECK(i9100_bus_diag.i2c_samsung_bus_hz > 0U);
 CHECK(i9100_bus_diag.i2c_samsung_default_off_ok == 1U);
 CHECK(i9100_bus_diag.cascade_eint_initialized == 1U);
 CHECK(i9100_bus_diag.cascade_eint_enabled == 0U);
 CHECK(i9100_bus_diag.cascade_comb_initialized == 1U);
 CHECK(i9100_bus_diag.cascade_comb_enabled == 0U);
 CHECK(i9100_bus_diag.cascade_default_off_ok == 1U);
 CHECK(i9100_bus_diag.irq_registry_initialized == 1U);
 CHECK(i9100_bus_diag.irq_registry_enabled == 0U);
 CHECK(i9100_bus_diag.irq_registry_default_off_ok == 1U);
 CHECK(i9100_bus_diag.irq_router_default_off_ok == 1U);
 CHECK(i9100_bus_diag.sysmmu_initialized == 1U);
 CHECK(i9100_bus_diag.sysmmu_enabled == 0U);
 CHECK(i9100_bus_diag.sysmmu_units == 2U);
 CHECK(i9100_bus_diag.sysmmu_default_off_ok == 1U);
 CHECK(i9100_bus_diag.sysmmu_detach_off_ok == 1U);
 check_zero_hw_io();

 /* 5. Idempotent second call does not re-init or perform I/O */
 rc = i9100_bus_boot_init(1, 1U);
 CHECK(rc == 0);
 CHECK(i9100_bus_diag.init_calls == 2U);
 CHECK(i9100_bus_diag.state == I9100_BUS_BOOT_BOUND);
 check_zero_hw_io();

 puts("PASS i9100_bus_boot_test (5/5 cases)");
 return 0;
}
