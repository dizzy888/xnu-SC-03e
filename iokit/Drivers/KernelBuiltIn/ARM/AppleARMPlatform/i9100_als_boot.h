/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_ALS_BOOT_H
#define I9100_ALS_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_ALS_BOOT_DIAG_MAGIC   0x414C5331U /* "ALS1" */
#define I9100_ALS_BOOT_DIAG_VERSION 1U

enum i9100_als_boot_state {
 I9100_ALS_BOOT_OFF       = 0,
 I9100_ALS_BOOT_BOUND     = 1,
 I9100_ALS_BOOT_MALFORMED = 2,
 I9100_ALS_BOOT_FAULT     = 3
};

struct i9100_als_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t broker_banks;
 uint32_t split_state;
 uint32_t bus_state;
 uint32_t poll_state;
 uint32_t poll_device_state;
 uint32_t poll_queue_depth;
 uint32_t gpio_io_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_als_boot_diag i9100_als_diag;

/* Default-OFF boot wiring entry for CM3663 ALS (boot-arg: i9100als=1).
 * - Missing or 0: stays OFF with zero GPIO/I2C access and returns 0.
 * - 1: validates U1 profile and initializes broker -> split -> cm3663_bus ->
 *   als_poll to BOUND (zero GPIO MMIO, zero I2C traffic, bounded, never panics)
 *   and populates i9100_als_diag for read-only COM12 inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_als_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_als_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
