/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_BUS_BOOT_H
#define I9100_BUS_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_BUS_BOOT_MAGIC   0x42555331U /* "BUS1" */
#define I9100_BUS_BOOT_VERSION 1U

enum i9100_bus_boot_state {
 I9100_BUS_BOOT_OFF       = 0,
 I9100_BUS_BOOT_BOUND     = 1,
 I9100_BUS_BOOT_MALFORMED = 2,
 I9100_BUS_BOOT_FAULT     = 3
};

struct i9100_bus_boot_info {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t gdom_eval_ok;
 uint32_t gdom_eval_verdict;
 uint32_t gdom_eval_peer_external;
 uint32_t gdom_initialized;
 uint32_t gdom_enabled;
 uint32_t gdom_default_off_ok;
 uint32_t i2c_gpio_valid;
 uint32_t i2c_gpio_default_off_ok;
 uint32_t i2c_samsung_initialized;
 uint32_t i2c_samsung_enabled;
 uint32_t i2c_samsung_bus_hz;
 uint32_t i2c_samsung_default_off_ok;
 uint32_t cascade_eint_initialized;
 uint32_t cascade_eint_enabled;
 uint32_t cascade_comb_initialized;
 uint32_t cascade_comb_enabled;
 uint32_t cascade_default_off_ok;
 uint32_t irq_registry_initialized;
 uint32_t irq_registry_enabled;
 uint32_t irq_registry_default_off_ok;
 uint32_t irq_router_default_off_ok;
 uint32_t sysmmu_initialized;
 uint32_t sysmmu_enabled;
 uint32_t sysmmu_units;
 uint32_t sysmmu_default_off_ok;
 uint32_t sysmmu_detach_off_ok;
 uint32_t gdom_read_ops;
 uint32_t gdom_write_ops;
 uint32_t gpio_read_ops;
 uint32_t gpio_write_ops;
 uint32_t i2c_read_ops;
 uint32_t i2c_write_ops;
 uint32_t cascade_read_ops;
 uint32_t cascade_write_ops;
 uint32_t gic_read_ops;
 uint32_t gic_write_ops;
 uint32_t sysmmu_read_ops;
 uint32_t sysmmu_write_ops;
 uint32_t delay_ops;
 uint32_t barrier_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_bus_boot_info i9100_bus_diag;

/* Default-OFF boot wiring entry for GT-I9100 shared bus / IRQ / SysMMU
 * pure-C foundation stack (gpio2_domain / i2c_gpio / i2c_samsung /
 * irq_cascade / irq_registry / irq_router / sysmmu, boot-arg: i9100bus=1).
 * - Missing or 0: stays OFF with zero MMIO/GPIO/I2C/GIC/SysMMU hardware
 *   access, returns 0.
 * - 1: validates U1 board profile and binds GPIO2 domain, I2C GPIO &
 *   Samsung, IRQ cascade/registry/router, and SysMMU default-OFF gates
 *   to BOUND using zero-I/O stub callbacks; NEVER writes physical
 *   MMIO/GPIO/I2C/GIC/SysMMU registers; populates i9100_bus_diag for
 *   read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_bus_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_bus_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
