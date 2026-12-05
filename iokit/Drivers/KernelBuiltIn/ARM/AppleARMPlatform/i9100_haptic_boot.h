/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef I9100_HAPTIC_BOOT_H
#define I9100_HAPTIC_BOOT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define I9100_HAPTIC_BOOT_DIAG_MAGIC   0x48415031U /* "HAP1" */
#define I9100_HAPTIC_BOOT_DIAG_VERSION 1U
#define I9100_HAPTIC_BOOT_EUR_PERIOD_NS 38022U
#define I9100_HAPTIC_BOOT_PCLK_HZ       100000000U

enum i9100_haptic_boot_state {
 I9100_HAPTIC_BOOT_OFF       = 0,
 I9100_HAPTIC_BOOT_BOUND     = 1,
 I9100_HAPTIC_BOOT_MALFORMED = 2,
 I9100_HAPTIC_BOOT_FAULT     = 3
};

struct i9100_haptic_boot_diag {
 uint32_t magic;
 uint32_t version;
 uint32_t boot_arg_present;
 uint32_t boot_arg_value;
 uint32_t state;
 uint32_t stage;
 int32_t  last_error;
 uint32_t profile_ok;
 uint32_t broker_banks;
 uint32_t clock_gates;
 uint32_t pwm_initialized;
 uint32_t pwm_enabled;
 uint32_t pwm_running;
 uint32_t vibrator_initialized;
 uint32_t vibrator_enabled;
 uint32_t vibrator_active;
 uint32_t vibrator_period_ns;
 uint32_t gpio_io_ops;
 uint32_t clock_io_ops;
 uint32_t pwm_io_ops;
 uint32_t motor_io_ops;
 uint32_t rail_ops;
 uint32_t init_calls;
};

extern volatile struct i9100_haptic_boot_diag i9100_haptic_diag;

/* Default-OFF boot wiring entry for GT-I9100 Haptic platform ownership
 * (boot-arg: i9100haptic=1).
 * - Missing or 0: stays OFF with zero GPIO/CMU/PWM/PMIC/motor access, returns 0.
 * - 1: validates U1 board profile and initializes pure-C platform ownership
 *   state machines (gpio_broker -> clock_gates -> pwm_haptic -> vibrator) to
 *   BOUND with zero motor energization, zero physical vibration, zero GPIO/PWM/
 *   CMU/PMIC MMIO writes, zero heap allocation, bounded execution, and never
 *   panics; populates i9100_haptic_diag for read-only inspection.
 * - Any other value: records MALFORMED with zero hardware access. */
int i9100_haptic_boot_init(int boot_arg_present, uint32_t boot_arg_value);

#ifndef KERNEL
void i9100_haptic_boot_reset_for_test(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
