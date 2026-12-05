/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_SENSORS_BOOT_H
#define I9100_SENSORS_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_SENSORS_BOOT_DIAG_MAGIC   0x534E5331U /* "SNS1" */
#define I9100_SENSORS_BOOT_DIAG_VERSION 1U

enum i9100_sensors_boot_state {
 I9100_SENSORS_BOOT_OFF       = 0,
 I9100_SENSORS_BOOT_BOUND     = 1,
 I9100_SENSORS_BOOT_MALFORMED = 2,
 I9100_SENSORS_BOOT_FAULT     = 3
};

struct i9100_sensors_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t sensors_bound;
 uint32_t k3dh_initialized;
 uint32_t k3dh_active;
 uint32_t k3dh_address;
 uint32_t k3g_initialized;
 uint32_t k3g_active;
 uint32_t k3g_address;
 uint32_t ak8975_initialized;
 uint32_t ak8975_active;
 uint32_t ak8975_address;
 uint32_t hid_usages_ok;
 uint32_t i2c_io_ops;
 uint32_t claim_ops;
 uint32_t delay_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_sensors_boot_diag i9100_sensors_diag;

/* Default-OFF boot wiring entry for GT-I9100 Inertial Sensors stack
 * (K3DH accel + K3G gyro + AK8975 mag + iOS 6 HID wire/queue,
 *  boot-arg: i9100sensors=1).
 * - Missing or 0: stays OFF with zero I2C/GPIO/PMIC access, returns 0.
 * - 1: validates U1 board profile, initializes pure-C K3DH/K3G/AK8975 state
 *   machines to BOUND (inactive) and verifies iOS 6 CoreMotion HID usage
 *   mappings with zero physical I2C/GPIO/PMIC MMIO writes, zero heap
 *   allocation, bounded execution, and never panics; populates
 *   i9100_sensors_diag for read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_sensors_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_sensors_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
